%{

  #include<string>
  #include <sstream>
  #include "parser.hpp"

  /* This has to match the signature defined in parser.y 
     From what I can find, generating the bridge can be a little unwieldy, 
     and this will make it such that it's easier to
     control the AST generation in parser.y

     TODO: Refactor all calls to yyterminate to, instead, log the error information
     and set an error in ParserDriver.

  */
  
  #define YY_DECL yy::Parser::symbol_type yylex(yyscan_t yyscanner, yy::location& loc, class ParserDriver& driver)
  
  #define YY_USER_ACTION update_loc(loc, yytext, yyleng);
  #define yyterminate() return Parser::make_YYEOF(loc)
  #define IDENTIFIER_LIMIT 32

  using namespace yy;
  using token = yy::Parser::token;
  using token_type = yy::Parser::token_type;

  #define TOKEN(T) Parser::symbol_type( token::T, loc )
  #define DATA_TOKEN(T, D) Parser::make_##T(D, loc)
  std::string replace_escape_chars(const std::string& in_str);
  /* Flex doesn't really -do- location tracking--it exposes machinery to keep track.
     This function just bumps lines on newline chars, otherwise, it bumps the columns.
  */
  void update_loc(yy::location &l, const char* text, int len);
%}

 /* These generate the init/destroy functions for instanced 
    scanning. */
%option reentrant
 /* NOTE: this will need to be removed once to implement manifests */
%option noyywrap
%option batch debug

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
PRINTABLE_ASCII ([[:alnum:]]|{PUNCT})
 /*Defined to be the union of LETTER and {., _}*/
ALPHA_CHARACTER ([\._]|{LETTER})


%%

%{
  loc.step();
%}

  /* Rules Section: regexpr rules start at the first column of a new line*/

"\\".*\n {
          /* Single line comments: from \ up to the next newline */
        }

\'[^\']\' {
  /* For now, this will "validate" that an "invalid" (modern)
     escaped char, e.g. \n hasn't been passed in. 
     --If/when exposing modern conveniences, this should be changed
       accordingly 

     --bytes are limited to 1 character in Eh, so this would -technically-
       be a violation of the specification.
     -- TODO: factor the switch case into a "is_esc_ascii" function or similar
        -> this needs to be escaped in the string swap method below, 
           since the Original Eh had \n as two valid characters.
  */
   char ch = yytext[1];
   switch (ch) {
     case '\n':
     case '\t':
     case '\r':
     case '\0':
     /* TODO: other control characters.*/
      {
        // TODO: swap this over to the error module once impemented.
        // TODO: these should be ostream.
        std::stringstream istream("Invalid modern control character: ");
        istream << "\\" << ch;
        driver.set_parse_error(loc.begin.line, loc.begin.column, istream.str());
        yyterminate();
      }
      default: break;
   }

   return DATA_TOKEN(CHARACTER, ch);

}
\'\*[^\']\' { /* This is an 'historical' escaped character pattern, eg *t */
    char ch = yytext[2];
    char modern = '\n';
    switch (ch) {
      case 'n':break;
      case 't':{modern = '\t'; break;}
      case 'r':{modern = '\r'; break;}
      case '0':{modern = '\0'; break;}
      case 'e':{modern = EOF; break;}
      /*TODO: add remaining control characters.*/
      default:
        break;
    }

    return DATA_TOKEN(CHARACTER, modern);
}

 /* TODO: these will need to branch on the state of the driver.
  * Ideally, this will instead use a flex state, but 
  * since manifests appear in the global scope (in parsing),
  * this is trickier than it needs to be.
  * The alternative is exclusive rules, but it doesn't really change
  * the crustiness.
  * */
"auto"              {return TOKEN(AUTO);}
"extrn"             {return TOKEN(EXTRN);}
"repeat"            {return TOKEN(REPEAT);}
"for"               {return TOKEN(FOR);}
"while"             {return TOKEN(WHILE);}
"break"             {return TOKEN(BREAK);}
"next"              {return TOKEN(NEXT);}
"goto"              {return TOKEN(GOTO);}
"return"            {return TOKEN(RETURN);}
"if"                {return TOKEN(IF);}
"else"              {return TOKEN(ELSE);}
"select"            {return TOKEN(SELECT);}
"case"              {return TOKEN(CASE);}
"default"           {return TOKEN(DEFAULT);}
"::"                {return TOKEN(RANGE_OP);} 
"enable"            {return TOKEN(ENABLE);}
"disable"           {return TOKEN(DISABLE);}
"twit"              {return TOKEN(TWIT);}
                   /* NOTE: I believe that token-literals can just be constructed
                      and accessed? I am unsure.*/
"="                 {return TOKEN(ASSIGN);}
"+="                {return TOKEN(PLUSEQ);}
"-="                {return TOKEN(MINUSEQ);}
"*="                {return TOKEN(TIMESEQ);}
"/="                {return TOKEN(DIVEQ);}
"%="                {return TOKEN(MODEQ);}
">>="               {return TOKEN(RSHIFTEQ);}
"<<="               {return TOKEN(LSHIFTEQ);}
"&="                {return TOKEN(ANDEQ);}
"^="                {return TOKEN(XOREQ);}
"|="                {return TOKEN(OREQ);}
"&"                 {return TOKEN(AMP);}
"*"                 {if (driver.recording_macro()) return DATA_TOKEN(STRING_CONST, yytext); else return TOKEN(ASTR);}
"=="                {return TOKEN(EQ);}
"!="                {return TOKEN(NEQ);}
">"                 {return TOKEN(GT);}
">="                {return TOKEN(GTEQ);}
"<"                 {return TOKEN(LT);}
"<="                {return TOKEN(LTEQ);}
"+"                 {if (driver.recording_macro()) return DATA_TOKEN(STRING_CONST, yytext); else return TOKEN(PLUS);}
"-"                 {return TOKEN(MINUS);}
"/"                 {return TOKEN(DIV);}
"%"                 {return TOKEN(MOD);}
"|"                 {return TOKEN(BITOR);}
"^"                 {return TOKEN(XOR);}
"&&"                {return TOKEN(LAND);}
"||"                {return TOKEN(LOR);}
                    /* NOTE: all shifts are logical in Eh (no sign extension).*/
">>"                {return TOKEN(RSHIFT);}  
"<<"                {return TOKEN(LSHIFT);}
"?"                 {return TOKEN(QUERY);}
"++"                {return TOKEN(INC);}
"--"                {return TOKEN(DEC);}
"~"                 {return TOKEN(BITNOT);}
"!"                 {return TOKEN(LNOT);}
   /*The three brackets, Curly, Larry, and Moe */
"{"                 {return TOKEN(LCURLY);}
"}"                 {return TOKEN(RCURLY);}
"["                 {return TOKEN(LLARRY);}
"]"                 {return TOKEN(RLARRY);}
"("                 {if (driver.recording_macro()) return DATA_TOKEN(STRING_CONST, yytext); else return TOKEN(LMOE);}
")"                 {if (driver.recording_macro()) return DATA_TOKEN(STRING_CONST, yytext); else return TOKEN(RMOE);}
":"                 {return TOKEN(COLON);}
";"                 {return TOKEN(SEMI);}
","                 {return TOKEN(COMMA);}


\"[^\"\r\n]*\"  { 
  /*This is a string literal.
  - Legal escape characters prefixed with *ch get replaced with \ch
  - Backslashes get escaped.
  - Strings are only single-line
  
    NOTE: yytext -keeps- quotation marks as literals.
    replace_escape_chars will drop the last quotation mark for free,
    but it will not prune the first one, so the substr has to be from
    yytext[1]
  */
  
  std::string string_const = replace_escape_chars(&yytext[1]);
  
  return DATA_TOKEN(STRING_CONST, string_const);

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
    if (driver.recording_macro()) {
        return DATA_TOKEN(IDENTIFIER, yytext);
    }

   /* Create a string from yytext. */
   std::string identifier{yytext};

   if ( auto sub = driver.get_manifest(identifier); nullptr != sub ){
      /* This means there's a manifest substitution to make,
       * so we have to yyunput. */

      for (auto it = sub -> rbegin(); it < sub -> rend(); ++it) {
        unput(*it);
      }
      /* This is terrible, but I'm curious to see if it works. */
      goto skip; 
   }

   if (identifier.size() > IDENTIFIER_LIMIT){
      std::stringstream istream("Invalid identifier size: ");
      istream << identifier.size() << "Must be lower than " << IDENTIFIER_LIMIT;
      driver.set_parse_error(loc.begin.line, loc.begin.column, istream.str());
      yyterminate();
   }
   
   return DATA_TOKEN(IDENTIFIER, identifier);
   skip:
      ;
}

0{OCTAL_DIGIT}* {
  if (driver.recording_macro()) {
    return DATA_TOKEN(STRING_CONST, yytext);
  }
  /* 0-prefix octal literals.  Octal literals must have -at least- one digit,
     (that digit being 0).
     NOTE: stoull will throw an exception on an invalid parse.
  */

  unsigned long long out = std::stoull(yytext, nullptr, 8);
  return DATA_TOKEN(NUMBER, (size_t) out);
}

{NONZERO_DIGIT}{DIGIT}* {
  if (driver.recording_macro()) {
    return DATA_TOKEN(STRING_CONST, yytext);
  }
  /* Decimal numbers cannot be 0-prefixed. The first digit must be nonzero. 
      std::stoull(string) will implicitly parse base 10
     */

  unsigned long long out = std::stoull(yytext);
  return DATA_TOKEN(NUMBER, (size_t) out);
}

${HEX_DIGIT}+ {
  /* Hex digits are prefixed with $ and -must- have at least one hex digit 
  */

  if (driver.recording_macro()) {
    return DATA_TOKEN(STRING_CONST, yytext);
  }
  
  /* The first character is $--skip it and contruct the 
     string from the hex digits.*/
  unsigned long long out = std::stoull(yytext + 1, nullptr, 16);
  return DATA_TOKEN(NUMBER, (size_t) out);
}
          
[[:space:]] { if (driver.recording_macro()){
    if (*yytext == '\n'){
     return TOKEN(NEWLINE);
    }
    else {
        return DATA_TOKEN(WHITESPACE, *yytext);
    }
  }
}

.       { 
  driver.set_parse_error(loc.begin.line, loc.begin.column, std::string("Unknown token: ") + yytext);
  yyterminate();
}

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
            {
              replaced.push_back('\n');
              i++;
              break;
            }
          case 't':
            {
              replaced.push_back('\t');
              i++;
              break;
            }
          case 'r':
            {
              replaced.push_back('\r');
              i++;
              break;
            }
          case '0':
            {
              replaced.push_back('\0');
              i++;
              break;
            }
          case 'e':
            {
              replaced.push_back(EOF);
              i++;
              break;
            }
          default:
            { 
              replaced.push_back(ch);
              replaced.push_back(ch2);
              i++;
             break;
            }
        }
      } else if (ch == '\\'){
        /* Add an additional \ to escape the backslash. */
        replaced.push_back(ch);
        replaced.push_back(ch);
      }
      else {
        replaced.push_back(ch);
      } 
  }

  return replaced;
}

void update_loc(yy::location &l, const char* text, int len) {
  for (int i = 0; i < len; ++i ) {
    if (text[i] == '\n') l.lines(1);
    else l.columns(1);
  }
}
