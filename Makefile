#TODO: swap to cmake or another build system to make organizing the project easier.
BUILD=build
TEST=test
OBJDIR=$(BUILD)/obj
SRC=src
STDLIB=stdlib
TMP=$(STDLIB)/tmp
EXAMPLES=examples
# NOTE: remove -Wfatalerrors once compilation errors are stamped out
CFLAGS=-Wall -Wextra -Wfatal-errors -Wpedantic -Wpessimizing-move -Wredundant-move
# Remember to remove -g when finished debugging
CFLAGS+=-g
# TODO: remove -g and -fsanitize upon release
CXXFLAGS+=-std=c++17 -MMD -MP -g -fsanitize=address


BINDIR=usr/local/bin
LIBDIR=usr/local/lib
# llvm configuration flags.
# TODO: please swap to CMAKE soon: versions 17..22 inclusive should
# work with this project. Llvm-23 will not due to breaking changes
# that I have yet to address.
# something a la find_package(LLVM 17..<23 CONFIG) should work.
# For now, hard-code to llvm-config-22
# ** make a note in the readme for this.
LLVM := $(shell llvm-config-22 --cxxflags --ldflags --system-libs --libs core native)

# This should instead probably be "find"
# -> when organzing source files, remember to change this to find.
SOURCES := $(wildcard $(SRC)/*.cpp)
OBJECTS := $(patsubst $(SRC)/%.cpp,$(OBJDIR)/%.o,$(SOURCES))


-include $(OBJECTS:.o=.d)

.PHONY: all
all: ehlang stdlib

.PHONY: install
install: all
	install -m 755 $(BUILD)/ehlang $(BINDIR)/ehlang
	# TODO: Figure out how the stdlib is going to work -> windows dlls? etc.
	# This is -very much not portable-
	install $(STDLIB)/libeh.a $(LIBDIR)/libeh.a

# TODO: precompile header for llvm stuff.
# -> compilation is taking tooo long.

# TODO: Preprocessor stuff -> Eh supports manifests and includes
# The files exist but won't be implemented until the rest of the language is
# up and running first.
# pp_parser.cpp: pp_parser.y
# 	bison -d -o $(SRC)/$@ $^

# pp_parser.hpp: pp_parser.cpp

# pp_lexer.cpp: pp_lexer.l pp_parser.hpp
# 	lex -o $(SRC)/$@ $^

$(OBJDIR)/%.o: $(SRC)/%.cpp | $(OBJDIR)
	$(CXX) -c $(CFLAGS) $(CXXFLAGS) $(LLVM) $< -o $@

.PHONY: $(OBJDIR)
$(OBJDIR):
	mkdir -pv $(OBJDIR)

# It's been a while since I've made a makefile, these are just so that I don't remember
# having to re-look up what I've done here.
# NTS: $@ = automatic variable for "program name"
# 	 	 $^ = automatic variable for "all prerequisites"

# NOTE: there's still a bit of goopiness with flex/bison.
# --> running make in parallel probably is to blame,
#     but if getting compile errors because of flex/bison circular dependencies
#     then just make clean and make again.

$(SRC)/parser.cpp: $(SRC)/parser.y
	bison -Wcounterexamples -v -o $@ $^

$(SRC)/parser.hpp: $(SRC)/parser.cpp 

$(SRC)/lexer.cpp: $(SRC)/lexer.l $(SRC)/parser.hpp
	flex --header-file=$(SRC)/lexer.h -o $@ $^

.PHONY: parser
parser: $(SRC)/parser.cpp $(SRC)/lexer.cpp

ehlang: parser $(OBJECTS) $(BUILD)
	$(CXX) $(OBJECTS) $(LLVM) $(CFLAGS) $(CXXFLAGS) $(LDFLAGS) -o $(BUILD)/$@  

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
stdlib: ehlang $(TMP)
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
hello: ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/hello -nostdlib -g $(EXAMPLES)/hello.eh $(STDLIB)/libeh.a -lffi

.PHONY: matrix
matrix: ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/matrix -nostdlib -g $(EXAMPLES)/matrix.eh $(STDLIB)/libeh.a -lffi

.PHONY: select 
select: ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/select -nostdlib -g $(EXAMPLES)/select.eh $(STDLIB)/libeh.a -lffi

# NOTE: The system cc must point to clang for this to work correctly.
# NOTE TWICE: THIS NEEDS TO BE DOCUMENTED.
.PHONY: select_lto
select_lto: ehlang
	$(BUILD)/ehlang -o $(BUILD)/select_lto -g -flto -fuse-ld=lld -nostdlib $(EXAMPLES)/select.eh $(STDLIB)/equal.eh $(STDLIB)/stdlib.c -lffi -fPIC

.PHONY:fib 
fib: ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/fib -nostdlib -g $(EXAMPLES)/fib.eh $(STDLIB)/libeh.a -lffi

.PHONY:asm 
asm: ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/asm -nostdlib -g $(EXAMPLES)/asm.eh $(STDLIB)/libeh.a -lffi

.PHONY:incdec 
incdec: ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/incdec -nostdlib -g $(EXAMPLES)/incdec.eh $(STDLIB)/libeh.a -lffi

.PHONY:casting 
casting: ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/casting -nostdlib -g $(EXAMPLES)/casting.eh $(STDLIB)/libeh.a -lffi

# NOTE: remember to link with libeh/libffi if any sort of output printing is being done.
# NOTE: document how flto works.
.PHONY: lto
lto: ehlang stdlib
	$(BUILD)/ehlang -o $(BUILD)/lto -g -flto -fuse-ld=lld -nostdlib $(EXAMPLES)/square.eh $(EXAMPLES)/lto.eh

.PHONY: brainfuck
brainfuck: ehlang stdlib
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


# TESTS:
# This first test is just for testing out the behavior of the multithreading.
# The program is expected to gracefully fail out when it hits a compilation error.
.PHONY: test1
test1: ehlang $(TEST)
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

# NOTE: clean is going to also nuke OBJDIR, since it's in build.
# This will not scrub out executables like "hello" compiled with ehlang.
.PHONY: clean
clean:
	rm -rf *.o *.a *.out *.ll *.bc *.ast *.s $(SRC)/parser.cpp $(SRC)/parser.hpp $(SRC)/lexer.cpp $(SRC)/parser.output $(BUILD) $(TMP)

