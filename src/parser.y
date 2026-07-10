%{
  #include "ast.hpp"
  ASTProgram *program; /* Root of the final ast */
  extern int yylex();
  /*TODO: look into how to implement yyerror with locations and such.*/
%}

%union{

}
