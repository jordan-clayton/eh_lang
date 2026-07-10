#pragma once
#include <memory>
#include <string>
#include <vector>

// NOTE: for codegen -> if storing token literals (likely a good idea for
// binops/relational ops) Include "parser.hpp"
// After bison generates the parser, the token-integer mappings will be
// generated and accessible.

class ASTExpr;
class ASTStatement;
class ASTProgram;

class AST {
public:
  virtual ~AST() {}
  // TODO: llvm codegen stuff.
  // This could be done by visitor, but since this is exclusively for codegen,
  // I think it suffices to have a concrete interface method for codegen.
  // If it at some point becomes desirable to have an Eh interpreter,
  //  refactor this AST to the visitor pattern or add an evaluate virtual
  //  method.
  // - (I'm lukewarm on visitors as a pattern; I think it's perfectly cromulent
  //    to do it procedurally by methods and functions);
};

// TODO:
// Public Constructors
// Finish Node definitions
// TODO: reason about where it might be appropriate to have concrete types
//  -> Most of the semantics are pretty much covered by the grammar itself
//  -> but the additional type strictness may prove to be useful over upcasting
//  to parent classes; I'm not sure yet.

class ASTProgram : public AST {};

class ASTExpr : public AST {};

// I'm not sure whether
class ASTStatement : public AST {};

// FUNCTIONS

// Function prototypes/defns.
// I'm not sure whether a function prototype should be its own node.
// NOTE: this needs to insert (at most) two hidden parameters (see below and in
// notes) arg1: the the number of arguments passed to this function
//
// arg2: the
// address of the first argument passed by the caller to this function.
//
// arg1 and arg2 should have special reserved names that are illegal
// Or: that are at least 32 characters in length (illegal in eh).
//
// This needs to use a stack allocation (alloca):
// see: https://llvm.org/docs/tutorial/MyFirstLanguageFrontend/LangImpl07.html
// and see:
// https://stackoverflow.com/questions/76686244/in-c-llvm-builder-api-how-can-i-get-the-address-of-a-stack-allocated-variable
// - Promote allocas to registers where possible (most of this language is SSA
// friendly)
// - .Arg(n) can then be macro-substituted into an ASTWordDeref(arg2, n)
//
// -Builder.CreateAlloca(...) returns the memory address an argument in an
// llvm::AllocaInst* pointer
//  - This can and should be cached somewhere so that
//  after Builder.CreateStore(arg2, Alloca) is called,
//  can store the memory address.
//
//  - I'm not 100% sure what to do/how to handle a parameter missmatch
//    - At the very least, every function definition -has- to have at least two
//    hidden arguments
//    - I believe it's completely fine to just Alloca to create a "stack frame",
//    as the language
//      originally specifies anyway (it's a stack-based machine and not register
//      based).
//    -> something like:
//        - llvm.stacksave (look into this; there's an intrinsic and probably a
//        builder.)
//        - alloca calls (save first alloca so its pointer can be put into arg2)
//        - llvm.stackrestore (look into this; ibid)
//        - This effectively models the call stack.
//
//

// Further notes:
// - need to double-check the semantics of returns and functions
// - I -believe- they all just return a word, even if they're "void" functions
// - For strings, the word should be a pointer to wherever the string lives
// (stack/data sectn/heap)
//
// - For words, the word is treated as an integer.
class ASTFnDefn : public AST {
  std::string m_name;
  // These should be names
  std::vector<std::unique_ptr<ASTExpr>> m_args;
  std::unique_ptr<ASTStatement> m_block;
};

// EXPRESSIONS
// Variable declarations.
class ASTAuto : public ASTExpr {};
class ASTExtern : public ASTExpr {};

// This is a load for an auto/extern variable
// These should also work for globals.
class ASTVariableExpr : public ASTExpr {};

// TODO: add the binops from the grammar
// Perhaps move this closer to the parser.
// Or just use a Token literal/integer.
enum class Binop {

};

// I think it's probably fine to just switch internally on the operation.
// TODO: handle this later.
// --> assignment can be part of this, as with augmented assignment.
// it just needs to be handled internally
// -> see kaleidoscope pt 7.
class ASTBinop : public ASTExpr {};

// Pre/postinc -> perhaps these may be best handled as separate AST nodes...
class ASTUnaryop : public ASTExpr {};
// This is also a load, but has to getElementPtr due to it possibly having
// an offset.
//
// => figure out how exactly this should happen/whether it should be
// differentiated from regular unary op.
//
// At least one of these two needs to be an identifier.
// Since X[Y] = Y[X] per the language semantics, some amount of lookup in the
// symbol table has to be done.
//
// Whichever is the array has to be the base pointer to getElementPtr.
class ASTWordDeref : public ASTExpr {
  std::unique_ptr<ASTExpr> m_rhs, m_lhs;
};
class ASTStringDeref : public ASTExpr {
  std::unique_ptr<ASTExpr> m_rhs, m_lhs;
};

// Enum for Increment/Decrement
// This may instead get expanded into types if it gets annoying to read nesting.

// At most, there can only be 4 unique classes to capture all permutations of
// Pre/Post Inc/Dec, so this might be wiser.
enum class IncrementType {
  Increment,
  Decrement,
};

// This could have another enumeration for Pre/Post to get it down to one class,
// but I think it's easier to reason about using the class type itself.
class ASTPreIncDec : public ASTExpr {
  IncrementType m_inc_type;
  std::unique_ptr<ASTExpr> m_variable;
};

class ASTPostIncDec : public ASTExpr {
  IncrementType m_inc_type;
  std::unique_ptr<ASTExpr> m_variable;
};

// This is going to need some care, see implementation_notes.txt
// -> some of the stdlib needs to be implemented as pseudofunctions
// -> and this needs to load hidden information about the number of arguments
//    passed into the function (+ a base pointer).
class ASTFnCall : public ASTExpr {
  std::string m_fn_name;
  // At codegen time, inject the first two arguments as:
  // arg1 -> m_args.len();
  // arg2 -> the llvm::Argument* of the first of m_args.
  // NOTE: the function declaration must also have the same first two arguments
  std::vector<std::unique_ptr<ASTExpr>> m_args;
};

// NOTE: all arithmetic is signed, but like in B, numbers are just words.
class ASTNumber : public ASTExpr {
  size_t m_val;
};

// TODO: look into how to use llvm's builder api to implement a data section
// + string pointers.
class ASTStringConst : public ASTExpr {
  std::string m_value;
};
// This is for holding input/output operands.
class ASTTwitOps : public ASTExpr {
  std::unique_ptr<ASTExpr> m_constraint, m_identifier;
};

// STATEMENTS (var declarations, control flow, etc).

// This is for variable initialization -> i.e. alloca
// i.e. this should be the second node that follows after an ASTAuto/ASTExtern.
// TODO: Figure out a clearer name, maybe VarDecl.
// TODO: Determine whether it's helpful to differentiate Arrays from words.
class ASTVariableStatement : public ASTStatement {
  std::string m_name;
};

class ASTGoto : public ASTStatement {};
class ASTLabel : public ASTStatement {};

// NOTE: retval should be nullptr if it's a void function.

// NOTE TWICE: figure out a clever way to propagate the return type of the
// function There are only two types in Eh; it shouldn't be too dificult to
// infer the type of the function.
class ASTReturn : public ASTStatement {
  std::unique_ptr<ASTExpr> m_retval;
};
class ASTIf : public ASTStatement {
  std::unique_ptr<ASTExpr> m_cond;
  std::unique_ptr<ASTStatement> m_then, m_else;
};

class ASTFor : public ASTStatement {
  // Per the grammar, these are Expressions
  std::unique_ptr<ASTExpr> m_start, m_end, m_step;
  // And the body is a block of 0...n statements.
  std::unique_ptr<ASTStatement> m_body;
};
class ASTWhile : public ASTStatement {
  std::unique_ptr<ASTExpr> m_cond;
  std::unique_ptr<ASTStatement> m_body;
};
class ASTRepeat : public ASTStatement {
  std::unique_ptr<ASTStatement> m_body;
};

// TODO: think about how this should actually be implemented
// and how it's parsed.
// Should probably be:
// m_test
// std::vector<std::unique_ptr<ASTExpr>> m_cases;
// A Select case should probably be its own node.

// Llvm has a SwitchInst::addCase( OnVal, BasicBlock ) for constant expressions
// -> look at this further for ideas for how this should be handled.
// -> Eh has very specific semantics about its Select statements/ranges.
//  -> It may be easier to instead treat it completely like syntax sugar for an
//  if-else block, since the semantics of select statements are quite specific.
class ASTWordSelect : public ASTStatement {
  std::unique_ptr<ASTExpr> m_select;
  std::vector<ASTStatement> m_cases;
};

// The relational ops can probably just be tokens -> switch accordingly.
// --> again, consider desugaring to an if-else block, because select semantics
// don't really jive with a jump table.
class ASTWordCase : public ASTStatement {
  // TODO: this should probably actually be a vector ->
  // The grammar permits fallthrough case-matching by default.
  std::unique_ptr<ASTExpr> m_min, m_max;
  // This can probably be handled properly in parsing.
  // -> this is probably a good candidate for shared_ptr
  std::unique_ptr<ASTStatement> m_block;
};

class ASTStringSelect : public ASTStatement {
  std::unique_ptr<ASTExpr> m_select;
  std::vector<ASTStatement> m_cases;
};

class ASTStringCase : public ASTStatement {
  std::unique_ptr<ASTExpr> m_cmp;
  // Per above: this can probably be handled properly in parsing.
  // -> this is probably a good candidate for shared_ptr
  std::unique_ptr<ASTStatement> m_block;
};

class ASTTwit : public ASTStatement {
  // This is expected to be a string-constant (literal)
  // If not, I've done something wrong because the grammar should prevent
  // anything else.
  std::unique_ptr<ASTExpr> m_asm_template;
  // Similarly, m_out_ops and m_in_ops have to be holding type ASTTwitOps,
  // m_clob_regs has to be holding type string-literal (constant).
  std::vector<std::unique_ptr<ASTExpr>> m_out_ops, m_in_ops, m_clob_regs;
};

class ASTStatementList : public ASTStatement {
  std::vector<std::unique_ptr<ASTStatement>> m_statements;
};
