%{
  #include<iostream>
  #include<memory>
  #include "ast.hpp"
  /* For runtime debugging. */
  #define YYDEBUG 1

  ASTStatementList *program; /* Root of the final ast */
  extern int yylex();
  /*TODO: look into how to implement yyerror with locations and such.
    Right now, this is very bare-bones. Location data is todo*/
  void yyerror(const char *s) { std::cerr << "ERROR: " << s << std::endl;}

%}

 /*
    ** WHEN ** the parser is error-free, process the output and
    check the parse trees.
 */

/* NOTE: I think it -should- be possible to handle the manifests (macros)
   as part of the grammar parsing--as far as I know, it's possible to
   use flex states and hijack the token stream during parsing.
   More on this in implementation_notes.txt
*/

/*Add class pointers as required
  NOTE: this should be swapped over to std::variant -> but this will
  require significant changes to the flex lexer.
  
  Bison does support move semantics, but the flex lexing api changes
  over from the union to yylval -> build<...> to call a std::variant constructor.

*/

  /* MAJOR NOTE: look into bison's mechanisms for cheating the grammar
     the specification sheet is written with explicit evaluation rules
     so that the <value> production is well-defined.

     (Or: refactor problematic productions like:
        value binop value so that they're only left-recursive. )
  */

%union{
  /*I'm not quite sure whether the base-base class needs to really be here */
  AST *ast;
  ASTExpr *expr;
  ASTSTatement *statement;
  /*This could just fold into ASTStatement*, but I think keeping it explicit
    is easier to reason about.  This may change, but for now, keep as is.

    NOTE: this has to be a raw pointer, since it's going to be
    read and deleted from main 
    (to get the AST over to the processing driver)
    It will be written into here.
    */
  ASTStatementList* statement_list;
  std::vector<std::unique_ptr<ASTExpr>> *exprs;
  std::vector<std::unique_ptr<ASTStatement>> *statements;
  std::string *str;
  int token;
  /* *** parsing from a literal character to char happens in lexing,
         this includes the escape character swapping *** */
  char character;
  /* *** parsing from literal chars to size_t happens in lexing *** */
  size_t integer;
}

%{
  /* The swap to move semantics and std::variant is TODO: */
  /*using std::unique<AST> = ASTRc; */
%}


/* NONTERMINALS */

/*NOTE: program -could- be upcasted to ASTStatement.
  For now, this is easier to reason about,

  But it should probably be swapped over to unique pointer.
*/
%type <statement_list> program

/* ALL nonterminals that inherit from ASTExpr should be placed here
   i.e. These result in an actual AST node. */
%type <expr> identifier value
/* ALL nonterminals that inherit from ASTSTatement should be placed here
   i.e. These result in an actual AST node. */
%type <statement> if_statement 

/*All nonterminals that evaluate to a vector of ASTExprs should be placed here*/
%type <exprs> fn_args
/*All nonterminals that evaluate to a vector of ASTExprs should be placed here*/
%type <statements> auto_defns_list

/* Anything that returns a literal token up the parse tree should be put here */
%type <token> unary_op

/* NOTE: if the data comes up in its proper type and doesn't need
   further transformation, it doesn't need to be necessarily assigned.
   Bison will call $$ = $1 if it's not assigned.
   */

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
/* RANGE_OP is ::  -> it's only for select cases.*/
%token SELECT CASE DEFAULT RANGE_OP
/* Interrupt Control */
%token ENABLE DISABLE
/* Inline assembly */
%token TWIT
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
-> (They will probably be changed when I'm too futzed to remember this)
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
  /* Everything else is left associative 
      ** TODO: check reference material to check whether statements have a precedence.
      I have trouble justifying to myself that a statement itself should have
      higher precedence than expressions.
  */

%precedence THEN
%right ELSE
%right ASSIGN PLUSEQ MINUSEQ TIMESEQ DIVEQ MODEQ LSHIFTEQ RSHIFTEQ ANDEQ XOREQ OREQ
%right QUERY COLON
%left LOR
%left LAND
%left EQ NEQ GT GTEQ LT LTEQ
%left PLUS MINUS
%left ASTR DIV MOD
%left LSHIFT RSHIFT AMP XOR BITOR
  /* -technically- INC/DEC have different associativity based on
      whether they're pre/post increment, but this is something that
      has to be done in the AST.*/
%right UNARY LLARRY RLARRY INC DEC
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

   NTS: remember %prec PRECSYM -after the production rule-
   and before the bison execution block. 

   * I'm -not- quite sure if bison can have mixed associativity
   equal precedence rules -> postfix is left-associative,
   but LMOE/RMOE LCURLY RCURLY are right-associative.
*/
%right POSTFIX LMOE RMOE LCURLY RCURLY

%start program

/* TODO: actual grammar productions (see grammar.txt) 
   The grammar in full uses nonterminals to describe pretty much everthing
   And the actual set members that make up regexpr are the "terminals" for the most part.

   For nonterminals that can be described using regular languages (i.e. regexpr)
   (e.g. string-constant, identifiers, numeric constants, "alpha-character", "printable-ascii", etc.)
   Handle in the lexer instead -- as they are effectively tokens.

   NOTE TO SELF: WHEN PARSING IDENTIFIERS AND STRING CONSTANTS IN THE STUB
   REMEMBER TO CALL DELETE ON THE BISON ARGUMENT.

   **AND DO NOT CALL DELETE ON IDENTIFIERS/STRING CONSTANTS IN HIGHER
   NONTERMINAL SYMBOLS**
*/

%%

  /* Top level eh-program */
program : module {std::cout << "Parsed a module!" << std::endl;}
        | program module {}
        ;

module : external {std::cout << "Parsed a global variable!" << std::endl;}
       | function {std::cout << "Parsed a function!" << std::endl;}

external : identifier initial_value SEMI 
         {
          std::cout << "Parsed an external word!" << std::endl;}
         | identifier LCURLY external_size RCURLY initial_string SEMI {
            std::cout << "Parsed an external string!" << std::endl;
         }
         | identifier LLARRY external_size RLARRY initial_list SEMI {
            std::cout << "Parsed an external word array!" << std::endl; 
         }
         ;

external_size : {/* Null */}
              | numeric { /* This resolves to ASTNumber */}
              ;

initial_value : { /* Null -> this resoves to ASTNumber with value 0 */ }
              | numeric { /* This resolves to ASTNumber*/}
              | identifier { /* This resolves to ASTVariableExpr */ }
              ;

initial_string : {/* NULL */}
               | string_constant { }
               ;

initial_list : { /* NULL */}
             | list { /* NULL */ }
             ;

 /* The original grammar is ambiguously both left and right
   recursive when it comes to list declarations with the production . */
list : list_element { }
     | list COMMA list_element { }
     ;

 /* Since the only real datatype in this language is a word, 
    lists can be heterogenously interleaved with string constants,
    and string pointers.
    Static string constants are going to lower down to pointers in
    the codegen.
    */
list_element : numeric {  }
             | identifier { }
             | string_constant {}
              /* [ list ] */
             | LLARRY list RLARRY { /* Matrices/nested lists */ }
             ;

function : identifier LMOE param_list RMOE statement {
         std::cout << "Parsed a function declaration!" << std::endl;
        }
        ;

param_list : { /* Null*/ }
        QUERY {

        /* I am not completely confident that this is the proper semantics
           of this operator, but it's my going hypothesis.

           */
        std::cout << 
        "Parsed a function stack-frame warning argument!" <<std::endl;
        }
        formal_param_list { /* A list of identifier parameters */ }
        ;

  /* The caller is not required to adhere to the formal parameter list,
     They may supply -fewer- OR -more- arguments than the parameter list.
     This is not abundantly clear within a modern computing context (see section 9),

     but I believe this is to be interpreted as though -all- functions are variadic.
     
     The query operator is more of a "warning" that the stack might grow very large,
     and shouldn't be called by a user on a machine with extremely limited stack
     space.

     In practice, per my limited knowledge of Thoth and Eh,
     the semantics and conventions are that functions can have an
     arbitrary stack of arguments, and that the parameter list
     is just to access variables by names instead of having
     to keep track of (and access) positional arguments by
     .Arg(n)/.Nargs()--for convenience;
     
     I bet that, in its day, this sort of thing felt like 
     --pure luxury--, and I think that's really cool.
      - 
     */
formal_param_list : identifier {}
               | formal_param_list identifier {}
               ;


statement : simple_statement SEMI { 
          std::cout << "Parsed simple statement" << std::endl;}
          | LCURLY statement_list RCURLY { 
                /* Statement block: 
                   NOTE: this language doesn't have the lexical
                   scoping semantics of a modern lexically scoped language.
                    
                   AutoVars -are- scoped to the function in which they are,
                   and they have to be declared top-level.
                   Externs should also either follow or precede AutoVars
                   (I'm unsure if extern has the same rules atm).

                   Anything visible to the function is visible to the block.
                   Any external declarations in the global scope can be
                   accessed with an Extern.
                   
                   Auto vars only live in the stack frame of a function call, 
                   and so they cannot be made visible to other functions.
                   */
                std::cout << "Parsed a statement block" << std::endl;
          }
          | alternative_statement { /* For control flow: if/select */ }
          | iterative_statement { /* For loops */ }
          | label COLON statement { 
              /* For GOTO.  
                 This has to return ASTLabel */
              std::cout << "Parsed a label declaration" <<std::endl;}
          | SEMI { /* The empty statement is a valid statement. */}
          ;

statement_list : statement {}
               | statement_list statement {}
               ;

simple_statement : decl_statement {}
                 | transfer_statement { /* Jumping/Goto */}
                 | interrupt_control_statement { 
                  /* Enable/disable interrupts:
                    
                     Since this language was designed for realtime processing,
                     this mechanism would have been one of the killer features.

                     These effectively allow the user to mask off
                     IRQ such that time-critical code can
                     (for the most part) run interrupted.

                     I don't quite know whether NMI was an additional problem
                     to have to reconcile with.

                     My guess is that NMI would've probably been handled by
                     the signal-response paradigm baked into Thoth's process model,
                     but I don't really know.
                  */
                 }
                 | twit_statement {
                    /* Used for inline assembly. */
                 }
                 ;

decl_statement: auto_statement {}
              | extern_statement {}
              ;

auto_statement: AUTO auto_defns_list {
              std::cout << "Parsed an autovar declaration!" << std::endl;
              };

auto_defns_list: auto_var { std::cout << "Parsed auto var!" << std::endl;}
               | auto_defns_list COMMA auto_var {}
               ;

auto_var: identifier { std::cout << "Word Autovar!" << std::endl; }
          /* a[size] -> a word array decl.*/
        | identifier LLARRY auto_size RLARRY  {
          std::cout << "Array Autovar!" << std::endl; 
        }
          /* str{size} -> a byte array decl.*/
        | identifier LCURLY auto_size RCURLY {
          std::cout << "String Autovar!" << std::endl;
        }
        ;

auto_size: numeric {
            /* NOTE: the semantics of this are different than modern
               language array definitions.

               Arrays allocate on the stack to auto_size + 1.
               Which means that auto_size is, in practice,
               declaring the -last valid index of the array-.
               */
         }
         ;

extern_statement : EXTRN extern_list {
                 std::cout << "Parsed an extrn var declaration!" << std::endl;
                 }
                 ;

extern_list : identifier {std::cout << "Parsed extern var!" << std::endl;}
            | extern_list COMMA identifier
            ;

transfer_statement : goto_statement {
                      /* This has to return ASTGoto 
                         It doesn't matter if the node is constructed
                         in goto_statement or here, but

                         transfer_statement should end up returning
                         a pointer to an ASTStatement.

                         Similarly for all of these transfer statements, 
                         it's likely easiest to just construct
                         in their respective statement parse blocks
                         and propagate up.
                         
                      */
                   }
                   | next_statement {}
                   | break_statement {}
                   | return_statement {
                     std::cout << "Parsed a return statement!" << std::endl;
                   }
                   ;

goto_statement: GOTO label { 
                std::cout << "Parsed a goto statement!" << std::endl;
              }
              ;

next_statement: NEXT {
                std::cout << "Parsed a next statement!" << std::endl; 
              }
              ;

break_statement: BREAK {
                 std::cout << "Parsed a break statement!" << std::endl;
               }
               ;

return_statement: RETURN {}
                /* return ( value )  */
                | RETURN LMOE value RMOE {}
                ;

label: identifier {
     /* This should only propagate the identifier string. */
        std::cout << "Parsed a label!" << std::endl;
     }
     ;

/* This has to return ASTInterruptControl */
interrupt_control_statement: ENABLE {
              std::cout << "Parsed enable statement!"  << std::endl;
                           }
                           | DISABLE {
                             std::cout << "Parsed disable statement!" << std::endl;
                           }
                           ;


twit_statement: TWIT LMOE twit_defn RMOE {
              /* twit_defn should be expected to return ASTTwit 
                 This should just propagate it up by assigning the right node.
              */
                std::cout << "Parsed a twit statement!" << std::endl;
              }
              ;

twit_defn : asm_template COLON output_operands COLON input_operands COLON clobbered_registers {
              /*  Each of these nonterminals are returning ASTExpr.
                  asm_template should be ASTStringConst
                  output_operands should be a vector of uniq_ptrs to ASTTwitOp(s)
                  input_operands should also be a vector of uniq_ptrs to ASTTwitOp(s)
                  clobbered_registers shold be a vector of uniq_ptrs to ASTStringConst

                  -- Return ASTTwit in this function.
                  
              */

              std::cout << "Parsed a twit definition!" << std::endl;
          }
          ;

  /* TODO: this might actually need to be a vector of asm template strings? 
      I have to double check how llvm/gcc do their inline assembly.
      -> Or join it when the recursion ends.
  */
asm_template: STRING_CONST { std::cout << "Parsed asm template!" << std::endl;}
            ;

output_operands: {}
               | twit_ops {std::cout << "Parsed output operands!" << std::endl;}
               ;

input_operands: {}
              | twit_ops{ std::cout << "Parsed input operands!" << std::endl;}
              ;

twit_ops : twit_op {}
       | twit_ops COMMA twit_op {
         /* This has to build the vector of ASTTwitOp */
       }
       ;


twit_op : STRING_CONST LMOE identifier RMOE {
          /* This has to build the ASTTwitOp: 
             m_constraint = STRING_CONST
             m_identifier = identifier
             return std::make_unique(ASTTwitOp)
          */
       }
       ;

clobbered_registers: {}
                   | clob_regs { std::cout << "Parsed clobbered registers!" << std::endl;}
                   ;


clob_regs: clob_reg {}
         | clob_regs COMMA clob_reg {
           /* This has to build the vector of clobbered registers */
         }
         ;

clob_reg: STRING_CONST {
            /* This has to return ASTStringConst*/
        }
        ;

alternative_statement: if_statement { 
                     /*Propagates ASTIf*/
                     std::cout << "Parsed an If statement!" << std::endl;
                     }
                     | select_statement {
                       /* Propagates ASTStatement -> could be Word or String select */
                     }
                     ;

if_statement : IF LMOE value RMOE statement %prec THEN {/* Returns ASTIf with a null else block*/}
             | IF LMOE value RMOE statement ELSE statement 
             { /* Returns ASTIf with a non-null else */}
             ;

select_statement: string_select_statement { /* propagates ASTStringSelect */}
                | word_select_statement { /* propagates ASTWordSelect */}
                ;

string_select_statement: SELECT LCURLY value RCURLY LCURLY string_case_list RCURLY { 
                        /* Returns unique_ptr to  ASTStringSelect*/ 
                        std::cout << "Parsed string select statement!" << std::endl;
                       }
                       ;

string_case_list: string_case {  }
                | string_case_list string_case { /* This has to build the vector of cases. */}
                ;

string_case: CASE STRING_CONST COLON statement { 
           /* This returns ASTStringCase with a single-element slabel vec.*/ 
           }
           | CASE STRING_CONST COLON string_case {

             /*  This has to decide based on whether string_case
                 is ASTStringCase or ASTDefault (and possibly needs some rethinking).

                 Interrogate the type by its type enum member.
                 If it's ASTStringCase, add STRING_CONST to its names.
                 .add_case(..).

                 If it's ASTDefault, propagate upward; anything that falls through
                 into its default case doesn't need to be evaluated.
             */
           }
           | DEFAULT COLON statement {
              /* Returns ASTDefault */ 
           }
           ;

word_select_statement: SELECT LMOE value RMOE LCURLY word_case_list RCURLY {
                        /* Returns unique ptr to ASTWordSelect */
                        std::cout << "Parsed word select statement!" << std::endl;
                        /* There is a semantic restriction such that the ranges
                           must never overlap. 

                           TODO: this can be checked here during parsing
                           -- perhaps best done in an additional helper utility
                              to avoid clouding the grammar here.
                           -- If this constraint gets violated 
                              (i.e. there is an overlap), emit an error
                              and terminate parsing the file.
                           */
                     }
                     ;

word_case_list : word_case { /* NOTE: if there's a single word case. */ }
               | word_case_list word_case { 
               /* This has to build the vector of cases (<- this way). 
               */
               }
               ;


word_case: word_comp COLON statement { 
            /* word_comp is expected to be std::unique_ptr to std::pair<ASTExpr, ASTExpr>
               Rip it out and shove it into an ASTWordCase.

               NOTE: see word_comp comments for invalid ranges.
               -- word_comp can return nullptr 
               (i.e. "remove this from the AST; it can never be true")
               (if word_comp is null, just propagate the unique nullptr).
            */
            }
         | word_comp COLON word_case { 
            /* Like with string case matching this needs to interrogate what's returned here.
               It's going to either be of ASTWordCase or ASTDefault.

               If it's ASTWordCase, add the std::unique_ptr<std::pair<ASTExpr, ASTExpr>>
               to the RHS' word-case vector with .add_case(...) and bubble it up.

               If it's ASTDefault, just propagate it upward -- anything falling through
               to the default case doesn't need evaluating.

               (And if someone -starts- with a default case in their switch case,
                they've violated an implied semantic rule of the language.)

            */ 
         }
         | DEFAULT COLON statement {
           /* This has to retur ASTDefault.  */
         };

  /* This is the w-label grammar piece in the specification, minus the default */
word_comp: CASE numeric { 
         /* This returns std::unique_ptr<std::pair<ASTExpr, ASTExpr>> 
            i.e. min = max = numeric.
            --> This has to create a copy (should be trivially copyable)
            --> then shove both into std::pair, and then into make_unique.

            --> branching at codegen for an equality comparison is sensible.
            --> llvm should optimize this to an AND, but it -could- be
                done beforehand (if this AST ends up in an interpreter)
         */
         }
         | CASE relational_op numeric {
           /* This has to switch on the relational op
              Semantics are on page 27.
              e.g. case > const :   -> true if select is between const + 1 to max_integer
              i.e. strictly greater, bounded by size_t max.
              e.g. case < const : -> strictly less -> min_integer <= select <= const - 1
              -> Do the offset arithmetic here and signed-inclusive.
              -> per the semantics in the specification, all comparisons are
                 treated like "select in the interval [min, max]"
           */
         }
         | CASE numeric RANGE_OP numeric {
           /* This is a simple construction of std::unique_ptr<std::pair<...>>

              However, this should also validate that the range is valid.
              Per the specification this case can only be true if:
              lhs <= select <= rhs
              -- This is not explicitly stated to forbid reversing the ranges:
              e.g. lhs >= rhs.
              --> In a modern context, this is legal, but resolve to empty ranges.
              --> Eh's arithmetic and comparison is all signed, so this would
                  end leading to a contradiction.

              --> So, in this case, I think most reasonably this should spit out a warning,
                  the location, a "did you mean...?".

              --> ***Still return the ASTNode***
                  --> either prune at codegen time, or compile it to llvm 
                      and let llvm's optimizer prune out the dead code.

           */
         }
         ;

relational_op: LT {}
             | LTEQ {}
             | GT {}
             | GTEQ {}
             ;

iterative_statement: repeat_statement {
                      /* Propagates ASTRepeat */
                      std::cout << "Parsed a repeat loop!" << std::endl;
                   }
                   | while_statement {

                      /* Propagates ASTWhile */
                     std::cout << "Parsed a while loop!" << std::endl;
                   }
                   | for_statement { 
                      /* Propagates ASTFor */
                      std::cout << "Parsed a for loop!" << std::endl;
                   }
                   ;

repeat_statement : REPEAT statement {
                    /* Return ASTRepeat */
                 }
                 ;

while_statement : WHILE LMOE value RMOE statement {
                    /* Return ASTWhile */
                }
                ;
      /* for ( <expr-init> ; <expr-test> ; <expr-incr> ) statement */
for_statement : FOR LMOE loop_ind SEMI value SEMI loop_ind RMOE statement {
                  /* Return ASTFor*/
              }
              ;
 /* Loop induction vars, both init and incr are just ASTExpr */
loop_ind: { /* Null */ } 
        | value { /* Propagate ASTExpr */}
        ;

  /*  <value> has rvalue semantics.
      NOTE: There are a lot of shift/reduce and reduce/reduce
      errors all around here.
      
      This requires closer attention--it's probably something silly
      ** value ** has been adapted from the spec using additional
      information from B
      (since it uses value for everything that's effectively rvalue)

      There is probably a very obvious error I'm just not yet noticing.
      Once the ambiguity is pinpointed, things should hopefully
      clean up.
  */

value : LMOE value RMOE {}
             /* ASTWordDeref, ASTStringDeref, IDENTIFIER are lvalues. */

      /* These next three rules are lvalues (in addition to byte_name) */
      | identifier {}

      | ASTR value %prec UNARY { 
      /* This -has- to be treated as an Array (word) dereference.
         Per the specification, an Eh pointer is either an Eh address
         (start of word list), or a relative offset to a word.

         The byte-name assignment is the only way to dereference a byte.
         Dereferencing a string pointer with * will result in UB.
         (if a string is longer than the word size, it'll work, but the value
          will be nonsense)
          
          *** This has to return ASTWordDeref()
              -> identifier is lhs, rhs is ASTNumber(0)
      */
        std::cout << "Parsed a dereference operation!" << std::endl; 
      }
      |  /* NOTE: THE PARSING ERROR MAY HAVE SOMETHING TO DO WITH THIS.
            - It may not though.
      */
      value LLARRY value RLARRY %prec POSTFIX {
        /* This is ASTWordDeref(valuelhs , valuerhs) */
        std::cout << "Parsed a word index operation!" << std::endl; 
      }
      ;

        /* byte_name: value { value } */
        /* Technically, byte_name itself could be an lvalue
            -> this -may- end up helping resolve the grammar ambiguity I cannot
               yet find. */
      | value LCURLY value RCURLY %prec POSTFIX {
        /* This is ASTStringDeref (byte indexing)
           Per above -> this is the only way to work with bytes from a pointer.

           Performing any sort of numeric computation on bytes isn't defined
            -> these should really only be char-literals and only assignment.
            -> that said, type-checking is not part of this language.
            -> For now, llvm will just crash when trying to compile that
               kind of operation.
            -> ALSO: the right hand side -has- to be a pointer.
            -> so it has to be an lvalue.
        */

        std::cout << "Parsed a string index operation!" << std::endl;
         }
        ;

      | value LMOE arg_list RMOE %prec POSTFIX{ 
        /* NOTE: this has to explicitly check and make sure
           that the first argument is an lvalue.
           ASTWordDeref, ASTStringDeref, IDENTIFIER are lvalues.
          
        */
        /* This has to return ASTFnCall 
           The constructor will check for name mangling for c_functions.
           The .Nargs/.Args() functions will get replaced before codegen.
           -- I don't believe this language ever had function pointers
           -- but if it did, this will need to have lvalue on lhs
              and some modifications to the AST.
        */
        std::cout << "Parsed a fncall!" << std::endl;
      }

      | value INC %prec POSTFIX { 
          /* This is postinc/dec -> return ASTPost...
             inc_dec should return the token, so that this code can branch.
          */
          std::cout << "Parsed a postinc!" << std::endl;
      }

      | value DEC %prec POSTFIX { 
          /* This is postinc/dec -> return ASTPost...
             inc_dec should return the token, so that this code can branch.
          */
          std::cout << "Parsed a postdec!" << std::endl;
      }

      | INC value %prec UNARY {

          /* Same idea as above, but preincrement.
          */
          std::cout << "Parsed a preinc!" << std::endl;
      }

      | DEC value %prec UNARY {

          /* Same idea as above, but preincrement.
          */
          std::cout << "Parsed a predec!" << std::endl;
      }
      | unary_op value %prec UNARY {
        /* Returns ASTUnary or AST-> unary_op should return the token.
            branch on unary_op
        */
        std::cout << "Parsed a unary expr " << $1 << " !" << std::endl;
      }
        /* BINOPS: These can't be factored into a nonterminal or precedence rules break.  */
      | value AMP value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop BITAND!" << std::endl;
      }
      | value BITOR value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop BITOR!" << std::endl;

      }
      | value XOR value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop XOR!" << std::endl;

      }
      | value LSHIFT value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LSHIFT!" << std::endl;

      }

      | value RSHIFT value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop RSHIFT!" << std::endl;

      }
      | value ASTR value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop MUL!" << std::endl;
      }
      | value DIV value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop DIV!" << std::endl;
      }

      | value MOD value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop MOD!" << std::endl;
      }

      | value PLUS value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop PLUS!" << std::endl;
      }

      | value MINUS value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop MINUS!" << std::endl;
      }

      | value EQ value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop EQ!" << std::endl;
      }

      | value NEQ value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop NEQ!" << std::endl;
      }
      | value LT value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LT!" << std::endl;
      }
      | value GT value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop GT!" << std::endl;
      }

      | value LTEQ value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LTEQ!" << std::endl;
      }

      | value GTEQ value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop GTEQ!" << std::endl;
      }

      | value LAND value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LAND!" << std::endl;
      }

      | value LOR value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LOR!" << std::endl;
      }

      | value QUERY value COLON value {
        /* Transforms into ASTIf*/
        std::cout << "Parsed a ternary!" << std::endl;
      }

      /* NOTE: this must explicitly check for valid lvalues
         on the LHS 
         FURTHERMORE:
          if value is lvalue and of type ASTStringDeref
          then assign -must- be ASSIGN.
          Otherwise it's a language violation.
         */
         
      | value ASSIGN value {
        /* ASTBinop */
        std::cout << "Parsed assignment!" << std::endl;
      }
        /* NOTE: all of these need to check for ASTStringDeref
            This isn't legal 
            -- Although, a modernizing of the language, when implemented,
               should probably expressedly allow byte manipulation.
            */ 
      | value PLUSEQ value {
        /* ASTBinop */
        std::cout << "Parsed pluseq!" << std::endl;
      }

      | value MINUSEQ value {
        /* ASTBinop */
        std::cout << "Parsed minuseq!" << std::endl;
      }

      | value TIMESEQ value {
        /* ASTBinop */
        std::cout << "Parsed timeseq!" << std::endl;
      }
      | value DIVEQ value {
        /* ASTBinop */
        std::cout << "Parsed diveq!" << std::endl;
      }
      | value MODEQ value {
        /* ASTBinop */
        std::cout << "Parsed modeq!" << std::endl;
      }
      | value LSHIFTEQ value {
        /* ASTBinop */
        std::cout << "Parsed lshifteq!" << std::endl;
      }

      | value RSHIFTEQ value {
        /* ASTBinop */
        std::cout << "Parsed rshifteq!" << std::endl;
      }
      | value ANDEQ value {
        /* ASTBinop */
        std::cout << "Parsed andeq!" << std::endl;
      }
      | value XOREQ value {
        /* ASTBinop */
        std::cout << "Parsed xoreq!" << std::endl;
      }
      | value OREQ value {
        /* ASTBinop */
        std::cout << "Parsed oreq!" << std::endl;
      }
      | constant { 
          /* constant-token in grammar.txt.
             The specification uses "constant" to mean multiple different
             things, so this is referring to one of:
             numeric or character (byte constant)
             -in memory- byte-constants decay to their ascii value.
             -- This can be String/Numeric/Byte
          */ 
          }
      ;

unary_op: AMP {}
        | MINUS {}
        | LNOT {}
        | BITNOT {}
        ;

arg_list: { /* Null */}
        | fn_args { /* 
            This has to return std::unique_ptr to std::vec of std::unique_ptr<ASTExpr>

            The pain.
        */
          std::cout << "Parsed function args!" << std::endl;
        }
        ;


fn_args: value { 
       /* Propagates up -> construct the std::vec here. */ }
       | fn_args COMMA value { 
       /* Add to std::vec here 
          $1 -> push_back($3), $$ = $1

          I -believe-. This might be wrong, but that's TODO.
          If it needs to be an AST node, make one.
       */ }
       ;



constant: string_constant { 
        }
        | numeric { 
          std::cout << "Parsed numeric constant!" << std::endl;
        }
        | CHARACTER {
          /* This is a "byte constant"
            This must return AST byte.
          */
          std::cout << "Parsed byte constant: " << $1 << "!" << std::endl;
        }
        ;

string_constant : STRING_CONST {

                  /* This returns ASTStringConst*/
                  std::cout << "Parsed a string constant: " << *$1 << " !" 
                  << std::endl; 
                  delete $1;
                }
                ;


numeric: NUMBER { 
       /* This returns ASTNumber */
       std::cout << "Parsed a number: " << $1 << "!" << std::endl;
       }
       ;

identifier : IDENTIFIER {
            /* There is no ASTIdent or similar, since it's not quite
               needed - instead this propagates the string up to
               the nearest higher nonterminal for its emplacement in the AST.
               */
            std::cout << "Parsed identifier: "  << *$1 << " !" << std::endl;
            delete $1;
           }
           ;
