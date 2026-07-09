BUILD=build
SRC=src
CFLAGS=-Wall -Wextra -pedantic
# DEBUGGING
CFLAGS+=-g

BINDIR=usr/local/bin
LIBDIR=usr/local/lib

.PHONY: all
all: ehlang stdlib

.PHONY: install
install: all
	install -m 557 $(BUILD)/ehlang $(BINDIR)/ehlang
	# TODO: Figure out how the stdlib is going to work.
	# install $(BUILD)/libeh.a $(LIBDIR)/libeh.a

# TODO: Preprocessor stuff -> Eh supports manifests and includes

pp_parser.cpp: pp_parser.y
	bison -d -o $(SRC)/$@ $^

pp_parser.hpp: pp_parser.cpp

pp_lexer.cpp: pp_lexer.l pp_parser.hpp
	lex -o $(SRC)/$@ $^

# It's been a while since I've made a makefile, these are just so that I don't remember
# having to re-look up what I've done here.
# NTS: $@ = automatic variable for "program name"
# 	 	 $^ = automatic variable for "all prerequisites"
parser.cpp: parser.y
	bison -d -o $(SRC)/$@ $^

parser.hpp: parser.cpp 

lexer.cpp: lexer.l parser.hpp
	lex -o $(SRC)/$@ $^

ehlang: pp_parser.cpp pp_lexer.cpp parser.cpp lexer.cpp main.cpp $(BUILD)
	$(CXX) $(LD_FLAGS) $(CFLAGS) -o $(BUILD)/$@ $(SRC)/*.cpp

# The plan here is to compile the eh stdlib using the eh compiler
# This may change, and may instead link with libc.
stdlib: ehlang
	echo "IMPLEMENT THE STDLIB"

$(BUILD):
	mkdir -pv $(BUILD)
	# mkdir build/libeh/

.PHONY: clean
clean:
	rm -rf *.o *.a *.out $(SRC)/parser.cpp $(SRC)/parser.hpp $(SRC)/lexer.cpp $(BUILD)

