/* NOTE: flex will copy any valid comment it sees into the generated.hpp
   Any of the following locations with a C-style multi-line comment are valid:
   - Code blocks
   - In the rules section on a newline with one or more whitespace chars.
   - *directly* after a regex in the rules section.
   - Inside the flex code block that follows a rule.
   - After a flex code block.
   - User code section
   - State Definitions Section, but not on the %options line

   Rule of thumb:  Newline + any number of whitespaces is fine for a comment.
   TODO: delete this top-level comment onces the lexer is done.
   (or replace it with some sort of meaningful text.)
   TODO TWICE: remove all the "learning" comments once the lexer is done.
   ** or don't? It doesn't really matter--everything gets stripped out anyway.

   For now, since I'm very new to flex, the in-file comments are 
   a gentle reminder.

   SEE: https://docs.jade.fyi/gnu/flex.html#Comments-in-the-Input
   (Also, thanks Jade, you're rad!).

   - NOTE TO SELF: -- there is a getchar()/putchar() function mentioned in the
    specification -> these will need to be mangled.

*/
%{

  /* This is a code block; it gets copied verbatim.*/

  /* Since C is forward-declared, these headers have to be in a
     code-block at the top level.
     The user code section gets emitted verbatim (afaik) after the
     generated lexer code, which would make it such that
     lexer.hpp/cpp won't compile.
   */
  #include<cassert>
  #include<string>
  #include<iostream>
  #include<algorithm>
  #include<cctype>
  /*  parser.hpp contains all the tokens and type information;
      to my knowledge, it doesn't expose too much of the driver code,
      but it will expose yylval, etc to interface with the bison parser. */

    /* OKAY so, this is a cheap and dinky hack;
        The proper solution is to include %code requires{ast.hpp}
        in parser.y.
       */
  #include "ast.hpp"
  #include "parser.hpp"
  #include "reserved_identifiers.hpp"
  #define IDENTIFIER_LIMIT 32
  /* Any further forward decls should go in this block here.*/
  std::string replace_escape_chars(const std::string& in_str);
  
  /* I expect there to be a small amount of overlap with libc functions.
     Since this language was invented in 1976, I -assume- there 
     are -very few- symbols that overlap.
     -- such that it should be sufficient to maintain a record,
        check for them during lexing,
        and mangle the name to c_fnname, e.g. c_getchar().
     
     -- it may also be such that the Eh function symbols that overlap
        have an interface mismatch with how things are done in libc.

     -- This will get updated with smarter mangling once I can locate
        some more information; then these functions can be replaced with
        their Eh equivalents.

     TODO: perform name mangling for getchar();
  */

%}

%option noyywrap

  /* State defintions section: Anywhere before the rules section. 
     ** Define any custom character classes here to avoid re-typing out
     annoying regexpr over-and-over **
  */
DIGIT [[:digit:]]
NONZERO_DIGIT [1-9]
OCTAL_DIGIT [0-7]
HEX_DIGIT [0-9a-fA-F]
LETTER [a-zA-Z]
PUNCT [-!"\#$%&'()+,./:;<=>?@\[\\\]^_`{|}~]
 /*NOTE: printable-ascii is defined to lack the * character, specificially
   in the specification. 
   NOTE TWICE: byte-literals are going to have explicit regexes
   to accommodate historical/modern toggling.

   NOTE TWICE: Flex has a set-difference operator.
   */
PRINTABLE_ASCII ([[:alnum:]]|{PUNCT})
 /*Defined to be the union of LETTER and {., _}*/
ALPHA_CHARACTER ([\._]|{LETTER})


%%
  /* Rules Section: regexpr rules start at the first column of a new line*/

"\\".*\n {
        /*Single line Comments are indicated by the '\' character.
          I'm not sure yet whether flex will freak out with 
          \n and other modern escaped characters--the might
          just work out of the box?

          I'm not yet decided on whether '\t' and similar
          appearances should actually be escaped
            -- so far as I know, no "eh" code exists on the public internet.
               but, if it does, I think this compiler should
               properly handle legacy code.

            -- I'm considering exposing a "historical/modern/hybrid" toggle
               to the compiler context -> and this shall, at some point,
               be exposed to the lexer/parser combo.

        */  }

\'[^\']\' {
  /* For now, this will "validate" that an "invalid" (modern)
     escaped char, e.g. \n hasn't been passed in. 
     --If/when exposing modern conveniences, this should be changed
       accordingly 

     --bytes are limited to 1 character in Eh, so this would -technically-
       be a violation of the specification.
  */
   char ch = yytext[1];
   switch (ch) {
     case '\n':
     case '\t':
     /* TODO: other control characters -> also, lol, test that the control character gets escaped properly.*/
      {
        std::cerr << "INVALID MODERN CONTROL CHARACTER " << "\\"<< ch <<" "<< std::endl;
        yyterminate();
      }
      default: break;
   }

   yylval.character = ch;

   return CHARACTER;

}
\'\*[^\']\' { /* This is an 'historical' escaped character pattern, eg *t */
    char ch = yytext[2];
    char modern = '\n';
    switch (ch) {
      /*TODO: add the control characters and do the swap here.*/
      default:
        break;
    }

    yylval.character = modern;
    return CHARACTER;
}

"auto"              {return AUTO;}
"extrn"             {return EXTRN;}
"repeat"            {return REPEAT;}
"for"               {return FOR;}
"while"             {return WHILE;}
"break"             {return BREAK;}
"next"              {return NEXT;}
"goto"              {return GOTO;}
"return"            {return RETURN;}
"if"                {return IF;}
"else"              {return ELSE;}
"select"            {return SELECT;}
"case"              {return CASE;}
"::"                {yylval.token = RANGE_OP; return RANGE_OP;} 
"enable"            {return ENABLE;}
"disable"           {return DISABLE;}
"twit"              {return TWIT;}
"="                 {yylval.token = ASSIGN;return ASSIGN;}
"+="                {yylval.token = PLUSEQ;return PLUSEQ;}
"-="                {yylval.token = MINUSEQ;return MINUSEQ;}
"*="                {yylval.token = TIMESEQ;return TIMESEQ;}
"/="                {yylval.token = DIVEQ;return DIVEQ;}
"%="                {yylval.token = MODEQ;return MODEQ;}
">>="               {yylval.token = RSHIFTEQ;return RSHIFTEQ;}
"<<="               {yylval.token = LSHIFTEQ;return LSHIFTEQ;}
"&="                {yylval.token = ANDEQ;return ANDEQ;}
"^="                {yylval.token = XOREQ;return XOREQ;}
"|="                {yylval.token = OREQ;return OREQ;}
"&"                 {yylval.token = AMP;return AMP;}
"*"                 {yylval.token = ASTR;return ASTR;}
"=="                {yylval.token = EQ;return EQ;}
"!="                {yylval.token = NEQ;return NEQ;}
">"                 {yylval.token = GT;return GT;}
">="                {yylval.token = GTEQ;return GTEQ;}
"<"                 {yylval.token = LT;return LT;}
"<="                {yylval.token = LTEQ;return LTEQ;}
"+"                 {yylval.token = PLUS;return PLUS;}
"-"                 {yylval.token = MINUS;return MINUS;}
"/"                 {yylval.token = DIV;return DIV;}
"%"                 {yylval.token = MOD;return MOD;}
"|"                 {yylval.token = BITOR;return BITOR;}
"^"                 {yylval.token = XOR;return XOR;}
"&&"                {yylval.token = LAND;return LAND;}
"||"                {yylval.token = LOR;return LOR;}
                    /* NOTE: all shifts are logical in Eh (no sign extension).*/
">>"                {yylval.token = RSHIFT;return RSHIFT;}  
"<<"                {yylval.token = LSHIFT;return LSHIFT;}
"?"                 {yylval.token = QUERY;return QUERY;}
"++"                {yylval.token = INC;return INC;}
"--"                {yylval.token = DEC;return DEC;}
"~"                 {yylval.token = BITNOT;return BITNOT;}
"!"                 {yylval.token = LNOT;return LNOT;}
   /*The three brackets, Curly, Larry, and Moe */
"{"                 {yylval.token = LCURLY;return LCURLY;}
"}"                 {yylval.token = RCURLY;return RCURLY;}
"["                 {yylval.token = LLARRY;return LLARRY;}
"]"                 {yylval.token = RLARRY;return RLARRY;}
"("                 {yylval.token = LMOE;return LMOE;}
")"                 {yylval.token = RMOE;return RMOE;}
":"                 {yylval.token = COLON;return COLON;}
";"                 {yylval.token = SEMI;return SEMI;}
","                 {yylval.token = COMMA;return COMMA;}


\"[^\"]*\"  { /*This is a string literal.
                At the moment replace_escape_chars doesn't do a proper
                swap (replace *t with \t and \ch.* with \\ch.*).

                TODO: update this comment once escape characters are handled.
                */

                std::string *str_const_heap = new std::string(yytext, yyleng);
                *str_const_heap = replace_escape_chars(yytext);
                
                /* NOTE: this is planned to be changed over to move semantics */
                yylval.str = str_const_heap;
                return STRING_CONST;

}
 
{ALPHA_CHARACTER}({ALPHA_CHARACTER}|{DIGIT})*  {
  /* Identifiers are case-insensitive are restricted to 32 characters in 
     length. 

     It is legal, but ill-advised to begin identifiers with a dot '.'.
     These are not strictly, but practically, reserved for
     identifiers and Thoth syscalls.
    
     (While I'm unaware whether Thoth is running on a machine today,
      a subset of the stdlib will exist.
      .Nargs() and .Arg(n), in addition to others whose
      defintions, semantics, and implementations are known.)
  */
    
   /* Create a string from yytext. */
   std::string identifier{yytext};
   if (identifier.size() > IDENTIFIER_LIMIT){
     std::cerr << "INVALID IDENTIFIER SIZE: " << identifier.size()
      << "Must be lower than " << IDENTIFIER_LIMIT << std::endl;
      yyterminate();
   }
    
   /* There's no escape characters to swap
      per the grammar, so just transform to_lower. 
      Eh identifiers are case-insensitive. 
      -- EXCEPT in the case of either .Args(n) .Nargs()
      -- These are no-mangle explicitly such that their original functionality
         can be emulated as closely as possible. */
   
   std::string_view arg_test{ARGS, ARGS_LEN};
   std::string_view narg_test{NARGS, NARGS_LEN};
    
    /* Check whether we have a match with Arg or Narg.
       If we do not, then it's a "regular" identifier that can
       be mangled into lowercase 
     */
   if (arg_test != identifier && narg_test != identifier) {
     std::transform(identifier.begin(), identifier.end(), identifier.begin(), [](unsigned char c) {
       return std::tolower(c);
     });
   }
    
   std::string *idt_heap = new std::string(identifier);
 
   /* Move the string struct to the heap before returning. 
      TODO: swap to unique_ptr and move semantics (bison).
   */
   yylval.str = idt_heap;
   return IDENTIFIER;

}

0{OCTAL_DIGIT}* {
  /* 0-prefix octal literals.  Octal literals must have -at least- one digit,
     (that digit being 0).
     NOTE: stoull will throw an exception on an invalid parse.
  */

  unsigned long long out = std::stoull(yytext, nullptr, 8);
  yylval.integer = (size_t) out;
  return NUMBER;
}

{NONZERO_DIGIT}{DIGIT}* {
  /* Decimal numbers cannot be 0-prefixed. The first digit must be nonzero. 
      std::stoull(string) will implicitly parse base 10
     */
  unsigned long long out = std::stoull(yytext);
  yylval.integer = (size_t) out;
  return NUMBER;
}

${HEX_DIGIT}+ {
  /* Hex digits are prefixed with $ and -must- have at least one hex digit 
  */
  
  /* The first character is $--skip it and contruct the 
     string from the hex digits.*/
  unsigned long long out = std::stoull(yytext + 1, nullptr, 16);
  yylval.integer = (size_t) out;
  return NUMBER;
}
          
[[:space:]] { /* Eat whitespace */ }

.       {std::cerr << "Unknown token!" << " " << yytext << std::endl; yyterminate();}

%%

  /*This is the user code section*/

std::string replace_escape_chars(const std::string& in_str){
   /*NOTE: str.find_first_of() runs in parallel, but the input string is treated like a set of chars.
     If it can be used at all, it should. Otherwise, do a manual swap in place.
     Only parallelize a "search" for escape chars, and not the character replacement.
   */
  
  if (in_str.empty()) return in_str;

  std::string replaced = "";
  replaced.reserve(in_str.size());

  for(size_t i = 0; i < in_str.size() - 1; ++i) {
      char ch = in_str[i];

      if (ch == '*') {
        // Check the next character to see if we've got an escape character.
        char ch2 = in_str[i + 1];
        switch (ch2) {
          case 'n':
          case 't':
            /* TODO: fill in the rest of the escape char cases.*/
            {
              replaced.push_back('\\');
              replaced.push_back(ch2);
              i++;
              break;
            }
          default:
            {replaced.push_back(ch);
             replaced.push_back(ch2);
             i++;
             break;
            }
        }

        /* TODO: regular \escape_char replacement. */
      } else {
        replaced.push_back(ch);
      } 
  }
  
  return replaced;
}
