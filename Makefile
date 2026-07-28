BUILD=build
SRC=src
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
	install -m 557 $(BUILD)/ehlang $(BINDIR)/ehlang
	# TODO: Figure out how the stdlib is going to work -> windows dlls? etc.
	# install $(BUILD)/libeh.a $(LIBDIR)/libeh.a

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
	$(CXX) $(SRC)/*.cpp $(LLVM) $(CFLAGS) $(CXXFLAGS) $(LD_FLAGS) -o $(BUILD)/$@  

# The plan here is to compile the eh stdlib using the eh compiler
# This may change, and may instead link with libc.
stdlib: ehlang
	echo "IMPLEMENT THE STDLIB"

# EXAMPLES
.PHONY: hello
hello: ehlang
	$(BUILD)/ehlang -o hello	$(EXAMPLES)/hello.eh

.PHONY: matrix
matrix: ehlang
	$(BUILD)/ehlang -o matrix $(EXAMPLES)/matrix.eh

.PHONY: select 
select: ehlang
	$(BUILD)/ehlang -o select $(EXAMPLES)/select.eh

.PHONY: 
run_hello: hello 
	./hello

$(BUILD):
	mkdir -pv $(BUILD)
	# mkdir build/libeh/

.PHONY: clean
clean:
	rm -rf *.o *.a *.out $(SRC)/parser.cpp $(SRC)/parser.hpp $(SRC)/lexer.cpp $(SRC)/parser.output $(BUILD)

