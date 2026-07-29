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
    
    TODO: introduce actual name-mangling of Eh functions.
    C stdlib functions should retain their c_prefix (since I don't want to tag).
    Mangle .Args(n) to .Args[n] and .Nargs() to .Nargs
    --It'll make implementing the function call conventions
      -much- more easy.

    Putchar and getchar can still call libc;
    they just need a wrapper Eh function -- which is the easiest way to
    send libc functions as callable function pointers to any Eh code.

*/
%{

  #include<cassert>
  #include<string>
  #include<iostream>
  #include<algorithm>
  #include<cctype>

  #include "parser.hpp"
  /* This is just going to check for stdlib-like identifiers. 
     The name mangling proper happens in parsing. 
  */
  #include "name_mangling.hpp"
  /* This has to match the signature defined in parser.y 
     From what I can find, generating the bridge can be a little unwieldy, 
     and this will make it such that it's easier to
     control the AST generation in parser.y

     NOTE: ParserDriver doesn't need to be exposed to the lexer for any reason,
     I don't think -> TODO: try removing it.
  */
  #define YY_DECL yy::Parser::symbol_type yylex(yyscan_t yyscanner, yy::location& loc, class ParserDriver& driver)
  
    /* Per this lovely example: 
     https://github.com/sunxfancy/flex-bison-examples/blob/master/elite2/lexer.l
     I am assuming it's because of the c-flex and cpp bison that these have to be done
     to avoid getting gnarly c/c++ weirdness.
     (Plus, less refactoring (yay).
    */
  #define YY_USER_ACTION loc.columns(yyleng);
  #define yyterminate() return Parser::make_YYEOF(loc)
  #define IDENTIFIER_LIMIT 32

  using namespace yy;
  using token = yy::Parser::token;
   /* I believe these are for string-literal tokens?
      I might just remove.

      symbol_type (token, loc) is a valid constructor and can be used
      for token literals.

      but use Parser::make_T(yytext, loc)
          or make_T(data, loc) for non-string types
   */
  using token_type = yy::Parser::token_type;

  #define TOKEN(T) Parser::symbol_type( token::T, loc )
  #define DATA_TOKEN(T, D) Parser::make_##T(D, loc)
  /* Any further forward decls should go in this block here.*/
  std::string replace_escape_chars(const std::string& in_str);
%}

 /* These generate the init/destroy functions for instanced 
    scanning. */
%option reentrant
 /* NOTE: this will need to be removed once to implement manifests */
%option noyywrap nounput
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

%{
  loc.step();
%}

  /* Rules Section: regexpr rules start at the first column of a new line*/

"\\".*\n {
        /* Single line Comments are indicated by the '\' character.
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

        */  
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
     /* I'm not sure whether trying to catch EOF \e is smart here.
        Neither for the null byte, but this still has yet to be tested.
     */
     case '\0':
     /* TODO: other control characters.*/
      {
        std::cerr << loc << ": " << "INVALID MODERN CONTROL CHARACTER " << "\\"<< ch <<" "<< std::endl;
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
      /* I'm not sure whether this will cause a problem or not. */
      case '0':{modern = '\0'; break;}
      case 'e':{modern = EOF; break;}
      /*TODO: add remaining control characters.*/
      default:
        break;
    }

    return DATA_TOKEN(CHARACTER, modern);
}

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
"*"                 {return TOKEN(ASTR);}
"=="                {return TOKEN(EQ);}
"!="                {return TOKEN(NEQ);}
">"                 {return TOKEN(GT);}
">="                {return TOKEN(GTEQ);}
"<"                 {return TOKEN(LT);}
"<="                {return TOKEN(LTEQ);}
"+"                 {return TOKEN(PLUS);}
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
"("                 {return TOKEN(LMOE);}
")"                 {return TOKEN(RMOE);}
":"                 {return TOKEN(COLON);}
";"                 {return TOKEN(SEMI);}
","                 {return TOKEN(COMMA);}


\"[^\"]*\"  { /*This is a string literal.
                At the moment replace_escape_chars doesn't do a proper
                swap (replace *t with \t and \ch.* with \\ch.*).

                TODO: update this comment once escape characters are handled.
                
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
    
   /* Create a string from yytext. */
   std::string identifier{yytext};
   if (identifier.size() > IDENTIFIER_LIMIT){
     std::cerr << loc << ": " << "INVALID IDENTIFIER SIZE: " << identifier.size()
      << "Must be lower than " << IDENTIFIER_LIMIT << std::endl;
      yyterminate();
   }
    
   /* There's no escape characters to swap
      per the grammar, so just transform to_lower. 
      Eh identifiers are case-insensitive. 

      --Except for stdlib identifiers.
      - Anything known to be part of the Eh Stdlib are currently mapped.
      - Anything dot-prefixed are assumed to be part of Eh Stdlib or Thoth,
        and are treated as "don't lowercase"
      
      - All identifiers get mangled according to the scheme in name_mangling.hpp
   */
   
   if (!eh_mangle::in_stdlib(identifier)) {
     std::transform(identifier.begin(), identifier.end(), identifier.begin(), [](unsigned char c) {
       return std::tolower(c);
     });
   }
    
   return DATA_TOKEN(IDENTIFIER, identifier);

}

0{OCTAL_DIGIT}* {
  /* 0-prefix octal literals.  Octal literals must have -at least- one digit,
     (that digit being 0).
     NOTE: stoull will throw an exception on an invalid parse.
  */

  unsigned long long out = std::stoull(yytext, nullptr, 8);
  return DATA_TOKEN(NUMBER, (size_t) out);
}

{NONZERO_DIGIT}{DIGIT}* {
  /* Decimal numbers cannot be 0-prefixed. The first digit must be nonzero. 
      std::stoull(string) will implicitly parse base 10
     */
  unsigned long long out = std::stoull(yytext);
  return DATA_TOKEN(NUMBER, (size_t) out);
}

${HEX_DIGIT}+ {
  /* Hex digits are prefixed with $ and -must- have at least one hex digit 
  */
  
  /* The first character is $--skip it and contruct the 
     string from the hex digits.*/
  unsigned long long out = std::stoull(yytext + 1, nullptr, 16);
  return DATA_TOKEN(NUMBER, (size_t) out);
}
          
[[:space:]] { /* Eat whitespace */ }

.       {std::cerr << loc << ": " << "Unknown token!" << " " << yytext << std::endl; yyterminate();}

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

        /* TODO: modern ascii \escape_char replacement.
           These need an additional \\ added to them.
           --> this needs to call a boolean-function to switch
           on the characters or incur a giant if-else ladder
        */
      } else {
        replaced.push_back(ch);
      } 
  }

  return replaced;
}
