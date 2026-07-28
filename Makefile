BUILD=build
SRC=src
STDLIB=stdlib
TMP=stdlib/tmp
EXAMPLES=examples
# NOTE: remove -Wfatalerrors once compilation errors are stamped out
CFLAGS=-Wall -Wextra -Wfatal-errors -Wpedantic
# DEBUGGING
CFLAGS+=-g
CXXFLAGS+=-std=c++17

BINDIR=usr/local/bin
LIBDIR=usr/local/lib
# llvm configuration flags.
# Currently hard-set to 22; it needs to be >= 17 for opaque pointers
LLVM := $(shell llvm-config-22 --cxxflags --ldflags --system-libs --libs all)

.PHONY: all
all: ehlang stdlib

.PHONY: install
install: all
	install -m 755 $(BUILD)/ehlang $(BINDIR)/ehlang
	# TODO: Figure out how the stdlib is going to work -> windows dlls? etc.
	# This is -very much not portable-
	install $(STDLIB)/libeh.a $(LIBDIR)/libeh.a

# TODO: Preprocessor stuff -> Eh supports manifests and includes
# The files exist but won't be implemented until the rest of the language is
# up and running first.
# pp_parser.cpp: pp_parser.y
# 	bison -d -o $(SRC)/$@ $^

# pp_parser.hpp: pp_parser.cpp

# pp_lexer.cpp: pp_lexer.l pp_parser.hpp
# 	lex -o $(SRC)/$@ $^

# It's been a while since I've made a makefile, these are just so that I don't remember
# having to re-look up what I've done here.
# NTS: $@ = automatic variable for "program name"
# 	 	 $^ = automatic variable for "all prerequisites"

.PHONY: $(SRC)/parser.cpp
$(SRC)/parser.cpp: $(SRC)/parser.y
	bison -Wcounterexamples -v -o $@ $^

.PHONY: $(SRC)/parser.hpp
$(SRC)/parser.hpp: $(SRC)/parser.cpp 

.PHONY: $(SRC)/lexer.cpp
$(SRC)/lexer.cpp: $(SRC)/lexer.l $(SRC)/parser.hpp
	flex --header-file=$(SRC)/lexer.h -o $@ $^

.PHONY: parser
parser: $(SRC)/parser.cpp $(SRC)/lexer.cpp

# NOTE: This should instead factor out the glob construct into a $(SRCFILES) or similar
#       when the actual parser is up and running.
.PHONY: ehlang
ehlang: parser $(SRC)/main.cpp $(BUILD) # pp_parser.cpp pp_lexer.cpp
	$(CXX) $(SRC)/*.cpp $(LLVM) $(CFLAGS) $(CXXFLAGS) $(LDFLAGS) -o $(BUILD)/$@  

# NOTE: the paths here are rather fragile.
# --This will need care if things end up changing.
# --For now, the idea is to use both ehlang and cc to compile
#   the stdlib.
#
# -- ar isn't really all that portable
# -- look into this later once it's relevant.
stdlib: ehlang $(TMP)
	cd  $(TMP) && \
	../../$(BUILD)/ehlang -c ../../$(STDLIB)/*.eh && \
	$(CC) -c ../../$(STDLIB)/*.c
	cd $(TMP) && ar rcs ../libeh.a *.o

# EXAMPLES
# These all call IO stuff, 
# so they'll require to link with STDLIB/libeh.a
.PHONY: hello
hello: ehlang stdlib
	$(BUILD)/ehlang -o hello	$(EXAMPLES)/hello.eh $(STDLIB)/libeh.a

.PHONY: matrix
matrix: ehlang
	$(BUILD)/ehlang -o matrix $(EXAMPLES)/matrix.eh $(STDLIB)/libeh.a

.PHONY: select 
select: ehlang
	$(BUILD)/ehlang -o select $(EXAMPLES)/select.eh $(STDLIB)/libeh.a

.PHONY: run_hello
run_hello: hello 
	$(BUILD)/hello

.PHONY: $(BUILD)
$(BUILD):
	mkdir -pv $(BUILD)

.PHONY: $(TMP)
$(TMP):
	mkdir -pv $(TMP)

.PHONY: clean
clean:
	rm -rf *.o *.a *.out $(SRC)/parser.cpp $(SRC)/parser.hpp $(SRC)/lexer.cpp $(SRC)/parser.output $(BUILD) $(TMP)

