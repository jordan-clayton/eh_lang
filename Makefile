#TODO: swap to cmake or another build system to make organizing the project easier.
BUILD=build
TEST=test
OBJDIR=$(BUILD)/obj
SRC=src
STDLIB=stdlib
TMP=$(STDLIB)/tmp
EXAMPLES=examples
# TODO: Figure out why on earth I set up both C and CPP flags; they should be able to fold into one.
# NOTE: remove -Wfatalerrors once compilation errors are stamped out
CFLAGS=-Wall -Wextra -Wfatal-errors -Wpedantic -Wpessimizing-move -Wredundant-move
# TODO: remove -g and -fsanitize upon release
CXXFLAGS+=-std=c++17 -MMD -MP -g -fsanitize=address
CPPFLAGS += -Iinclude -Isrc


BINDIR=usr/local/bin
LIBDIR=usr/local/lib
# llvm configuration flags.
# TODO: write llvm-23/<23 agnostic implementation soon pls and get rid of this goofiness.
# This is totally a bodge, but it should get the job done.

ifeq ($(origin LLVM_CONFIG), undefined)
LLVM_CONFIG := $(firstword $(foreach v,22 21 20 19 18 17,$(shell command -v llvm-config-$(v) 2>/dev/null)))
endif

ifeq ($(LLVM_CONFIG),)
$(error No llvm-config found for LLVM 17-22. Try: make LLVM_CONFIG=/path/to/llvm-config)
endif

LLVM := $(shell $(LLVM_CONFIG) --cxxflags --ldflags --system-libs --libs core native)

# TODO: swap "stdlib" rule to libeh.a or whichever is being used to hold the standard library.
# TODO: for files using string-select, import Equal.eh and compile together with lto once manifests
# are implemented - > document why; select uses .Equal under the hood.

.PHONY: all
all: $(BUILD)/ehlang stdlib

# TODO: Don't expose this just yet -> the stdlib is not fully hammered out.
# .PHONY: install
# install: all
# 	install -m 755 $(BUILD)/ehlang $(BINDIR)/ehlang
# 	# TODO: Figure out how the stdlib is going to work -> windows dlls? etc.
# 	# This is -very much not portable-
# 	install $(STDLIB)/libeh.a $(LIBDIR)/libeh.a

# It's been a while since I've made a makefile, these are just so that I don't remember
# having to re-look up what I've done here.
# NTS: $@ = automatic variable for "program name"
# 	 	 $^ = automatic variable for "all prerequisites"

$(SRC)/parser/parser.cpp: $(SRC)/parser/parser.y
	bison -v -o $@ $^

$(SRC)/parser/parser.hpp: $(SRC)/parser/parser.cpp 

$(SRC)/parser/lexer.cpp: $(SRC)/parser/lexer.l $(SRC)/parser/parser.hpp
	flex --header-file=$(SRC)/parser/lexer.h -o $@ $<

.PHONY: parser
parser: $(SRC)/parser/parser.cpp $(SRC)/parser/lexer.cpp

# TODO: this is easier to follow as an ehlang "PHONY" rule
# Do a "BIN" or similar
$(BUILD)/ehlang: $(SRC)/parser/parser.cpp $(SRC)/parser/lexer.cpp src/main.cpp | $(BUILD)
	$(CXX) $(CPPFLAGS) $(SRC)/main.cpp $(LLVM) $(CFLAGS) $(CXXFLAGS) -MF $@.d -MT $@ $(LDFLAGS) -o $@

-include $(BUILD)/ehlang.d

# NOTE: the paths here are rather fragile.
# --This will need care if things end up changing.
# --For now, the idea is to use both ehlang and cc to compile
#   the stdlib.
#
# -- ar isn't really all that portable
# -- look into this later once it's relevant.
# *** The C stuff -must- be recompiled with -fPIC
# *** It's highly likely that anything compiled with ehlang should
#     also have a -fPIC? I'm not sure--this needs some investigation.
stdlib: $(BUILD)/ehlang $(TMP)
	cd  $(TMP) && \
	../../$(BUILD)/ehlang -c ../../$(STDLIB)/*.eh && \
	$(CC) -c ../../$(STDLIB)/*.c -fPIC
	cd $(TMP) && ar rcs ../libeh.a *.o

# EXAMPLES
# These all call IO stuff, 
# so they'll require to link with STDLIB/libeh.a
# -nostdlib will turn off linking with libeh && libffi by default
# The flags are tacked on so that examples will still work.
.PHONY: hello
hello: $(BUILD)/ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/hello -nostdlib -g $(EXAMPLES)/hello.eh $(STDLIB)/libeh.a -lffi

.PHONY: matrix
matrix: $(BUILD)/ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/matrix -nostdlib -g $(EXAMPLES)/matrix.eh $(STDLIB)/libeh.a -lffi

.PHONY: select 
select: $(BUILD)/ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/select -nostdlib -g $(EXAMPLES)/select.eh $(STDLIB)/libeh.a -lffi

# NOTE: The system cc must point to clang for this to work correctly.
# NOTE TWICE: THIS NEEDS TO BE DOCUMENTED.
.PHONY: select_lto
select_lto: $(BUILD)/ehlang
	$(BUILD)/ehlang -o $(BUILD)/select_lto -g -flto -fuse-ld=lld -nostdlib $(EXAMPLES)/select.eh $(STDLIB)/equal.eh $(STDLIB)/stdlib.c -lffi -fPIC

.PHONY:fib 
fib: $(BUILD)/ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/fib -nostdlib -g $(EXAMPLES)/fib.eh $(STDLIB)/libeh.a -lffi

.PHONY:asm 
asm: $(BUILD)/ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/asm -nostdlib -g $(EXAMPLES)/asm.eh $(STDLIB)/libeh.a -lffi

.PHONY:incdec 
incdec: $(BUILD)/ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/incdec -nostdlib -g $(EXAMPLES)/incdec.eh $(STDLIB)/libeh.a -lffi

.PHONY:casting 
casting: $(BUILD)/ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/casting -nostdlib -g $(EXAMPLES)/casting.eh $(STDLIB)/libeh.a -lffi

# NOTE: remember to link with libeh/libffi if any sort of output printing is being done.
# NOTE: document how flto works.
.PHONY: lto
lto: $(BUILD)/ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/lto -g -flto -fuse-ld=lld -nostdlib $(EXAMPLES)/square.eh $(EXAMPLES)/lto.eh

.PHONY: brainfuck
brainfuck: $(BUILD)/ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/brainfuck -g -nostdlib $(EXAMPLES)/brainfuck.eh $(STDLIB)/libeh.a -lffi

.PHONY: run_hello
run_hello: hello 
	$(BUILD)/hello

.PHONY: run_hello_args
run_hello_args: hello 
	$(BUILD)/hello 1 2 3 4

.PHONY: run_select
run_select: select
	$(BUILD)/select

.PHONY: run_matrix
run_matrix: matrix
	$(BUILD)/matrix

.PHONY: run_fib 
run_fib: fib 
	$(BUILD)/fib

.PHONY: run_asm
run_asm: asm
	$(BUILD)/asm

.PHONY: run_incdec
run_incdec: incdec
	$(BUILD)/incdec

# This should -techinically- be considered a test, 
# but for now it's left as an example to demonstrate how
# the casting compiler extensions work.
.PHONY: run_casting
run_casting: casting
	$(BUILD)/casting

# This should print out 20 (0x14).
# -This isn't really a "running" example, so much as it
#  can be obj-dumped to check that _Ehsquare is never called.
.PHONY: run_lto
run_lto: lto
	$(BUILD)/lto

.PHONY: run_brainfuck_hw 
run_brainfuck_hw: brainfuck
	$(BUILD)/brainfuck $(EXAMPLES)/hw.bf


# TESTS:
# This first test is just for testing out the behavior of the multithreading.
# The program is expected to gracefully fail out when it hits a compilation error.
# TODO: This is probably irrelevant; I don't know why I wrote this.. -> just get rid of it.
.PHONY: test1
test1: $(BUILD)/ehlang $(TEST)
	$(BUILD)/ehlang -o $(TEST)/$(BUILD)/test1 -g -nostdlib $(EXAMPLES)/square.eh $(TEST)/compile_fail.eh

.PHONY: $(TEST)
$(TEST):
	mkdir -pv $(TEST)/$(BUILD)

.PHONY: $(BUILD)
$(BUILD):
	mkdir -pv $(BUILD)

.PHONY: $(TMP)
$(TMP):
	mkdir -pv $(TMP)

.PHONY: clean
clean:
	rm -rf *.o *.a *.out *.ll *.bc *.ast *.s $(SRC)/parser/parser.cpp $(SRC)/parser/parser.hpp $(SRC)/parser/lexer.cpp $(SRC)/parser/parser.output $(BUILD) $(TMP)

