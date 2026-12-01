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
  #include<sstream>
  #include<memory>
  #include<vector>
  #include<cassert>
  #include<algorithm>
  #include "ast.hpp"
   /* This holds some convenience functions to handle string matching for
      things in the stdlib that require intervention.
   */
  #include "name_mangling.hpp"
   /* This holds the errors namepsace for access to EhErrorLocated. */
  #include "errors.hpp"
   /* Holds binops/unary ops with their actual
      semantic meaning separated from token. */
  #include "ops.hpp"
  #include "driver.hpp"

}

%code 
{
  yy::Parser::symbol_type yylex(void *yyscanner, yy::location &loc, ParserDriver &driver);
  bool valid_word_case_list(const std::vector<std::unique_ptr<ASTStatement>>& cases);
  std::unique_ptr<ASTExpr> check_swap_pseudofns(std::unique_ptr<ASTExpr> id, std::vector<std::unique_ptr<ASTExpr>> params, yy::location &loc, const ParserDriver& driver); 
}

 /* NOTE: I think it -should- be possible to handle the manifests (macros)
   as part of the grammar parsing--as far as I know, it's possible to
   use flex states and hijack the token stream during parsing.
   More on this in implementation_notes.txt
 */

  /* TODO: enforce lvalue semantics in parsing for assignments
     LHS can be: ASTWordDeref, ASTVariableExpr, ASTStringDeref for =
     LHS can be: ASTWordDeref, ASTVariableExpr for all aug-assign.
  */


  /* NONTERMINALS :
     - NOTE: goto_labels, g_labels, etc. are nonterminals for twit/inline assembly.
     - Goto is a token and the goto/label statement productions have fewer nonterminals to travel through.
  */
%nterm <std::unique_ptr<ASTStatementList>> program statement_list
%nterm <std::unique_ptr<ASTStatement>> module function manifest external statement simple_statement auto_statement extern_statement if_statement select_statement alternative_statement iterative_statement goto_statement decl_statement transfer_statement interrupt_control_statement twit_statement twit_defn next_statement break_statement return_statement repeat_statement while_statement for_statement string_select_statement word_select_statement string_case word_case auto_var
%nterm <std::unique_ptr<ASTExpr>> value numeric string_constant initial_value list_element auto_size loop_ind constant named_case numeric_case signed_numeric 
%nterm <std::unique_ptr<ASTTwitOp>> twit_op
%nterm <std::vector<std::unique_ptr<ASTTwitOp>>> input_operands output_operands twit_ops
%nterm <std::vector<std::unique_ptr<ASTExpr>>> fn_args initial_list list arg_list 
%nterm <std::vector<std::unique_ptr<ASTStatement>>> auto_defns_list string_case_list word_case_list
%nterm <std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>> w_label word_comp non_relational
%nterm <std::string> identifier initial_string clob_reg g_label string_text substitute
%nterm <std::vector<std::string>> param_list formal_param_list extern_list clobbered_registers clob_regs goto_labels g_labels asm_template 
%nterm <size_t> external_size
%nterm <Unop> unary_op
%nterm <Binop> relational_op
%nterm default

/* TERMINALS/TOKENS */
/* String tokens */
%token <std::string> IDENTIFIER STRING_CONST
/* Char literals */
%token <char> CHARACTER WHITESPACE
/* Integral */
%token <size_t> NUMBER

 /* This is for ending substitution manifests */
%token NEWLINE

 /* TODO: test these out and see if they're hard to read:
    -They may work better if they've got single-quotes around the token literal. 
  */

/* KEYWORDS */
/* auto break case default disable else enable extrn for goto if next return select while repeat */
%token AUTO "auto" EXTRN "extrn"
/* Control Flow */
%token REPEAT "repeat" FOR "for" WHILE "while" BREAK "break" NEXT "next" GOTO "goto" RETURN "return" IF "if" ELSE "else"
/* RANGE_OP is ::  -> it's only for select cases.*/
%token SELECT "select" CASE "case" DEFAULT "default" RANGE_OP "::"
/* Interrupt Control */
%token ENABLE "enable" DISABLE "disable"
/* Inline assembly */
%token TWIT "twit"
/* Assignment */
%token ASSIGN "=" PLUSEQ "+=" MINUSEQ "-=" TIMESEQ "*=" DIVEQ "/=" MODEQ "%="
%token RSHIFTEQ ">>=" LSHIFTEQ "<<=" ANDEQ "&=" XOREQ "^=" OREQ "|="

/* MULTIPLE SEMANTIC (unary and binary):
  -Bitwise And (binary)
  -Address operator (unary)
*/
%token AMP "&"
/* As does asterisk */
%token ASTR "*"

/* Binops (that aren't assignment)  */
/* Relational  */
%token EQ "==" NEQ "!=" GT ">" GTEQ ">=" LT "<" LTEQ "<="
/* Arithmetic */
%token PLUS "+" MINUS "-"
%token DIV "/" MOD "%"
/* Bitwise */
%token BITOR "|" XOR "^"
/* Logical */
%token LAND "&&" LOR "||" LSHIFT "<<" RSHIFT ">>"
/* Special*/
/* The ternary ? */
%token QUERY "?"

/* Unary ops (non-pointer) */
/* Arithmetic */
%token INC "++" DEC "--"
/* Bitwise */
%token BITNOT "~"
/* Logical */
%token LNOT "!"

/* Syntax tokens */
%token LMOE "(" RMOE ")"
%token LCURLY "{" RCURLY "}"
%token LLARRY "[" RLARRY "]"

%token COLON ":" SEMI ";" COMMA ","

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

%%

  /* Top level eh-program */

start: program {
       driver.accept_ast_root(std::move($1));
      }

program : module {

          auto mod = ASTStatementList({loc.begin.line, loc.begin.column});
          mod.add_statement(std::move($1));
          $$ = std::make_unique<ASTStatementList>(std::move(mod));
        }
        | program module {
          $1 -> add_statement(std::move($2));
          $$ = std::move($1); 
        }
        ;

module : external {
         $$ = std::move($1);
       }
       | function {
         $$ = std::move($1);
       }
       ;
  /* So, this is a gnarly thing you can do in bison. */
manifest: identifier ASSIGN { 
           driver.start_manifest_record(); } substitute NEWLINE {
           driver.add_manifest(std::move($1), std::move($4));
           driver.stop_manifest_record();

        };

substitute: %empty {
             $$ = std::string{};
          }
          | substitute string_text {
             $1 += $2;
             $$ = std::move($1);
          }
          ;


string_text: WHITESPACE {
             $$ += $1;
           }
           | CHARACTER {
             $$ += $1;
           }
           | IDENTIFIER {
             $$ += $1;
           }
           | STRING_CONST {
             $$ += $1;
           }
           ;

external : identifier initial_value SEMI {
           auto node = ASTGlobalNumber(std::move($1), std::move($2), {loc.begin.line, loc.begin.column});
           $$ = std::make_unique<ASTGlobalNumber>(std::move(node));
         }
         | identifier LCURLY external_size RCURLY initial_string SEMI {
           /* It doesn't matter whether the initial size is null or not,
              nor if the string is null.
              The maximum of the two is the size of the global string.
            */
           auto node = ASTGlobalString(std::move($1), $3, std::move($5), {loc.begin.line, loc.begin.column});
           $$ = std::make_unique<ASTGlobalString>(std::move(node));
         }
         | identifier LLARRY external_size RLARRY initial_list SEMI {
           auto node = ASTGlobalArray(std::move($1), $3, std::move($5), {loc.begin.line, loc.begin.column});
           $$ = std::make_unique<ASTGlobalArray>(std::move(node));
         }

       /* TODO: this is a little crusty -> probably a sign to
        * not -do- this in general and instead use a proper preprocessor.
        * This is more or less an experiment to see what I can get away with.
        * */
       | manifest {
        /* Just return an empty statement for the manifest I guess. */
        auto nop = ASTNop{{loc.begin.line, loc.begin.column}}; 
        $$ = std::make_unique<ASTNop>(std::move(nop));
       }
         ;

external_size : %empty {/* Null -> in global-scope, null is to be treated as 0.
                    A 0-size array/string will just take the maximum of either 1 or
                    vector size.
                 */
                  $$ = 0;
              }
              | NUMBER {
                $$ = $1;
              }
              ;

initial_value : %empty { /* Null -> this resoves to ASTNumber with value 0 */
                  $$ = std::make_unique<ASTNumber>(ASTNumber(0, {loc.begin.line, loc.begin.column}));
              }
              | numeric { /* This resolves to ASTNumber, which has already parsed.*/
                $$ = std::move($1);
              }
              | identifier { 
                /* This -becomes- ASTVariableExpr */
                auto var = ASTVariableExpr(std::move($1), {loc.begin.line, loc.begin.column});
                $$ = std::make_unique<ASTVariableExpr>(std::move(var));
              }
              ;

initial_string : %empty {/* NULL -- the empty string */
                  $$ = std::string{};
               }
               | STRING_CONST { $$ = std::move($1);}
               ;

initial_list :  %empty { /* NULL -> this will propagate the bison-constructed empty vector. */}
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
                auto id = ASTGlobalIdentifier(std::move($1), {loc.begin.line, loc.begin.column});
               $$ = std::make_unique<ASTGlobalIdentifier>(std::move(id)); 
               }
             | string_constant {
               $$ = std::move($1);
             }
             | LLARRY list RLARRY { 
               /* Matrices/nested lists */ 
               auto exp_list = ASTExprList(std::move($2), {loc.begin.line, loc.begin.column});
               $$ = std::make_unique<ASTExprList>(std::move(exp_list));
             }
             ;

function : identifier LMOE param_list RMOE statement {
           /* If the param_list is empty, or is a single-element vector with "?",
              just ignore it.
              If it's of size > 1 or == 1 and that 1 argument is not "?", move the params list.
           */
           std::vector<std::string> args{};
           if ($3.size() > 1 || ($3.size() == 1 && $3[0] != "?")) args = std::move($3);
           auto fn_def = ASTFnDefn(std::move($1), args, std::move($5), {loc.begin.line, loc.begin.column});
           $$ = std::make_unique<ASTFnDefn>(std::move(fn_def));
        }
        ;

param_list : %empty {  /* Null -> this returns an empty vector (bison constructed). */
           }
           | QUERY {
             /* I am not completely confident that this is the proper semantics
                of this operator, but it's my going hypothesis that this is
                more of a "warn the user that the stack frame can be massive"
                sort of deal.
              */
             std::vector<std::string> qv{"?"};
             $$ = std::move(qv);
           }
           | formal_param_list { /* A list of identifier parameters */ 
             $$ = std::move($1);
           }
           ;
formal_param_list : identifier {
                    $$.push_back(std::move($1));
                  }
                  | formal_param_list COMMA identifier {
                    $1.push_back(std::move($3));
                    $$ = std::move($1);
                  }
                  ;


statement : simple_statement SEMI { 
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
            auto label = ASTLabel(std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
            $$ = std::make_unique<ASTLabel>(std::move(label));
          }
          | SEMI { 
            /* The empty statement is a valid statement. */
            /* Since this can end up propagating a nullptr up
               treat the empty statement as a "nop" 
               In codegen, this is going to show up as an
               idempotent operation--eg. 0 xor 0
            */
            auto nop = ASTNop{{loc.begin.line, loc.begin.column}}; 
            $$ = std::make_unique<ASTNop>(std::move(nop));
          }
          ;
statement_list : statement {
                 std::vector<std::unique_ptr<ASTStatement>> stmts{};
                 stmts.push_back(std::move($1));
                 auto list = ASTStatementList(std::move(stmts), {loc.begin.line, loc.begin.column});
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
                   auto expr_stat = ASTExpressionStatement(std::move($1), {loc.begin.line, loc.begin.column});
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
                 auto autodecl = ASTAuto(std::move($2), {loc.begin.line, loc.begin.column});
                 $$ = std::make_unique<ASTAuto>(std::move(autodecl));
              }
              ;

auto_defns_list : auto_var { 
                  $$.push_back(std::move($1));
                }
                | auto_defns_list COMMA auto_var {
                  assert($3 && "A null autovar shouldn't be added to auto_defns list");
                  $1.push_back(std::move($3));
                  $$ = std::move($1);
                }
                ;

auto_var: identifier {  
          auto var = ASTScalarVariable(std::move($1), {loc.begin.line, loc.begin.column});
          $$= std::make_unique<ASTScalarVariable>(std::move(var));
        }
          /* a[size] -> a word array decl.*/
        | identifier LLARRY auto_size RLARRY  {
          std::unique_ptr<ASTExpr> num = std::move($3);
          assert(num -> type() == ASTType::ASTNumber && "Type Invariant violated in auto_size production.");
          ASTNumber &a_size = *static_cast<ASTNumber*>(num.get());
          size_t arr_size = a_size.value();
          auto var = ASTArrayVariable(std::move($1), arr_size, {loc.begin.line, loc.begin.column});
          $$ = std::make_unique<ASTArrayVariable>(std::move(var));
        
        }
          /* str{size} -> a byte array decl.*/
        | identifier LCURLY auto_size RCURLY {
          std::unique_ptr<ASTExpr> num = std::move($3);
          assert(num -> type() == ASTType::ASTNumber && "Type Invariant violated in auto_size production.");
          ASTNumber &a_size = *static_cast<ASTNumber*>(num.get());
          size_t arr_size = a_size.value();
          auto var = ASTStringVariable(std::move($1), arr_size, {loc.begin.line, loc.begin.column});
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
                   
                   auto externdecl = ASTExtern(std::move($2), {loc.begin.line, loc.begin.column});
                   $$ = std::make_unique<ASTExtern>(std::move(externdecl));
                 }
                 ;

extern_list : identifier {
              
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
                     
                     $$ = std::move($1);
                   }
                   | break_statement {
                     $$ = std::move($1); 
                   }
                   | return_statement {
                     
                     $$ = std::move($1);
                   }
                   ;

goto_statement : GOTO identifier { 
                 auto go = ASTGoto(std::move($2), {loc.begin.line, loc.begin.column});
                 $$ = std::make_unique<ASTGoto>(std::move(go));
               }
               ;

next_statement : NEXT {
                 auto next = ASTLoopControl(LoopControl::Continue, {loc.begin.line, loc.begin.column});
                 $$ = std::make_unique<ASTLoopControl>(std::move(next));
               }
               ;

break_statement : BREAK {
                  auto brk = ASTLoopControl(LoopControl::Break, {loc.begin.line, loc.begin.column});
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
                   auto ret = ASTReturn(nullptr, {loc.begin.line, loc.begin.column});
                   $$ = std::make_unique<ASTReturn>(std::move(ret));
                 }
                   /* return ( value )  */
                 | RETURN LMOE value RMOE {
                   auto ret = ASTReturn(std::move($3), {loc.begin.line, loc.begin.column});
                   $$ = std::make_unique<ASTReturn>(std::move(ret));
                 }
                 ;

  /* This has to return ASTInterruptControl */
interrupt_control_statement : ENABLE {
                              auto en = ASTInterruptControl(InterruptDelta::Enable, {loc.begin.line, loc.begin.column});
                              $$ = std::make_unique<ASTInterruptControl>(std::move(en));
                            }
                            | DISABLE {
                               
                               auto en = ASTInterruptControl(InterruptDelta::Disable, {loc.begin.line, loc.begin.column});
                               $$ = std::make_unique<ASTInterruptControl>(std::move(en));
                            }
                            ;


twit_statement : TWIT LMOE twit_defn RMOE {
                 /* twit_defn should be expected to return ASTTwit 
                    This should just propagate it up by assigning the right node.
                 */
                 $$ = std::move($3);
               }
               ;

twit_defn : asm_template COLON output_operands COLON input_operands COLON clobbered_registers COLON goto_labels {
            auto twit = ASTTwit(std::move($1), std::move($3), std::move($5), std::move($7), std::move($9), {loc.begin.line, loc.begin.column});
            $$ = std::make_unique<ASTTwit>(std::move(twit));
          }
          ;
  
  /* To make it easier to write multi-line asm, 
     asm template strings will implicitly concatenate like C
     - This behavior does not extend to other uses of string constants.
  */
asm_template : STRING_CONST { 
               $$.push_back(std::move($1));
             }
             | asm_template STRING_CONST {
               $1.push_back(std::move($2));
               $$ = std::move($1);
             }
             ;

output_operands : %empty { /* Null -> empty vector gets returned. */}
                | twit_ops {
                  $$ = std::move($1);
                }
                ;

input_operands : %empty { /* Null -> empty vector gets returned. */}
               | twit_ops{ 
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


twit_op : STRING_CONST LMOE identifier RMOE {
          auto id = std::make_unique<ASTVariableExpr>(ASTVariableExpr(std::move($3), {loc.begin.line, loc.begin.column}));
          auto op = ASTTwitOp(std::move($1), std::move(id), {loc.begin.line, loc.begin.column});
          $$ = std::make_unique<ASTTwitOp>(std::move(op));
       }
       ;

clobbered_registers : %empty {/* Null -> bison returns empty vector. */}
                    | clob_regs { 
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

clob_reg : STRING_CONST {
           /* This has to return ASTStringConst*/
           $$ = std::move($1);
         }
         ;

goto_labels : %empty { /* Null -> empty vector */ }
            | g_labels {
              /* This is effectively identical to clobbered_registers,
                 It's just a lot easier to debug with named rules.
               */
              $$ = std::move($1);
            }
            ;

g_labels : g_label {
           $$.push_back(std::move($1));
         }
         | g_labels COMMA g_label {
           $1.push_back(std::move($3));
           $$ = std::move($1);
         }
         ;
 g_label: STRING_CONST {
          $$ = std::move($1); 
         };


alternative_statement : if_statement { 
                        /*Propagates ASTIf*/
                        $$ = std::move($1);
                      }
                      | select_statement {
                        /* Propagates ASTStatement -> could be Word or String select */
                        $$ = std::move($1);
                      }
                      ;

if_statement : IF LMOE value RMOE statement %prec THEN {
               /* Returns ASTIf with a null else block*/
               auto ifstat = ASTIf(std::move($3), std::move($5), nullptr, {loc.begin.line, loc.begin.column});
               $$ = std::make_unique<ASTIf>(std::move(ifstat));
             }
             | IF LMOE value RMOE statement ELSE statement { 
               /* Returns ASTIf with a non-null else */
               auto ifstat = ASTIf(std::move($3), std::move($5), std::move($7), {loc.begin.line, loc.begin.column});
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
                          auto sel = ASTStringSelect(std::move($3), std::move($6), {loc.begin.line, loc.begin.column});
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
              auto s_case = ASTStringCase(std::move($1), std::move($2), {loc.begin.line, loc.begin.column});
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
                ASTDefaultCase dc = std::move(*static_cast<ASTDefaultCase*>(s_case.get()));
                auto new_s_case = ASTStringCase(std::move(dc), {loc.begin.line, loc.begin.column});
                new_s_case.add_case(std::move($1));
                $$ = std::make_unique<ASTStringCase>(std::move(new_s_case));
              }
            }
            | default statement {
              
              /* Returns ASTDefault */ 
              auto def = ASTDefaultCase(std::move($2), {loc.begin.line, loc.begin.column});
              $$ = std::make_unique<ASTDefaultCase>(std::move(def));
            }
            | default string_case {
              /* I think if there's more than one default, just produce an error.
                 at least for now.*/
              std::unique_ptr<ASTStatement> s_case = std::move($2);
              auto a_type = s_case -> type();
              assert((a_type == ASTType::ASTStringCase || a_type == ASTType::ASTDefaultCase) && "Type mismatch in String-Case parsing.");
              assert(a_type != ASTType::ASTDefaultCase && "TODO: Warning for multiple default cases in select..");
              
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
                        auto w_cases = std::move($6);
                        if (!valid_word_case_list(w_cases)) {
                           driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::Unspecified, "Overlapping word-select ranges.");
                           YYABORT;
                        }
                        auto w_select = ASTWordSelect(std::move($3), std::move(w_cases), {loc.begin.line, loc.begin.column});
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

word_case : w_label statement { 
            auto cmp = std::vector<std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>>{};
            cmp.push_back(std::move($1));
            auto w_case = ASTWordCase(std::move(cmp), std::move($2), {loc.begin.line, loc.begin.column});
            $$ = std::make_unique<ASTWordCase>(std::move(w_case));
          }
          | w_label word_case { 
            /* Like with string case matching this needs to interrogate what's returned here.
               It's going to either be of ASTWordCase or ASTDefault.

               If it's ASTWordCase, add the std::unique_ptr<std::pair<ASTExpr, ASTExpr>>
               to the RHS' word-case vector with .add_case(...) and bubble it up.
              
               If it's ASTDefault, then its known to be at the very end of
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
              ASTDefaultCase dc = std::move(*static_cast<ASTDefaultCase*>(w_case.get()));
              auto new_w_case = ASTWordCase(std::move(dc), {loc.begin.line, loc.begin.column});
              new_w_case.add_case(std::move($1));
              $$ = std::make_unique<ASTWordCase>(std::move(new_w_case));
            }
          }
          | default statement {
            /* This has to return ASTDefault.  */
            auto def = ASTDefaultCase(std::move($2), {loc.begin.line, loc.begin.column});
            $$ = std::make_unique<ASTDefaultCase>(std::move(def));
          }
          | default word_case {
            auto w_case = std::move($2);
            auto a_type = w_case -> type();
            assert((a_type == ASTType::ASTWordCase || a_type == ASTType::ASTDefaultCase) && "Type mismatch in Word-Case parsing.");

             /* This assert should be a warning--possibly an error condition. 
                Same as with ASTStringCase
             */
            assert(a_type != ASTType::ASTDefaultCase && "TODO: error message for multiple default word cases.");
            auto wc = std::unique_ptr<ASTWordCase>(static_cast<ASTWordCase*>(w_case.release()));
            wc -> holds_default() = true;
            $$ = std::move(wc);
          }
          ;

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
                   value() shouldn't really be mutable, but Id rather lick sandpaper than try
                   and make builders happen with unique_ptr everywhere.
                */
                (side -> value()) = (side -> value()) - 1;

                /* LHS is min_int (as usize)*/
                auto lhs_val = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::min());
                auto lhs = std::make_unique<ASTNumber>(ASTNumber(lhs_val, {loc.begin.line, loc.begin.column}));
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
                auto lhs = std::make_unique<ASTNumber>(ASTNumber(lhs_val, {loc.begin.line, loc.begin.column}));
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
                auto rhs = std::make_unique<ASTNumber>(ASTNumber(rhs_val, {loc.begin.line, loc.begin.column}));
                $$ = std::make_pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>(
                  std::move(side),
                  std::move(rhs)
                );
                break;
              }
              case Binop::GtEq: {
                /* Side is LHS. */
                auto rhs_val = static_cast<std::size_t>(std::numeric_limits<std::ptrdiff_t>::max());
                auto rhs = std::make_unique<ASTNumber>(ASTNumber(rhs_val, {loc.begin.line, loc.begin.column}));
                $$ = std::make_pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>(
                  std::move(side),
                  std::move(rhs)
                );
                break;
              }
               /* This is technically unreachable by the grammar. */
              default: {
               assert(false && "Unreachable: invalid operator in word select.");
               }
            }
          }
          ;

non_relational : numeric_case { 
                 auto np = std::move($1);
                 assert((np -> type() == ASTType::ASTNumber) && "Type invariant violated in word_comp." );
                 auto lhs = std::unique_ptr<ASTNumber>(static_cast<ASTNumber*>(np.release()));
                 // Copy to the rhs.
                 size_t num = lhs -> value();
                 auto rhs = std::make_unique<ASTNumber>(ASTNumber(num,{loc.begin.line, loc.begin.column}));
                 $$ = std::make_pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>(std::move(lhs), std::move(rhs));
               }
               | numeric_case RANGE_OP signed_numeric {
                 std::unique_ptr<ASTExpr> p_lhs = std::move($1);
                 std::unique_ptr<ASTExpr> p_rhs = std::move($3);
                 assert(p_lhs -> type() == ASTType::ASTNumber && "word case range up type invariant violation lhs."); 
                 assert(p_rhs -> type() == ASTType::ASTNumber && "word case range up type invariant vioration rhs."); 

                 auto lhs = std::unique_ptr<ASTNumber>(static_cast<ASTNumber*>(p_lhs.release()));
                 auto rhs = std::unique_ptr<ASTNumber>(static_cast<ASTNumber*>(p_rhs.release()));
                 
                 if (lhs -> value() > rhs -> value ()) {
                   std::stringstream err_msg;
                   err_msg << "Warning: Empty range! min:" << lhs -> value() << "max: " << rhs -> value();
                   /* Emit a small warning; this isn't illegal, but it's most likely undesired behavior. */
                   driver.emit_parse_warning(loc.begin.line, loc.begin.column, err_msg.str());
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
                      $$ = std::move($1);
                    }
                    | while_statement {
                       /* Propagates ASTWhile */
                      $$ = std::move($1);
                    }
                    | for_statement { 
                       /* Propagates ASTFor */
                      $$ = std::move($1);
                    }
                    ;

repeat_statement : REPEAT statement {
                   /* Return ASTRepeat */
                   auto repeat = ASTRepeat(std::move($2), {loc.begin.line, loc.begin.column});
                   $$ = std::make_unique<ASTRepeat>(std::move(repeat));
                 }
                 ;

while_statement : WHILE LMOE value RMOE statement {
                  /* Return ASTWhile */
                  auto wh_stat = ASTWhile(std::move($3), std::move($5), {loc.begin.line, loc.begin.column});
                  $$ = std::make_unique<ASTWhile>(std::move(wh_stat));
                }
                ;
      /* for ( <expr-init> ; <expr-test> ; <expr-incr> ) statement */
for_statement : FOR LMOE loop_ind SEMI value SEMI loop_ind RMOE statement {
                /* Return ASTFor*/
                auto for_stat = ASTFor(std::move($3), std::move($5), std::move($7), std::move($9), {loc.begin.line, loc.begin.column});
                $$ = std::make_unique<ASTFor>(std::move(for_stat));
              }
              ;

loop_ind : %empty { /* Null */
             $$ = nullptr;
         } 
         | value { 
           $$ = std::move($1);
         }
         ;

value : LMOE value RMOE {
        $$ = std::move($2);
      }
        /* ASTWordDeref, ASTStringDeref, IDENTIFIER are lvalues. */
        /* These next three rules are lvalues (in addition to byte_name) */
      | identifier {
        /* ASTVariableExpr */
        auto expr = ASTVariableExpr(std::move($1), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTVariableExpr>(std::move(expr));
      }
      | ASTR value %prec UNARY { 

        std::unique_ptr<ASTExpr> lhs = std::move($2);
        /* Rhs is just 0*/
        auto rhs = std::make_unique<ASTNumber>(ASTNumber(0, {loc.begin.line, loc.begin.column}));
        auto deref = ASTWordDeref(std::move(lhs), std::move(rhs), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTWordDeref>(std::move(deref));
        
      }
      | value LLARRY value RLARRY %prec POSTFIX {
        auto deref = ASTWordDeref(std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTWordDeref>(std::move(deref));
      }
      | value LCURLY value RCURLY %prec POSTFIX {
        auto deref = ASTStringDeref(std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTStringDeref>(std::move(deref));
      }
      | value LMOE arg_list RMOE %prec POSTFIX{ 
        std::unique_ptr<ASTExpr> id = std::move($1);
        switch (id -> type()) {
          /* Word derference via indexing/explicit unary dereference decay to
             the same operations and are both valid callable lvalues.*/
          case ASTType::ASTWordDeref:
          case ASTType::ASTVariableExpr:
            break;
          default:
            { 
              driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Invalid lvalue reference: not a callable.");
              YYABORT;
             }
        } 
        
         /* Handle the stdllib Nargs and Arg here after validating lvalues. */
         /* Name mangling isn't done yet--change this code--and bury it once
            things become a bit more concrete.
            -- For now this is just a bandaid to get the 
               codegen going for example programs.
         */
        $$ = check_swap_pseudofns(std::move(id), std::move($3), loc, driver);
      }
      | value INC %prec POSTFIX { 
        auto post_inc = ASTPostIncDec(IncrementType::Increment, std::move($1), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTPostIncDec>(std::move(post_inc));
      }
      | value DEC %prec POSTFIX { 
        auto post_dec = ASTPostIncDec(IncrementType::Decrement, std::move($1), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTPostIncDec>(std::move(post_dec));
      }
      | INC value %prec UNARY {
        auto pre_inc = ASTPreIncDec(IncrementType::Increment, std::move($2), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTPreIncDec>(std::move(pre_inc));
      }
      | DEC value %prec UNARY {
        auto pre_dec = ASTPreIncDec(IncrementType::Decrement, std::move($2), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTPreIncDec>(std::move(pre_dec));
      }
      | unary_op value %prec UNARY {
        auto unary = ASTUnaryop(std::move($1), std::move($2), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTUnaryop>(std::move(unary));
      }
        /* BINOPS: These can't be factored into a nonterminal or precedence rules break.  */
      | value AMP value {
        
        auto binop = ASTBinop(Binop::Bitand, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value BITOR value {
        
        auto binop = ASTBinop(Binop::Bitor, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value XOR value {
        
        auto binop = ASTBinop(Binop::Xor, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LSHIFT value {
        
        auto binop = ASTBinop(Binop::Lshift, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value RSHIFT value {
        
        auto binop = ASTBinop(Binop::Rshift, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value ASTR value {
        
        auto binop = ASTBinop(Binop::Mul, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value DIV value {
        auto binop = ASTBinop(Binop::Div, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value MOD value {
        
        auto binop = ASTBinop(Binop::Mod, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value PLUS value {
        
        auto binop = ASTBinop(Binop::Plus, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value MINUS value {
        
        auto binop = ASTBinop(Binop::Minus, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value EQ value {
        
        auto binop = ASTBinop(Binop::Eq, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value NEQ value {
        
        auto binop = ASTBinop(Binop::Neq, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LT value {
        
        auto binop = ASTBinop(Binop::Lt, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value GT value {
        
        auto binop = ASTBinop(Binop::Gt, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LTEQ value {
        
        auto binop = ASTBinop(Binop::LtEq, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value GTEQ value {
        
        auto binop = ASTBinop(Binop::GtEq, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LAND value {
        
        auto binop = ASTBinop(Binop::Land, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LOR value {
        
        auto binop = ASTBinop(Binop::Lor, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value QUERY value COLON value {
        auto tern = ASTTernary(std::move($1), std::move($3), std::move($5), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTTernary>(std::move(tern));
      }
      | value ASSIGN value {
        auto binop = ASTBinop(Binop::Assign, std::move($1), std::move($3), {loc.begin.line, loc.begin.column});
        $$= std::make_unique<ASTBinop>(std::move(binop));
      }
        /* NOTE: all of these need to check for ASTStringDeref
            This isn't legal 
            -- Although, a modernizing of the language, when implemented,
               should probably expressedly allow byte manipulation.
        */ 
      | value PLUSEQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal plus-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::PlusEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value MINUSEQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal minus-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::MinusEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value TIMESEQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal Mul-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::TimesEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value DIVEQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal Div-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::DivEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value MODEQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal Mod-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::ModEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value LSHIFTEQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal Shift-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::LshiftEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value RSHIFTEQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal Shift-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::RshiftEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value ANDEQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal AND-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::AndEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value XOREQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal XOR-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::XorEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTBinop>(std::move(binop));
      }
      | value OREQ value {
        /* ASTBinop */
        std::unique_ptr<ASTExpr> lhs = std::move($1);
        if (lhs -> type() == ASTType::ASTStringDeref) {
            driver.set_semantic_error(loc.begin.line, loc.begin.column, errors::CompilerError::IllegalLvalue, "Illegal Or-assignment to byte-name");
            YYABORT;
        }
        auto binop = ASTBinop(Binop::OrEq, std::move(lhs), std::move($3), {loc.begin.line, loc.begin.column});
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

arg_list : %empty { /* Null -> empty vec */ }
         | fn_args { 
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
           
           $$ = std::move($1);
         }
         | numeric { 
           
           $$ = std::move($1);
         }
         | CHARACTER {
           /* This is a "byte constant"
             This must return AST byte.
           */
           
           /* This has to be in ascii.
              it'll be "char" type, but it should be fine to cast to uint8_t
           */
           auto byte = ASTByte((uint8_t) $1, {loc.begin.line, loc.begin.column});
           $$ = std::make_unique<ASTByte>(std::move(byte)); 
         }
         ;

string_constant : STRING_CONST {
                  auto sc = ASTStringConst(std::move($1), {loc.begin.line, loc.begin.column});
                  $$ = std::make_unique<ASTStringConst>(std::move(sc));
                }
                ;


numeric: NUMBER { 
        auto num = ASTNumber($1, {loc.begin.line, loc.begin.column});
        $$ = std::make_unique<ASTNumber>(std::move(num));
       }
       ;

identifier : IDENTIFIER {
            /* There is no ASTIdent or similar, since it's not quite
               needed - instead this propagates the string up to
               the nearest higher nonterminal for its emplacement in the AST.

            */
             
            auto id = std::move($1);
            $$ = std::move(id);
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

    TODO: look at moving most of these to a separate file--it's much harder to debug/write code here.
    ** Syntax highlighting is -fuzzing- out and it's very difficult to read verbose code here.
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

  // This is a case of the "activity selection algorithm"
bool no_overlaps(std::vector<std::pair<ptrdiff_t, ptrdiff_t>>& pairs) {
  // Vacuous case.
  if (pairs.size() == 1) {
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
  // But, an empty case list is still invalid.
  if (cases.empty()) {
    return false;
  }

  // Because word cases can possibly have fallthroughs
  // the vacuous pair has to be validated later :(.
  auto pairs = case_pair_maker(cases);
  return no_overlaps(pairs);
}
 /* NOTE: I believe this signature itself is generated, even if the
    location object is also a class member.
    ** loc.begin.line -> line start
    ** loc.end.line -> line end
    ** loc.begin.column -> column start
    ** loc.end.column -> column end
 */
void yy::Parser::error(const yy::location& l, const std::string& m) {
  /* It's fine to just access member variables here. 
     Set the parser error with the convenience function and let yyterminate
     (called afterward) just end parsing.
     NOTE: if using the error recovery api, this will get clobbered if
     there's an additional error.
     - Failing early seems preferable though.
  */
  driver.set_parse_error(l.begin.line, l.begin.column, m);

}

std::unique_ptr<ASTExpr> check_swap_pseudofns(std::unique_ptr<ASTExpr> id, std::vector<std::unique_ptr<ASTExpr>> params, yy::location& loc, const ParserDriver& driver){
  if (id -> type() == ASTType::ASTVariableExpr) {
    auto &var = *static_cast<ASTVariableExpr*>(id.get());

    if (eh_mangle::is_nargs(var.name())) {
      auto swap = ASTVariableExpr(var.name(), {loc.begin.line, loc.begin.column});
      return std::make_unique<ASTVariableExpr>(std::move(swap));
    }
    
    if (eh_mangle::is_arg(var.name())) {
      auto lhs = std::make_unique<ASTVariableExpr>(ASTVariableExpr(var.name(), {loc.begin.line, loc.begin.column}));
      
      if (params.size() != 1) {
        driver.emit_parse_warning(loc.begin.line, loc.begin.column, "Unexpected number of arguments sent to .Arg(n). This will return the first argument.");
      }
      
      // By the grammar an index operation a[n] will always have an a and an n.
      // Since .Arg is implemented as a pseudofunction that desugars to args[n],
      // this has to do some massaging.
      //
      // If params is an empty list, inject a small ASTNumber node into the tree so that
      // the language's function semantics appear as specified.
      if (params.empty()) {
        // Construct a unique pointer to ASTNumber in the back of the params vector so that it
        // has at least one memember.
        params.emplace_back(std::make_unique<ASTNumber>(ASTNumber(0, {loc.begin.line, loc.begin.column})));
      }

      auto swap = ASTWordDeref(std::move(lhs), std::move(params[0]), {loc.begin.line, loc.begin.column});
      return std::make_unique<ASTWordDeref>(std::move(swap));
    }

    if (eh_mangle::is_ptr_cast(var.name())){
      if (params.size() != 1) {
        driver.emit_parse_warning(loc.begin.line, loc.begin.column, "Unexpected number of arguments sent to .Ptr(n). Behavior is undefined.");
      }
      // ASTCast will handle nullptr; if params.is_empty, push nullptr.
      if (params.empty()) {
        params.push_back(nullptr);
      }
      
      auto cast = ASTCast(std::move(params[0]), CastType::Pointer, {loc.begin.line, loc.begin.column});
      return std::make_unique<ASTCast>(std::move(cast));
      
    }
    if (eh_mangle::is_word_cast(var.name())) {
      if (params.size() != 1) {
        driver.emit_parse_warning(loc.begin.line, loc.begin.column, "Unexpected number of arguments sent to .Wrd(n). Behavior is undefined.");
      }

      // ASTCast will handle nullptr; if params.is_empty, push nullptr.
      if (params.empty()) {
        params.push_back(nullptr);
      }

      auto cast = ASTCast(std::move(params[0]), CastType::Word, {loc.begin.line, loc.begin.column});
      return std::make_unique<ASTCast>(std::move(cast));
    }
    if (eh_mangle::is_byte_cast(var.name())){
      if (params.size() != 1) {
        driver.emit_parse_warning(loc.begin.line, loc.begin.column, "Unexpected number of arguments sent to .Byt(n). Behavior is undefined.");
      }
      // ASTCast will handle nullptr; if params.is_empty, push nullptr.
      if (params.empty()) {
        params.push_back(nullptr);
      }
      auto cast = ASTCast(std::move(params[0]), CastType::Byte, {loc.begin.line, loc.begin.column});
      return std::make_unique<ASTCast>(std::move(cast));
    }
  } 

  auto fn_call = ASTFnCall(std::move(id), std::move(params), {loc.begin.line, loc.begin.column});
  return std::make_unique<ASTFnCall>(std::move(fn_call));
 }
