#pragma once
// These need to be defined per the generated output for the unity build to work
// Separating the translation units eliminates the problem, but they're being
// skipped over by an include in the parser (because flex and bison being what
// they are)
#ifndef YY_BUFFER_NEW
#define YY_BUFFER_NEW 0
#define YY_BUFFER_NORMAL 1
#define YY_BUFFER_EOF_PENDING 2
#endif

#include "parser/lexer.cpp"
#include "parser/parser.cpp"
