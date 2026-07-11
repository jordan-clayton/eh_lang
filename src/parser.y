%{
  #include<iostream>
  #include "ast.hpp"
  ASTStatementList *program; /* Root of the final ast */
  extern int yylex();
  /*TODO: look into how to implement yyerror with locations and such.
    Right now, this is very bare-bones. Location data is todo*/
  void yyerror(const char *s) { std::cerr << "ERROR: " << s << std::endl;}
%}

/* NOTE: I think it -should- be possible to handle the manifests (macros)
   as part of the grammar parsing--as far as I know, it's possible to
   use flex states and hijack the token stream during parsing.
   More on this in implementation_notes.txt
*/

/*Add class pointers as required*/
%union{
  /*I'm not quite sure whether the base-base class needs to really be here*/
  std::unique_ptr<AST> ast;
  std::unique_ptr<ASTExpr> expr;
  std::unique_ptr<ASTStatement> statement;
  /*This could just fold into ASTStatement*, but I think keeping it explicit
    is easier to reason about.  This may change, but for now, keep as is.

    NOTE: this has to be a raw pointer, since it's going to be
    read and deleted from main 
    (to get the AST over to the processing driver)
    It will be written into here.
    */
  ASTStatementList* statement_list;
  std::unique_ptr<std::vector<std::unique_ptr<ASTExpr>>> exprs;
  std::unique_ptr<std::vector<std::unique_ptr<ASTStatement>>> statements;
  std::unique_ptr<std::string> str;
  int token;
  /* *** parsing from a literal character to char happens in lexing,
         this includes the escape character swapping *** */
  char character;
  /* *** parsing from literal chars to size_t happens in lexing *** */
  size_t integer;
}


/* NONTERMINALS */

/*NOTE: program -could- be upcasted to ASTStatement.
  For now, this is easier to reason about.*/
%type <statement_list> program

/* ALL nonterminals that inherit from ASTExpr should be placed here
   i.e. These result in an actual AST node. */
%type <expr> ident value lvalue byte_name
/* ALL nonterminals that inherit from ASTSTatement should be placed here
   i.e. These result in an actual AST node. */
%type <statement> if_stmt fn_decl transfer_stmt

/*All nonterminals that evaluate to a vector of ASTExprs should be placed here*/
%type <exprs> call_args
/*All nonterminals that evaluate to a vector of ASTExprs should be placed here*/
%type <statements> auto_defns_list

/* Anything that returns a literal token up the parse tree should be put here */
%type <token> binop unop assign

/* TOKENS */
/* String tokens */
%token <str> IDENTIFIER STRING_CONST
/* Char literals */
%token <character> CHARACTER
/* Integral */
%token <integer> NUMBER

/*NOTE: this is still WIP, some tokens might instead be 
  returned as literal characters if it's easier */

/*NOTE TWICE: I don't know how bison handles tokens
  -> and it's a little gross to bring parser.hpp into
     the ast (i.e. a circular dependency) 
  -> I know it's -much- less error prone to let bison/flex
     enjoy each others' company than to implement my own
     token enumeration
  -> A handcrafted parser avoids this issue, entirely,
     but for now I think this is probably best to leave to bison/flex

  -> it -should- be fine to bring in parser.hpp into ast.cpp
     for codegen, but expect there might be some compilation errors due to the circular dependency problem.
     */



/* KEYWORDS */
/* auto break case default disable else enable extrn for goto if next return select while repeat */
%token AUTO EXTRN
/* Control Flow */
%token REPEAT FOR WHILE BREAK NEXT GOTO RETURN IF ELSE
%token SELECT CASE DEFAULT
/* Interrupt Control */
%token ENABLE DISABLE
/* Assignment */
%token ASSIGN PLUSEQ MINUSEQ TIMESEQ DIVEQ MODEQ 
%token RSHIFTEQ LSHIFTEQ ANDEQ XOREQ OREQ

/* MULTIPLE SEMANTIC (unary and binary):
  -Bitwise And (binary)
  -Address operator (unary)
*/
%token AMP 
/* As does asterisk */
%token ASTR

/* Binops (that aren't assignment)  */
/* Relational  */
%token EQ NEQ GT GTEQ LT LTEQ
/* Arithmetic */
%token PLUS MINUS
%token DIV MOD
/* Bitwise */
%token BITOR XOR
/* Logical */
%token LAND LOR LSHIFT RSHIFT
/* Special*/
/* The ternary ? */
%token QUERY

/* Unary ops (non-pointer) */
/* Arithmetic */
%token INC DEC
/* Bitwise */
%token BITNOT 
/* Logical */
%token LNOT 

/* Syntax tokens */
/* ( )
-> technically this could (should) be something like 
   LPAREN, RPAREN

-> but these are unambiguous and more *fun*
*/
%token LMOE RMOE
/* { }*/
%token LCURLY RCURLY
/* [ ] 
-> technically this could (should) be something like 
   LSQUARE, RSQUARE
*/
%token LLARRY RLARRY

%token COLON SEMI COMMA

/* TODO: add remaining tokens that I've inevitably forgotten */

/* Assignment and array (indexing) operations are right-associative */
/* Everything else is left associative */
%right ASSIGN PLUSEQ MINUSEQ TIMESEQ DIVEQ MODEQ
%left QUERY
%left LOR
%left LAND
%left EQ NEQ GT GTEQ LT LTEQ
%left PLUS MINUS
%left ASTR DIV MOD
%left LSHIFT RSHIFT AMP XOR BITOR
%precedence UNARY
/* The specification indicates that array indexing and 
   function calls are also highest precedence.
   Since these are both in the AST, I don't think
   a precedence rule actually applies here.

   The original Eh compiler would have directly 
   evaluated and then emitted machine code, 
   (as evidenced by Auto decl rules),
   and thus would have needed to adhere to the
   precedence rules in section 7.7.

   POSTFIX is still useful for disambiguating:
   Expressions like: ++i++ in the grammar.
   -This is well-defined as a:
    ASTPreInc(ASTPostInc(i))

   NTS: remember %prec PRECSYM after the production rule,
   and before the bison execution block
*/
%precedence POSTFIX

% start program

%%

/* TODO: actual grammar productions (see grammar.txt) 
   The grammar in full uses nonterminals to describe pretty much everthing
   And the actual set members that make up regexpr are the "terminals" for the most part.

   For nonterminals that can be described using regular languages (i.e. regexpr)
   (e.g. string-constant, identifiers, numeric constants, "alpha-character", "printable-ascii", etc.)
   Handle in the lexer instead -- as they are effectively tokens.
*/


