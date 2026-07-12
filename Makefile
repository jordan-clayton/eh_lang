BUILD=build
SRC=src
CFLAGS=-Wall -Wextra -pedantic
# DEBUGGING
CFLAGS+=-g

BINDIR=usr/local/bin
LIBDIR=usr/local/lib
# llvm configuration flags.
LLVM=`llvm-config --cxxflags --ldflags --system-libs --libs-all`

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
	bison -Wcounterexamples -v -d -o $@ $^

.PHONY: $(SRC)/parser.hpp
$(SRC)/parser.hpp: $(SRC)/parser.cpp 

.PHONY: $(SRC)/lexer.cpp
$(SRC)/lexer.cpp: $(SRC)/lexer.l $(SRC)/parser.hpp
	lex -o $@ $^

.PHONY: parser
parser: $(SRC)/parser.cpp $(SRC)/lexer.cpp

# NOTE: This should instead factor out the glob construct into a $(SRCFILES) or similar
#       when the actual parser is up and running.
.PHONY: ehlang
ehlang: parser $(SRC)/main.cpp $(BUILD) # pp_parser.cpp pp_lexer.cpp
	$(CXX) $(LLVM) $(LD_FLAGS) $(CFLAGS) -o $(BUILD)/$@ $(SRC)/*.cpp

# The plan here is to compile the eh stdlib using the eh compiler
# This may change, and may instead link with libc.
stdlib: ehlang
	echo "IMPLEMENT THE STDLIB"

$(BUILD):
	mkdir -pv $(BUILD)
	# mkdir build/libeh/

.PHONY: clean
clean:
	rm -rf *.o *.a *.out $(SRC)/parser.cpp $(SRC)/parser.hpp $(SRC)/lexer.cpp $(SRC)/parser.output $(BUILD)

