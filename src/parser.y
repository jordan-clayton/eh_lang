  /* Minimum bison version -- need at least 3 for cpp*/
%require "3.8"
%language "c++"
%skeleton "lalr1.cc" /* This is the c++ skeleton file */
  /* Bison already has an output header directive in the makefile.
     No need for %header */

 /* This should generate the header for tokens.*/
%defines

 /* Parser goes in this namespace. */
%define api.prefix{yy}

 /* Parser class identifier, yy::Parser*/
%define api.parser.class {Parser}
 
 /* Generate location class that the lexer can use. */
%locations

  /* Generate construtors for each token. */
%define api.token.constructor
 /* Use variant type for $1..$n and $$ instead of the old union.*/
%define api.value.type variant

%define parse.trace
%define parse.error  verbose

%code requires {
  /* Add any includes, forward declarations here.*/
  #include<iostream>
  #include<sstream>
  #include<memory>
  #include<vector>
  #include<cassert>
  #include<algorithm>
  #include "ast.hpp"
   /* Holds binops/unary ops with their actual
      semantic meaning separated from token. */
  #include "ops.hpp"
   /* This contains ParserDriver class that will
      hold the final AST.

      It has an internal unique pointer to ASTStatement that 
      can be consumed via method call after parsing (if it went properly).
      */
  #include "driver.hpp"

}

%code 
{
  /* Define yylex: must have the same signature in lexer.l  */
  yy::Parser::symbol_type yylex(void *yyscanner, yy::location& loc, ParserDriver& driver);
  bool valid_word_case_list(const std::vector<std::unique_ptr<ASTStatement>>& cases);
  std::unique_ptr<ASTExpr> check_swap_args_nargs(std::unique_ptr<ASTExpr> id, std::vector<std::unique_ptr<ASTExpr>> params); 
}

 /* NOTE: I think it -should- be possible to handle the manifests (macros)
   as part of the grammar parsing--as far as I know, it's possible to
   use flex states and hijack the token stream during parsing.
   More on this in implementation_notes.txt
 */

 /* TODO: enforce lvalue assignment invariant during parsing.
    -> lhs has to be ASTVariableExpr or ASTWordDeref (or ASTStringDeref on =)
 */



  /* NONTERMINALS */

 /* NOTE: these -always- need to be explicitly moved with std::move
    when pulling out of bison variables. 
    -- I've most likely forgotten one or two nonterminals that are required
    -- Try to find these ASAP.
    -- Then format a little more nicely.
    -- Some of these might actually require a concrete node type (or dynamic cast).
    */

%nterm <std::unique_ptr<ASTStatementList>> program statement_list
%nterm <std::unique_ptr<ASTStatement>> module function external statement simple_statement auto_statement extern_statement if_statement select_statement alternative_statement iterative_statement goto_statement decl_statement transfer_statement interrupt_control_statement twit_statement twit_defn next_statement break_statement return_statement repeat_statement while_statement for_statement string_select_statement word_select_statement string_case word_case auto_var

 /* ALL nonterminals that inherit from ASTExpr should be placed here
   */
%nterm <std::unique_ptr<ASTExpr>> external_size value numeric string_constant initial_value initial_string list_element auto_size twit_op clob_reg asm_template  loop_ind constant named_case numeric_case signed_numeric 


/*All nonterminals that evaluate to a vector of ASTExprs should be placed here*/
%nterm <std::vector<std::unique_ptr<ASTExpr>>> fn_args initial_list list output_operands input_operands twit_ops clobbered_registers clob_regs arg_list 
/*All nonterminals that evaluate to a vector of ASTStatements should be placed here*/
%nterm <std::vector<std::unique_ptr<ASTStatement>>> auto_defns_list string_case_list word_case_list

%nterm <std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>> w_label word_comp non_relational


 /* Identifier propagates up the token string.
    Since identifier can appear in multiple different ways in the grammar
    (And an ASTIdentifier node is redundant), this
    lets the higher-order production dictate the semantics of the identifier.
    */
%nterm <std::string> identifier
%nterm <std::vector<std::string>> param_list formal_param_list extern_list

 /* TODO: Add additional data as required:
    - Use the ASTClass constructor signatures to guide what specific data should
      be propagated from nterms.
 */

  /* Anything that returns a literal token up the parse tree should be put here */
  /* (This is an alias). */
%nterm <Unop> unary_op

%nterm <Binop> relational_op

 /* I don't remember if void nonterminals need to be declared */
%nterm default

  /* NOTE: if the data comes up in its proper type and doesn't need
   further transformation, it doesn't need to be necessarily assigned.
   Bison will call $$ = $1 if it's not assigned.
   
    I -assume- this means nullptr/uninitialized data for the current implementation,
    so this might be able to run a pass over the example code again.

    Hooking into the AST will probably be more useful though.
   */

/* TERMINALS/TOKENS */
/* String tokens */
%token <std::string> IDENTIFIER STRING_CONST
/* Char literals */
%token <char> CHARACTER
/* Integral */
%token <size_t> NUMBER

  /* NOTE: I believe that bison does generate a separate token class.
     Use that to put the type information into AST.cpp */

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

%lex-param {void *lexer} {yy::location &loc} {ParserDriver& driver}
%parse-param {void *lexer} {yy::location &loc} {ParserDriver& driver}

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
%right UNARY INC DEC
%left POSTFIX LMOE RMOE LCURLY RCURLY LLARRY RLARRY

%start start 

/* NOTE: There are some cases I suspect may not be properly shift/reducing. 
   Word/String select may present some issues and may benefit from further left-factoring.
*/

%%

  /* Top level eh-program */

start: program {
       std::cout << "Parsed a program!" << std::endl;
       driver.accept_ast_root(std::move($1));
      }

program : module {

         /* TODO: figure out whether to make default constructors
            virtual or just send the empty vector here.
            ASTSTatementList is the only node known thus far to
            encounter this issue and is -incredibly annoying-.
         */
          std::cout << "Parsed a module!" << std::endl;
          auto mod = ASTStatementList();
          mod.add_statement(std::move($1));
          $$ = std::make_unique<ASTStatementList>(std::move(mod));
        }
        | program module {
          std::cout << "Parsed multiple modules!" << std::endl;
          $1 -> add_statement(std::move($2));
          $$ = std::move($1); 
        }
        ;

module : external {
         std::cout << "Parsed a global variable!" << std::endl;
         $$ = std::move($1);
       }
       | function {
         std::cout << "Parsed a function!" << std::endl;
         $$ = std::move($1);
       }
       ;

external : identifier initial_value SEMI {
           std::cout << "Parsed an external word!" << std::endl;
           auto node = ASTGlobalNumber(std::move($1), std::move($2));
           $$ = std::make_unique<ASTGlobalNumber>(std::move(node));
         }
         | identifier LCURLY external_size RCURLY initial_string SEMI {
           std::cout << "Parsed an external string!" << std::endl;
           /* This is a unique ptr to ASTNumber, which can be null.
           Per the specification, a null in this case is treated as 0*/ 
           std::unique_ptr<ASTExpr> size_node = std::move($3);
           size_t init_size;
           if (size_node) {
             assert(size_node -> type() == ASTType::ASTNumber && "initial_value not ASTNumber as expected.");
             ASTNumber& num = *static_cast<ASTNumber*>(size_node.get());
             init_size = num.value();
           } else {
             init_size = 0;
           }
           /* It doesn't matter whether the initial size is null or not,
              nor if the string is null.
              The maximum of the two is the size of the global string.
            */
           auto node = ASTGlobalString(std::move($1), init_size, std::move($5));
           $$ = std::make_unique<ASTGlobalString>(std::move(node));
         }
         | identifier LLARRY external_size RLARRY initial_list SEMI {
           std::cout << "Parsed an external word array!" << std::endl; 
            /* This is a unique ptr to ASTNumber, which can be null */ 
           std::unique_ptr<ASTExpr> size_node = std::move($3);
           size_t init_size;
           if (size_node) {
             assert(size_node -> type() == ASTType::ASTNumber && "initial_value not ASTNumber as expected.");
             ASTNumber& num = *static_cast<ASTNumber*>(size_node.get());
             init_size = num.value();
           } else {
             init_size = 0;
           }
           /* It doesn't matter whether the initial size is null or not,
              nor if the list is null.
            */
           auto node = ASTGlobalArray(std::move($1), init_size, std::move($5));
           $$ = std::make_unique<ASTGlobalArray>(std::move(node));
         }
         ;

external_size : {/* Null -> in global-scope, null is to be treated as 0.
                    A 0-size array/string will just take the maximum of either 1 or
                    vector size.
                 */
                  $$ = std::make_unique<ASTNumber>(ASTNumber(0));
              }
              | numeric { /* This resolves to ASTNumber */
                $$ = std::move($1);
              }
              ;

initial_value : { /* Null -> this resoves to ASTNumber with value 0 */
                  $$ = std::make_unique<ASTNumber>(ASTNumber(0));
              }
              | numeric { /* This resolves to ASTNumber, which has already parsed.*/
                $$ = std::move($1);
              }
              | identifier { 
                /* This -becomes- ASTVariableExpr */
                auto var = ASTVariableExpr(std::move($1));
                $$ = std::make_unique<ASTVariableExpr>(std::move(var));
              }
              ;

initial_string : {/* NULL -- equivalent to the empty string, both will be treated the same. */
                  $$ = nullptr;
               }
               | string_constant { $$ = std::move($1);}
               ;

initial_list : { /* NULL -> this will propagate the bison-constructed empty vector. */}
             | list { 
               /* This propagates the list up to the global array.
                  Since this language doesn't distinguish between types,
                  all multidimensional lists/heterogeneous links decay to pointers,
                  mixed with words (signed integers).
               */
               $$ = std::move($1);
             }
             ;

 /* The original grammar is ambiguously both left and right
   recursive when it comes to list declarations with the production.
   (This implementation is factored left-recursive) 
 */
list : list_element { 
       $$.push_back(std::move($1));
     }
     | list COMMA list_element {
        /* Move the list element into the growing list
           and -move- the vector over to $$.*/
       $1.push_back(std::move($3));
       $$ = std::move($1);
     }
     ;

 /* Since the only real datatype in this language is a word, 
    lists can be heterogenously interleaved with string constants,
    and string pointers.
    Static string constants are going to lower down to pointers in
    the codegen.
  */
list_element : numeric { $$ = std::move($1); }
             | identifier { 
               /* Any previously declared external module
                  (function/extern) is a valid identifier.
                  This then has to decay to the appropriate
                  pointer value.
                  
               */
                auto id = ASTGlobalIdentifier(std::move($1));
               $$ = std::make_unique<ASTGlobalIdentifier>(std::move(id)); 
               }
             | string_constant {
               $$ = std::move($1);
             }
              /* [ list ]  -> This probably needs to be an AST Node :( 
                 It -may- be able to be represented by something in the
                 current AST, but an explicit ASTExprList is probably better.

                 Or all list elements are vectors of ASTExpr...
                 But it's a lot easier to do multi-dimensional arrays
                 in this language using an ASTExprList or similar.
              */
             | LLARRY list RLARRY { 
               /* Matrices/nested lists */ 
               std::cout << "Parsed a nested list!" << std::endl;
               auto exp_list = ASTExprList(std::move($2));
               $$ = std::make_unique<ASTExprList>(std::move(exp_list));
             }
             ;

function : identifier LMOE param_list RMOE statement {
           std::cout << "Parsed a function declaration!" << std::endl;
           /* If the param_list is a single vector with "?",
              just ignore it.
           */
           std::vector<std::string> args{};
           if ($3.empty() || ($3.size() == 1 && $3[0] == "?")) args = std::move($3);
           auto fn_def = ASTFnDefn(std::move($1), args, std::move($5));
           $$ = std::make_unique<ASTFnDefn>(std::move(fn_def));
        }
        ;

param_list : {  /* Null -> this returns an empty vector (bison constructed). */
              std::cout << "This function has no arguments" << std::endl;
           }
           | QUERY {
             /* I am not completely confident that this is the proper semantics
                of this operator, but it's my going hypothesis that this is
                more of a "warn the user that the stack frame can be massive"
                sort of deal.
              */
             std::cout << "Parsed a function stack-frame warning argument!" <<std::endl;
             std::vector<std::string> qv{"?"};
             $$ = std::move(qv);
           }
           | formal_param_list { /* A list of identifier parameters */ 
             std::cout << "Parsed a paramater list!" << std::endl;
             $$ = std::move($1);
           }
           ;
formal_param_list : identifier {
                    $$.push_back(std::move($1));
                  }
                  | formal_param_list identifier {
                    $1.push_back(std::move($2));
                    $$ = std::move($1);
                  }
                  ;


statement : simple_statement SEMI { 
            std::cout << "Parsed simple statement" << std::endl;
            $$ = std::move($1); 
          }
            /* NOTE: statement_list -is- ASTStatementList and not a vector of
               statements. It's easiest to just construct closer to the
               actual parsing rule. 
            */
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
            $$ = std::move($2);
          }
          | alternative_statement { /* For control flow: if/select */ 
            $$ = std::move($1);
          }
          | iterative_statement { /* For loops */ 
            $$ = std::move($1);
          }
          | identifier COLON statement { 
            /* For GOTO.  
               This has to return ASTLabel */
            std::cout << "Parsed a label declaration" <<std::endl;
            auto label = ASTLabel(std::move($1), std::move($3));
          }
          | SEMI { 
            /* The empty statement is a valid statement. */
            /* Since this can end up propagating a nullptr up
               treat the empty statement as a "nop" 
               In codegen, this is going to show up as an
               idempotent operation--eg. 0 xor 0
            */
            auto nop = ASTNop{}; 
            $$ = std::make_unique<ASTNop>(std::move(nop));
          }
          ;
statement_list : statement {
                 std::vector<std::unique_ptr<ASTStatement>> stmts{};
                 stmts.push_back(std::move($1));
                 auto list = ASTStatementList(std::move(stmts));
                 $$ = std::make_unique<ASTStatementList>(std::move(list));
               }
               | statement_list statement { 
                 /* Statements at this level can't be null. */ 
                 assert($2 && "A null statement shouldn't be added to statement_list.");
                 $1 -> add_statement(std::move($2));
                 $$ = std::move($1);
               }
               ;
  /* Most of these terminate lower down.
     So they just pass the node up the tree.
  */
simple_statement : decl_statement {
                   $$ = std::move($1);
                 }
                 | transfer_statement { 
                   /* Jumping/Goto */
                   $$ = std::move($1);
                 }
                 | interrupt_control_statement { 
                   /* Enable/disable interrupts */
                   $$ = std::move($1);
                 }
                 | twit_statement {
                   /* Used for inline assembly. */
                   $$ = std::move($1);
                 }
                
                 | value { 
                   /* An "rvalue;" is an expression-statement. 
                      Anything side-effect related (e.g. Assignment)
                      that involves an evaluation of <value>,
                      terminated by a semicolon,
                      is an expression-statement.
                   */
                   auto expr_stat = ASTExpressionStatement(std::move($1));
                   $$ = std::make_unique<ASTExpressionStatement>(std::move(expr_stat));
                 } 
                 ;

decl_statement: auto_statement {
                $$ = std::move($1);
              }
              | extern_statement {
                $$ = std::move($1);
              }
              ;

auto_statement : AUTO auto_defns_list {
                 std::cout << "Parsed an autovar declaration!" << std::endl;
                 auto autodecl = ASTAuto(std::move($2));
                 $$ = std::make_unique<ASTAuto>(std::move(autodecl));
              }
              ;

auto_defns_list : auto_var { std::cout << "Parsed auto var!" << std::endl;
                  $$.push_back(std::move($1));
                }
                | auto_defns_list COMMA auto_var {
                  assert($3 && "A null autovar shouldn't be added to auto_defns list");
                  $1.push_back(std::move($3));
                  $$ = std::move($1);
                }
                ;

auto_var: identifier { std::cout << "Word Autovar!" << std::endl; 
          auto var = ASTScalarVariable(std::move($1));
          $$= std::make_unique<ASTScalarVariable>(std::move(var));
        }
          /* a[size] -> a word array decl.*/
        | identifier LLARRY auto_size RLARRY  {
          std::cout << "Array Autovar!" << std::endl;
          std::unique_ptr<ASTExpr> num = std::move($3);
          assert(num -> type() == ASTType::ASTNumber && "Type Invariant violated in auto_size production.");
          ASTNumber a_size = *static_cast<ASTNumber*>(num.release());
          size_t arr_size = a_size.value();
          auto var = ASTArrayVariable(std::move($1), arr_size);
          $$ = std::make_unique<ASTArrayVariable>(std::move(var));
        
        }
          /* str{size} -> a byte array decl.*/
        | identifier LCURLY auto_size RCURLY {
          std::cout << "String Autovar!" << std::endl;
          std::unique_ptr<ASTExpr> num = std::move($3);
          assert(num -> type() == ASTType::ASTNumber && "Type Invariant violated in auto_size production.");
          ASTNumber a_size = *static_cast<ASTNumber*>(num.release());
          size_t arr_size = a_size.value();
          auto var = ASTStringVariable(std::move($1), arr_size);
          $$ = std::make_unique<ASTStringVariable>(std::move(var));
        }
        ;

auto_size: numeric {
           /* NOTE: the semantics of this are different than modern
              language array definitions.

              Arrays allocate on the stack to auto_size + 1.
              Which means that auto_size is, in practice,
              declaring the -last valid index of the array-.
           */
           $$ = std::move($1);
         }
         ;

extern_statement : EXTRN extern_list {
                   std::cout << "Parsed an extrn var declaration!" << std::endl;
                   auto externdecl = ASTExtern(std::move($2));
                   $$ = std::make_unique<ASTExtern>(std::move(externdecl));
                 }
                 ;

extern_list : identifier {
              std::cout << "Parsed extern var!" << std::endl;
              $$.push_back(std::move($1)); 
            }
            | extern_list COMMA identifier {
              $1.push_back(std::move($3));
              $$ = std::move($1);
            }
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

                     $$ = std::move($1);
                   }
                   | next_statement {
                     std::cout << "Parsed a next statement!" << std::endl;
                     $$ = std::move($1);
                   }
                   | break_statement {
                     std::cout << "Parsed a break statement!" << std::endl;
                   }
                   | return_statement {
                     std::cout << "Parsed a return statement!" << std::endl;
                     $$ = std::move($1);
                   }
                   ;

goto_statement : GOTO identifier { 
                 std::cout << "Parsed a goto statement!" << std::endl;
                 auto go = ASTGoto(std::move($2));
                 $$ = std::make_unique<ASTGoto>(std::move(go));
               }
               ;

next_statement : NEXT {
                 std::cout << "Parsed a next statement!" << std::endl; 
                 auto next = ASTLoopControl(LoopControl::Continue);
                 $$ = std::make_unique<ASTLoopControl>(std::move(next));
               }
               ;

break_statement : BREAK {
                  std::cout << "Parsed a break statement!" << std::endl;
                  auto brk = ASTLoopControl(LoopControl::Break);
                  $$ = std::make_unique<ASTLoopControl>(std::move(brk));
                }
                ;

    /* Per the grammar specification, assigning the result of a void function
       is undefined behavior.
       
       All functions can technically return a value--and that value is always
       a word, so in the case of an empty return it's easiest to just return 0.
    */
return_statement : RETURN {
                   /* THIS should probably return explicit null. */
                   auto ret = ASTReturn(nullptr);
                   $$ = std::make_unique<ASTReturn>(std::move(ret));
                 }
                   /* return ( value )  */
                 | RETURN LMOE value RMOE {
                   auto ret = ASTReturn(std::move($3));
                   $$ = std::make_unique<ASTReturn>(std::move(ret));
                 }
                 ;

  /* This has to return ASTInterruptControl */
interrupt_control_statement : ENABLE {
                              std::cout << "Parsed enable statement!"  << std::endl;
                              auto en = ASTInterruptControl(InterruptDelta::Enable);
                              $$ = std::make_unique<ASTInterruptControl>(std::move(en));
                            }
                            | DISABLE {
                               std::cout << "Parsed disable statement!" << std::endl;
                               auto en = ASTInterruptControl(InterruptDelta::Disable);
                               $$ = std::make_unique<ASTInterruptControl>(std::move(en));
                            }
                            ;


twit_statement : TWIT LMOE twit_defn RMOE {
                 /* twit_defn should be expected to return ASTTwit 
                    This should just propagate it up by assigning the right node.
                 */
                 std::cout << "Parsed a twit statement!" << std::endl;
                 $$ = std::move($3);
               }
               ;

twit_defn : asm_template COLON output_operands COLON input_operands COLON clobbered_registers {
            /*  Each of these nonterminals are returning ASTExpr.
                asm_template should be ASTStringConst
                output_operands should be a vector of uniq_ptrs to ASTTwitOp(s)
                input_operands should also be a vector of uniq_ptrs to ASTTwitOp(s)
                clobbered_registers shold be a vector of uniq_ptrs to ASTStringConst

                -- Return ASTTwit in this function.

                -- Likely good to do -some- sort of typechecking
                   but this can happen once this is parsing the example file again.
                
            */
            std::cout << "Parsed a twit definition!" << std::endl;
            auto twit = ASTTwit(std::move($1), std::move($3), std::move($5), std::move($7));

            $$ = std::make_unique<ASTTwit>(std::move(twit));
          }
          ;

  /* TODO: this might actually need to be a vector of asm template strings? 
      I have to double check how llvm/gcc do their inline assembly.
      -> Or join it when the recursion ends.
  */
asm_template : string_constant{ 
               std::cout << "Parsed asm template!" << std::endl;
               $$ = std::move($1);
             }
             ;

output_operands : { /* Null -> empty vector gets returned. */}
                | twit_ops {
                  std::cout << "Parsed output operands!" << std::endl;
                  $$ = std::move($1);
                }
                ;

input_operands : { /* Null -> empty vector gets returned. */}
               | twit_ops{ 
                 std::cout << "Parsed input operands!" << std::endl;
                 $$ = std::move($1);
               }
               ;

twit_ops : twit_op {
           $$.push_back(std::move($1));
         }
         | twit_ops COMMA twit_op {
           $1.push_back(std::move($3));
           $$ = std::move($1);
         }
         ;


twit_op : string_constant LMOE identifier RMOE {
          /* This has to build the ASTTwitOp: 
             m_constraint = STRING_CONST
             m_identifier = ASTExpr (ASTVariableExpr).
             return std::make_unique(ASTTwitOp)
          */

          auto id = std::make_unique<ASTVariableExpr>(ASTVariableExpr(std::move($3)));
          auto op = ASTTwitOp(std::move($1), std::move(id));
          $$ = std::make_unique<ASTTwitOp>(std::move(op));
       }
       ;

clobbered_registers : {/* Null -> bison returns empty vector. */}
                    | clob_regs { 
                      std::cout << "Parsed clobbered registers!" << std::endl;
                      $$ = std::move($1);
                    }
                    ;


clob_regs : clob_reg {
            $$.push_back(std::move($1));
          }
          | clob_regs COMMA clob_reg {
            $1.push_back(std::move($3));
            $$ = std::move($1);
          }
          ;

clob_reg : string_constant {
           /* This has to return ASTStringConst*/
           $$ = std::move($1);
         }
         ;

alternative_statement : if_statement { 
                        /*Propagates ASTIf*/
                        std::cout << "Parsed an If statement!" << std::endl;
                        $$ = std::move($1);
                      }
                      | select_statement {
                        /* Propagates ASTStatement -> could be Word or String select */
                        $$ = std::move($1);
                      }
                      ;

if_statement : IF LMOE value RMOE statement %prec THEN {
               /* Returns ASTIf with a null else block*/
               auto ifstat = ASTIf(std::move($3), std::move($5), nullptr);
               $$ = std::make_unique<ASTIf>(std::move(ifstat));
             }
             | IF LMOE value RMOE statement ELSE statement { 
               /* Returns ASTIf with a non-null else */
               auto ifstat = ASTIf(std::move($3), std::move($5), std::move($7));
               $$ = std::make_unique<ASTIf>(std::move(ifstat));
             }
             ;

select_statement : string_select_statement { 
                   /* propagates ASTStringSelect */
                   $$ = std::move($1);}
                 | word_select_statement { /* propagates ASTWordSelect */
                   $$ = std::move($1);
                 }
                 ;

string_select_statement : SELECT LCURLY value RCURLY LCURLY string_case_list RCURLY { 
                          /* Returns unique_ptr to  ASTStringSelect*/ 
                          std::cout << "Parsed string select statement!" << std::endl;
                          auto sel = ASTStringSelect(std::move($3), std::move($6));
                          $$ = std::make_unique<ASTStringSelect>(std::move(sel));
                        }
                        ;

string_case_list : string_case { 
                   $$.push_back(std::move($1));
                 }
                 | string_case_list string_case { 
                   /* This has to build the vector of cases. */
                   $1.push_back(std::move($2));
                   $$ = std::move($1);
                 }
                 ;

string_case : named_case statement { 
              /* This returns ASTStringCase with a single-element slabel vec.*/ 
              auto s_case = ASTStringCase(std::move($1), std::move($2));
              $$ = std::make_unique<ASTStringCase>(std::move(s_case));
            }
            | named_case string_case {
              /* This has to decide based on whether string_case
                 is ASTStringCase or ASTDefault (and possibly needs some rethinking).

                 Interrogate the type by its type enum member.
                 If it's ASTStringCase, add STRING_CONST to its names.
                 .add_case(..).

                 If it's ASTDefault, the final string_case
                 is the default case and must therefore have the
                 statement.
                 
                 Construct a new ASTStringCase from the default one.
              */
              /* Take ownership of the last string_case */
              std::unique_ptr<ASTStatement> s_case = std::move($2);
              auto a_type = s_case -> type();
              assert((a_type == ASTType::ASTStringCase || a_type == ASTType::ASTDefaultCase) && "Type mismatch in String-Case parsing.");

              if (a_type == ASTType::ASTStringCase) {
                auto sc = std::unique_ptr<ASTStringCase>(static_cast<ASTStringCase*>(s_case.release()));
                sc -> add_case(std::move($1));
                $$ = std::move(sc); 
              } else {
                /* Consume the innards of the default case (i.e. rip out the statement) 
                   and construct a string-case with holds_default set to true.
                   s_case (old) will die at the end of this scope. */
                ASTDefaultCase dc = std::move(*static_cast<ASTDefaultCase*>(s_case.release()));
                auto new_s_case = ASTStringCase(std::move(dc));
                new_s_case.add_case(std::move($1));
                $$ = std::make_unique<ASTStringCase>(std::move(new_s_case));
              }
            }
            | default statement {
              std::cout << "Parsed a Default case!" << std::endl;
              /* Returns ASTDefault */ 
              auto def = ASTDefaultCase(std::move($2));
              $$ = std::make_unique<ASTDefaultCase>(std::move(def));
            }
            /* Apparently this is permissible by the grammar. 
               NOTE: this may cause some shift-reduce problems;
               return to this if necessary to clean up. */
            | default string_case {
              /* I think if there's more than one default, just produce an error.
                 at least for now.*/
              std::unique_ptr<ASTStatement> s_case = std::move($2);
              auto a_type = s_case -> type();
              assert((a_type == ASTType::ASTStringCase || a_type == ASTType::ASTDefaultCase) && "Type mismatch in String-Case parsing.");
              if (a_type == ASTType::ASTDefaultCase) {
                assert(false && "TODO: warning for multiple default cases in a row.");
                /* I think instead this should just ignore the second one,
                   but a warning should be emitted.
                */
              }
              
              /* Otherwise, we set holds_default. */
              auto sc = std::unique_ptr<ASTStringCase>(static_cast<ASTStringCase*>(s_case.release()));
              sc -> holds_default() = true;
              $$ = std::move(sc);
              
            }
            ;

default : DEFAULT COLON {/* Null */};

named_case : CASE string_constant COLON { $$ = std::move($2);}            

word_select_statement : SELECT LMOE value RMOE LCURLY word_case_list RCURLY {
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
                          -- NOTE: this may also trigger if there's a bug in parsing

                           */
                        auto w_cases = std::move($6);
                        if (!valid_word_case_list(w_cases)) {
                           yy::Parser::error(loc, "Overlapping word-select ranges."); 
                           YYABORT;
                        }
                        auto w_select = ASTWordSelect(std::move($3), std::move(w_cases));
                        $$ = std::make_unique<ASTWordSelect>(std::move(w_select));
                      }
                      ;

word_case_list : word_case { 
                   $$.push_back(std::move($1));
               }
               | word_case_list word_case { 
                 $1.push_back(std::move($2));
                 $$ = std::move($1);
               }
               ;

      /* NOTE: this may still have shift/reduce problems
         word_comp COLON is shared.
      */
word_case : w_label statement { 
            auto cmp = std::vector<std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>>{};
            cmp.push_back(std::move($1));
            auto w_case = ASTWordCase(std::move(cmp), std::move($2));
            $$ = std::make_unique<ASTWordCase>(std::move(w_case));
          }
          | w_label word_case { 
            /* Like with string case matching this needs to interrogate what's returned here.
               It's going to either be of ASTWordCase or ASTDefault.

               If it's ASTWordCase, add the std::unique_ptr<std::pair<ASTExpr, ASTExpr>>
               to the RHS' word-case vector with .add_case(...) and bubble it up.
              
               If it's ASTDefault, then it's known to be at the very end of
               the word_case list -> consume the ASTDefault node and pass it in
               to the ASTWordCase constructor.

            */ 
            auto w_case = std::move($2);
            auto a_type = w_case -> type();
            assert((a_type == ASTType::ASTWordCase || a_type == ASTType::ASTDefaultCase) && "Type mismatch in Word-Case parsing.");

            if (a_type == ASTType::ASTWordCase) {
              auto wc = std::unique_ptr<ASTWordCase>(static_cast<ASTWordCase*>(w_case.release()));
              wc -> add_case(std::move($1));
              $$ = std::move(wc);
            } else {
              ASTDefaultCase dc = std::move(*static_cast<ASTDefaultCase*>(w_case.release()));
              auto new_w_case = ASTWordCase(std::move(dc));
              new_w_case.add_case(std::move($1));
              $$ = std::make_unique<ASTWordCase>(std::move(new_w_case));
            }
          }
          | default statement {
            std::cout << "Parsed a Default case!" << std::endl;
            /* This has to return ASTDefault.  */
            auto def = ASTDefaultCase(std::move($2));
            $$ = std::make_unique<ASTDefaultCase>(std::move(def));
          }
          | default word_case {
            auto w_case = std::move($2);
            auto a_type = w_case -> type();
            assert((a_type == ASTType::ASTWordCase || a_type == ASTType::ASTDefaultCase) && "Type mismatch in Word-Case parsing.");
            if (a_type == ASTType::ASTDefaultCase) {
              assert(false && "TODO: error message for multiple default word cases.");
            }
            auto wc = std::unique_ptr<ASTWordCase>(static_cast<ASTWordCase*>(w_case.release()));
            wc -> holds_default() = true;
            $$ = std::move(wc);
          }
          ;

 /* This should alleviate ambiguity with word-case.*/
w_label: word_comp COLON {$$ = std::move($1);};

  /* This is the w-label grammar piece in the specification, minus the default 
  */
word_comp : non_relational {
            $$ = std::move($1);
          } 
          | CASE relational_op signed_numeric {
            /* This has to switch on the relational op
               Semantics are on page 27.
               e.g. case > const :   -> true if select is between const + 1 to max_integer
               i.e. strictly greater, bounded by size_t max.
               e.g. case < const : -> strictly less -> min_integer <= select <= const - 1
               -> Do the offset arithmetic here and signed-inclusive.
               -> per the semantics in the specification, all comparisons are
                  treated like "select in the interval [min, max]"
            */
            std::unique_ptr<ASTExpr> np = std::move($3);
            assert((np -> type() == ASTType::ASTNumber) && "Type invariant violated in word_comp." );
            auto side = std::unique_ptr<ASTNumber>(static_cast<ASTNumber*>(np.release()));
            switch ($2) {
              case Binop::Lt: {
                /* Side is RHS -noninclusive: select has to be strictly-less than side */
                /* Codegen is all inclusive for simplicity, so the offset is done here.

                   NOTE: this is not the most ideal way of accomplishing the numerical adjustment,
                   value() shouldn't really be mutable, but I'd rather lick sandpaper than try
                   and make builders happen with unique_ptr everywhere.
                */
                (side -> value()) = (side -> value()) - 1;

                /* LHS is min_int (as usize)*/
                auto lhs_val = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::min());
                auto lhs = std::make_unique<ASTNumber>(ASTNumber(lhs_val));
                $$ = std::make_pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>(
                  std::move(lhs),
                  std::move(side)
                );
                break;
              }
              case Binop::LtEq: {
                /* Side is RHS -inclusive */
                /* LHS is min_int (as usize)*/
                auto lhs_val = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::min());
                auto lhs = std::make_unique<ASTNumber>(ASTNumber(lhs_val));
                $$ = std::make_pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>(
                  std::move(lhs),
                  std::move(side)
                );

                break;
              }
              case Binop::Gt: {
                /* Side is LHS -noninclusive: select has to be strictly-greater than side. */
                /* Codegen is all inclusive for simplicity, so the offset is done here.*/
                (side -> value()) = (side -> value()) + 1;

                auto rhs_val = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max());
                auto rhs = std::make_unique<ASTNumber>(ASTNumber(rhs_val));
                $$ = std::make_pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>(
                  std::move(side),
                  std::move(rhs)
                );
                break;
              }
              case Binop::GtEq: {
                /* Side is LHS. */
                auto rhs_val = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max());
                auto rhs = std::make_unique<ASTNumber>(ASTNumber(rhs_val));
                $$ = std::make_pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>(
                  std::move(side),
                  std::move(rhs)
                );
                break;
              }
               /* This is technically unreachable by the grammar. */
              default:
               yy::Parser::error(loc, "Invalid operator used in word select");
               YYABORT;
            }
          }
          ;

non_relational : numeric_case { 
                 auto np = std::move($1);
                 assert((np -> type() == ASTType::ASTNumber) && "Type invariant violated in word_comp." );
                 auto lhs = std::unique_ptr<ASTNumber>(static_cast<ASTNumber*>(np.release()));
                 // Copy to the rhs.
                 size_t num = lhs -> value();
                 auto rhs = std::make_unique<ASTNumber>(ASTNumber(num));
                 $$ = std::make_pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>(std::move(lhs), std::move(rhs));
               }
               | numeric_case RANGE_OP signed_numeric {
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

                 std::unique_ptr<ASTExpr> p_lhs = std::move($1);
                 std::unique_ptr<ASTExpr> p_rhs = std::move($3);
                 assert(p_lhs -> type() == ASTType::ASTNumber && "word case range up type invariant violation lhs."); 
                 assert(p_rhs -> type() == ASTType::ASTNumber && "word case range up type invariant vioration rhs."); 

                 auto lhs = std::unique_ptr<ASTNumber>(static_cast<ASTNumber*>(p_lhs.release()));
                 auto rhs = std::unique_ptr<ASTNumber>(static_cast<ASTNumber*>(p_rhs.release()));
                 
                 if (lhs -> value() > rhs -> value ()) {
                   std::stringstream err_msg;
                   err_msg << "Warning: Empty range! min:" << lhs -> value() << "max: " << rhs -> value();
                   yy::Parser::error(loc, err_msg.str());
                 }

                 $$ = std::make_pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>(
                   std::move(lhs),
                   std::move(rhs)
                 );
               }
               ;
numeric_case : CASE signed_numeric {
               $$ = std::move($2);
             }
             ;

signed_numeric : numeric {
                      $$ = std::move($1);
                    }
                    | MINUS numeric {
                              
                      /* Rather than introducing ambiguity and annoying things
                         with codegen, just process the value here and store it in the word.
                      */
                      std::unique_ptr<ASTExpr> val = std::move($2);
                      assert(val -> type() == ASTType::ASTNumber && "Type invariant violated in numeric case production.");

                      /* Mutate the value accordingly */
                      std::unique_ptr<ASTNumber> num = std::unique_ptr<ASTNumber>(static_cast<ASTNumber*>(val.release()));
                      num -> value() = static_cast<size_t>(static_cast<ptrdiff_t>(num -> value()) * -1);
                      $$ = std::move(num);
                    }
                    ;

relational_op : LT {$$ = Binop::Lt;}
              | LTEQ {$$ = Binop::LtEq;}
              | GT {$$ = Binop::Gt;}
              | GTEQ {$$ = Binop::GtEq;}
              ;

iterative_statement : repeat_statement {
                      /* Propagates ASTRepeat */
                      std::cout << "Parsed a repeat loop!" << std::endl;
                      $$ = std::move($1);
                    }
                    | while_statement {
                       /* Propagates ASTWhile */
                      std::cout << "Parsed a while loop!" << std::endl;
                      $$ = std::move($1);
                    }
                    | for_statement { 
                       /* Propagates ASTFor */
                       std::cout << "Parsed a for loop!" << std::endl;
                      $$ = std::move($1);
                    }
                    ;

repeat_statement : REPEAT statement {
                   /* Return ASTRepeat */
                   auto repeat = ASTRepeat(std::move($2));
                   $$ = std::make_unique<ASTRepeat>(std::move(repeat));
                 }
                 ;

while_statement : WHILE LMOE value RMOE statement {
                  /* Return ASTWhile */
                  auto wh_stat = ASTWhile(std::move($3), std::move($5));
                  $$ = std::make_unique<ASTWhile>(std::move(wh_stat));
                }
                ;
      /* for ( <expr-init> ; <expr-test> ; <expr-incr> ) statement */
for_statement : FOR LMOE loop_ind SEMI value SEMI loop_ind RMOE statement {
                /* Return ASTFor*/
                auto for_stat = ASTFor(std::move($3), std::move($5), std::move($7), std::move($9));
                $$ = std::make_unique<ASTFor>(std::move(for_stat));
              }
              ;
 /* Loop induction vars, both init and incr are just ASTExpr */
loop_ind : { /* Null */
             $$ = nullptr;
         } 
         | value { 
           /* Propagate ASTExpr */
           $$ = std::move($1);
         }
         ;

    /* <value> is essentially equivalent to B's rvalue semantics. */
value : LMOE value RMOE {
        $$ = std::move($2);
      }
        /* ASTWordDeref, ASTStringDeref, IDENTIFIER are lvalues. */
        /* These next three rules are lvalues (in addition to byte_name) */
      | identifier {
        /* ASTVariableExpr */
        auto expr = ASTVariableExpr(std::move($1));
        $$ = std::make_unique<ASTVariableExpr>(std::move(expr));
      }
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
        std::unique_ptr<ASTExpr> lhs = std::move($2);
        /* Rhs is just 0*/
        auto rhs = std::make_unique<ASTNumber>(ASTNumber(0));
        auto deref = ASTWordDeref(std::move(lhs), std::move(rhs));
        $$ = std::make_unique<ASTWordDeref>(std::move(deref));
        
      }
      | value LLARRY value RLARRY %prec POSTFIX {
        /* This is ASTWordDeref(valuelhs , valuerhs) */
        std::cout << "Parsed a word index operation!" << std::endl; 
        auto deref = ASTWordDeref(std::move($1), std::move($3));
        $$ = std::make_unique<ASTWordDeref>(std::move(deref));
      }
        /* byte_name: value { value } 
           Per the semantics of the language, this isn't commutative.
           The lhs must be a string pointer.
           --In keeping with the spirit of the language,
             this will not be enforced.

           --Simple cases like 1{str} is still UB, but
             will result in correct code.
        */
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
        auto deref = ASTStringDeref(std::move($1), std::move($3));
        $$ = std::make_unique<ASTStringDeref>(std::move(deref));
      }
      | value LMOE arg_list RMOE %prec POSTFIX{ 
        /* NOTE: this has to explicitly check and make sure
           that the first argument is an lvalue.
           ASTWordDeref, ASTStringDeref, IDENTIFIER are lvalues.
        */
        /* This has to return ASTFnCall 
           --> name-mangling/demangling should be handled in lexing.
           --> This -does- need to capture .Nargs -> __EhNargs
               and .Arg(n) -> __EhArg(n);

           --> These get switched to ASTVariableExpr and ASTWordDeref respectively.

           TODO: handle the __EhNargs and __EhArg(n) swap.
        */
        std::cout << "Parsed a fncall!" << std::endl;
        std::unique_ptr<ASTExpr> id = std::move($1);
        switch (id -> type()) {
          /* Word derference via indexing/explicit unary dereference decay to
             the same operations and are both valid callable lvalues.*/
          case ASTType::ASTWordDeref:
          case ASTType::ASTVariableExpr:
            break;
          default:
            { yy::Parser::error(loc, "Invalid lvalue reference: Lhs is not a callable.");
              YYABORT;
             }
        } 
        
         /* Handle the stdllib Nargs and Arg here after validating lvalues. */
         /* Name mangling isn't done yet--change this code--and bury it once
            things become a bit more concrete.
            -- For now this is just a bandaid to get the 
               codegen going for example programs.
         */
        $$ = check_swap_args_nargs(std::move(id), std::move($3));
      }
      | value INC %prec POSTFIX { 
        /* This is postinc/dec -> return ASTPost...
           inc_dec should return the token, so that this code can branch.
        */
        std::cout << "Parsed a postinc!" << std::endl;
        auto post_inc = ASTPostIncDec(IncrementType::Increment, std::move($1));
        $$ = std::make_unique<ASTPostIncDec>(std::move(post_inc));
      }
      | value DEC %prec POSTFIX { 
        /* This is postinc/dec -> return ASTPost...
           inc_dec should return the token, so that this code can branch.
        */
        std::cout << "Parsed a postdec!" << std::endl;
        auto post_dec = ASTPostIncDec(IncrementType::Decrement, std::move($1));
        $$ = std::make_unique<ASTPostIncDec>(std::move(post_dec));
      }
      | INC value %prec UNARY {
        /* Same idea as above, but preincrement.
        */
        std::cout << "Parsed a preinc!" << std::endl;
        auto pre_inc = ASTPreIncDec(IncrementType::Increment, std::move($2));
        $$ = std::make_unique<ASTPreIncDec>(std::move(pre_inc));
      }
      | DEC value %prec UNARY {
        /* Same idea as above, but preincrement.
        */
        std::cout << "Parsed a predec!" << std::endl;
        auto pre_dec = ASTPreIncDec(IncrementType::Decrement, std::move($2));
        $$ = std::make_unique<ASTPreIncDec>(std::move(pre_dec));
      }
      | unary_op value %prec UNARY {
        /* Returns ASTUnary or AST-> unary_op should return the token.
            branch on unary_op
            --note Unop is now an enum class without a string-view method.
            --I do not want to have to make one right now and once the AST
              is constructing, it can itself be dumped to stdout.
        */
        std::cout << "Parsed a unary expr!" << std::endl;
        auto unary = ASTUnaryop(std::move($1), std::move($2));
        $$ = std::make_unique<ASTUnaryop>(std::move(unary));
      }
        /* BINOPS: These can't be factored into a nonterminal or precedence rules break.  */
      | value AMP value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop BITAND!" << std::endl;
        auto binop = ASTBinop(Binop::Bitand, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value BITOR value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop BITOR!" << std::endl;
        auto binop = ASTBinop(Binop::Bitor, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));

      }
      | value XOR value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop XOR!" << std::endl;
        auto binop = ASTBinop(Binop::Xor, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LSHIFT value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LSHIFT!" << std::endl;
        auto binop = ASTBinop(Binop::Lshift, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value RSHIFT value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop RSHIFT!" << std::endl;
        auto binop = ASTBinop(Binop::Rshift, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value ASTR value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop MUL!" << std::endl;
        auto binop = ASTBinop(Binop::Mul, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value DIV value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop DIV!" << std::endl;
        auto binop = ASTBinop(Binop::Div, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value MOD value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop MOD!" << std::endl;
        auto binop = ASTBinop(Binop::Mod, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value PLUS value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop PLUS!" << std::endl;
        auto binop = ASTBinop(Binop::Plus, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value MINUS value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop MINUS!" << std::endl;
        auto binop = ASTBinop(Binop::Minus, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value EQ value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop EQ!" << std::endl;
        auto binop = ASTBinop(Binop::Eq, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value NEQ value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop NEQ!" << std::endl;
        auto binop = ASTBinop(Binop::Neq, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LT value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LT!" << std::endl;
        auto binop = ASTBinop(Binop::Lt, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value GT value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop GT!" << std::endl;
        auto binop = ASTBinop(Binop::Gt, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LTEQ value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LTEQ!" << std::endl;
        auto binop = ASTBinop(Binop::LtEq, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value GTEQ value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop GTEQ!" << std::endl;
        auto binop = ASTBinop(Binop::GtEq, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LAND value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LAND!" << std::endl;
        auto binop = ASTBinop(Binop::Land, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LOR value {
        /* This has to return ASTBinop */
        std::cout << "Parsed a binop LOR!" << std::endl;
        auto binop = ASTBinop(Binop::Lor, std::move($1), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value QUERY value COLON value {
        /* Transforms into an ASTIf-like expression*/
        std::cout << "Parsed a ternary!" << std::endl;
        auto tern = ASTTernary(std::move($1), std::move($3), std::move($5));
        $$ = std::make_unique<ASTTernary>(std::move(tern));
      }
      | value ASSIGN value {
        /* ASTBinop */
        std::cout << "Parsed assignment!" << std::endl;
         /* NOTE: the binop codegen method is going to get gnarly. 
            Assignment needs to implicitly upgrade a byte to a word.

            Similarly, per what I can deduce thus far, a byte on the
            rhs of a byte-constant needs to truncate back down to a byte.
            e.g getchar-> this returns a byte to stdin, but all vars are words.
            Assignments also need to return the value that was assigned.
            (i.e. 
                - lhs = m_lhs -> codegen();
                  rhs = m_rhs -> codegen();
                  store rhs in lhs
                  return rhs )
         */
        auto binop = ASTBinop(Binop::Assign, std::move($1), std::move($3));
        $$= std::make_unique<ASTBinop>(std::move(binop));
      }
        /* NOTE: all of these need to check for ASTStringDeref
            This isn't legal 
            -- Although, a modernizing of the language, when implemented,
               should probably expressedly allow byte manipulation.
        */ 
      | value PLUSEQ value {
        /* ASTBinop */
        std::cout << "Parsed pluseq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal plus-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::PlusEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value MINUSEQ value {
        /* ASTBinop */
        std::cout << "Parsed minuseq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal minus-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::MinusEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value TIMESEQ value {
        /* ASTBinop */
        std::cout << "Parsed timeseq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal mul-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::TimesEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value DIVEQ value {
        /* ASTBinop */
        std::cout << "Parsed diveq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal div-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::DivEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value MODEQ value {
        /* ASTBinop */
        std::cout << "Parsed modeq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal mod-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::ModEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LSHIFTEQ value {
        /* ASTBinop */
        std::cout << "Parsed lshifteq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal shift-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::LshiftEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value RSHIFTEQ value {
        /* ASTBinop */
        std::cout << "Parsed rshifteq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal shift-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::RshiftEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value ANDEQ value {
        /* ASTBinop */
        std::cout << "Parsed andeq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal and-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::AndEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value XOREQ value {
        /* ASTBinop */
        std::cout << "Parsed xoreq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal xor-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::XorEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value OREQ value {
        /* ASTBinop */
        std::cout << "Parsed oreq!" << std::endl;
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            yy::Parser::error(loc, "Illegal or-assign to byte-name."); 
            YYABORT;
        }
        auto binop = ASTBinop(Binop::OrEq, std::move(lhs), std::move($3));
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | constant { 
        /* constant-token in grammar.txt.
           The specification uses "constant" to mean multiple different
           things, so this is referring to one of:
           numeric or character (byte constant)
           -in memory- byte-constants decay to their ascii value.
           -- This can be String/Numeric/Byte
        */ 
        $$ = std::move($1);
      }
      ;

unary_op : AMP { $$ = Unop::Addr;}
         | MINUS {$$ = Unop::Neg;}
         | LNOT {$$ = Unop::Lnot;}
         | BITNOT {$$ = Unop::Bitnot;}
         ;

arg_list : { /* Null -> empty vec */ }
         | fn_args { 
           std::cout << "Parsed function args!" << std::endl;
           $$ = std::move($1);
         }
         ;


fn_args : value { 
          $$.push_back(std::move($1));
        }
        | fn_args COMMA value { 
          $1.push_back(std::move($3));
          $$ = std::move($1);
        }
        ;



constant : string_constant { 
           std::cout << "Parsed string-constant constant!" << std::endl;
           $$ = std::move($1);
         }
         | numeric { 
           std::cout << "Parsed numeric constant!" << std::endl;
           $$ = std::move($1);
         }
         | CHARACTER {
           /* This is a "byte constant"
             This must return AST byte.
           */
           std::cout << "Parsed byte constant: " << $1 << "!" << std::endl;
           /* This has to be in ascii.
              it'll be "char" type, but it should be fine to cast to uint8_t
           */
           auto byte = ASTByte((uint8_t) $1);
           $$ = std::make_unique<ASTByte>(std::move(byte)); 
         }
         ;

string_constant : STRING_CONST {
                  std::cout << "Parsed a string constant: <" << $1 << "> !" 
                  << std::endl; 
                  auto sc = ASTStringConst(std::move($1));
                  $$ = std::make_unique<ASTStringConst>(std::move(sc));
                }
                ;


numeric: NUMBER { 
        std::cout << "Parsed a number: " << $1 << "!" << std::endl;
        auto num = ASTNumber($1);
        $$ = std::make_unique<ASTNumber>(std::move(num));
       }
       ;

identifier : IDENTIFIER {
            /* There is no ASTIdent or similar, since it's not quite
               needed - instead this propagates the string up to
               the nearest higher nonterminal for its emplacement in the AST.
               */
            std::cout << "Parsed identifier: "  << $1 << " !" << std::endl;
            /* Move instead of copy; The string gets constructed by the lexer
               and propagating things up with copy-assignment is slow.
             */
            $$ = std::move($1);
           }
           ;
%% 

  // USER CODE SECTION

 /* It is assumed that every ASTStatement in this vector is in-fact a ASTWordCase.
    If this invariant is not upheld, there's an error in the grammar implementation.

    ** Also, this is rather spicy, so it needs to be properly tested to ensure the
       casting doesn't bug out.
    --> the pointers are guaranteed to live longer than this function, so
        it should not be expected to encounter nullptr.
    --> i.e. If this throws any bugs, it should only be the casting.
        a nullptr problem indicates an issue with the grammar implementation.
 */
std::vector<std::pair<ptrdiff_t, ptrdiff_t>> case_pair_maker(const std::vector<std::unique_ptr<ASTStatement>>& cases) {
   std::vector<std::pair<ptrdiff_t, ptrdiff_t>> pairs;
   // At the very least, reserve cases.size() slots.
   pairs.reserve(cases.size());

  for (auto & w_case: cases) {
    // Assert that the case is either ASTDefault or ASTWordCase
    auto type = w_case -> type();
    assert((type == ASTType::ASTDefaultCase || type == ASTType::ASTWordCase) && "Type invariant not upheld in ASTWordCase validation.");
    // Skip adding to the vector if it's the default case.
    if (type == ASTType::ASTDefaultCase){
      continue;
    }


    // Grab the raw pointer and manipulate.
    ASTWordCase* w_ref = static_cast<ASTWordCase*>(w_case.get());

    for (auto &cmp : w_ref -> cmps()) {
      // TODO: remove this print stmt amongst the other myriad comments.
      // This -should- be done with a proper debugger, but, breakpoints + bison
      // seems like a headache.
      std::cout << "Emplacing range pair." << std::endl;
      // Assert that it's ASTNumber --> again, it has to be by the grammar.
      auto lhs_type = cmp.first -> type();
      auto rhs_type = cmp.second -> type();
      assert(lhs_type == ASTType::ASTNumber && "LHS of word_comp invariant violated in ASTWordCase validation.");

      assert(rhs_type == ASTType::ASTNumber && "LHS of word_comp invariant violated in ASTWordCase validation.");

      // Similarly, just grab the raw pointer and manipulate.
      ASTNumber* lhs = static_cast<ASTNumber*>(cmp.first.get());
      ASTNumber* rhs = static_cast<ASTNumber*>(cmp.second.get());
      // Cast size_t to ptrdiff_t, since arithmetic is signed.
      ptrdiff_t lhs_val = static_cast<ptrdiff_t>(lhs ->value());
      ptrdiff_t rhs_val = static_cast<ptrdiff_t>(rhs ->value());

      // Push a new pair to the pairs vector.
      // For cases where an "empty range" (e.g. lhs > rhs) is in
      // the case list, swap the two so that this only validates for
      // mutual exclusivity.
      if (lhs_val > rhs_val) {
        pairs.emplace_back(rhs_val, lhs_val);
      } else {
        pairs.emplace_back(lhs_val, rhs_val);
      }
    }
  }
  
  // Return the vector of pairs of ptrdiff_t.
  return pairs;
}

// This is a case of the "activity selection algorithm
bool no_overlaps(std::vector<std::pair<ptrdiff_t, ptrdiff_t>>& pairs) {
  // Vacuous case.
  if (pairs.size() == 1) {
    // TODO: remove this print and just make one-line return once debugging
    // is done proper.
    std::cout << "Vacuous truth: only one word case." << std::endl;
    return true;
  }

  // Sort ascending by the "max" of a range.
  std::sort(pairs.begin(), pairs.end(), [](const auto& p1, const auto& p2) {
    return p1.second < p2.second;
  });
  
  // Start an index to the first maximum.
  size_t k = 0;
  // Loop through the remaining and record the valid ranges.
  // Fail out as soon as we hit an overlap.
  for (size_t i = 1; i < pairs.size(); ++ i) {
    if (pairs[i].first > pairs[k].second){
      // keep a rolling record of the non-overlapping cases
      k = i;
    } else {
      return false;
    }
  }
  return true;
  
}

bool valid_word_case_list(const std::vector<std::unique_ptr<ASTStatement>>& cases){
  // This will never ever hit; a word-case list, by the grammar,
  // is always at least 1 member.
  // But, an empty case list is invalid by the semantics of this function.
  if (cases.empty()) {
    // TODO: remove this print statement before release.
    std::cout << "EMPTY CASE LIST!?" << std::endl;
    return false;
  }
  // Because word cases can possibly have fallthroughs
  // the vacuous pair has to be validated later :(.

  auto pairs = case_pair_maker(cases);
  return no_overlaps(pairs);
}

void yy::Parser::error(const yy::location& l, const std::string& m) {
  std::cerr << l << ": " << m << std::endl;
}

 std::unique_ptr<ASTExpr> check_swap_args_nargs(std::unique_ptr<ASTExpr> id, std::vector<std::unique_ptr<ASTExpr>> params){
  if (id -> type() == ASTType::ASTVariableExpr) {
    auto &var = *static_cast<ASTVariableExpr*>(id.get());

    if (var.name() == ".Nargs") {
      std::cout << "Parsed nargs!" << std::endl;
      auto swap = ASTVariableExpr("__EhNargs");
      return std::make_unique<ASTVariableExpr>(std::move(swap));
    }
    
    if (var.name() == ".Arg") {
      std::cout << "Parsed .Arg!" << std::endl;
      auto lhs = std::make_unique<ASTVariableExpr>("__EhArg");
      // This should be a proper error msg.
      assert(params.size() == 1 && "Invalid number of arguments sent to .Arg");
      auto swap = ASTWordDeref(std::move(lhs), std::move(params[0]));
      return std::make_unique<ASTWordDeref>(std::move(swap));
    }
  } 

  auto fn_call = ASTFnCall(std::move(id), std::move(params));
  return std::make_unique<ASTFnCall>(std::move(fn_call));
 }
