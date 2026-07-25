#pragma once
#include "ast_types.hpp"
// This holds most of the llvm-specific forward declarations.
#include "llvm_codegen_ctx.hpp"
#include "ops.hpp"
#include <memory>
#include <string>
#include <vector>

// NOTE: consider adding move-constructors that take in strings by value.
// A lot of this might result in unnecessary copying.

// Forward declare LLVM values, everythings going into
// ast.cpp and ast_llvm.cpp

static constexpr auto FFI_PREFIX = "c_";
static constexpr auto FFI_PREFIX_LEN =
    std::char_traits<const char>::length(FFI_PREFIX);

// TODO: move the comment yapping to ast.cpp so that the header is easier to
// read;

// TODO: until the implementation is known to be correct and can compile
// a correctly written eh_program, the codegen should
// explicitly assert invariants littered through these class definitions.
// Most errors -should- be correctly caught during parsing,
// and if this is demonstrated to be true, then the assertions can be removed.

// NOTE: for codegen -> if storing token literals (likely a good idea for
// binops/relational ops) Include "parser.hpp"
// After bison generates the parser, the token-integer mappings will be
// generated and accessible.

class AST {
  // NOTE: this has to be initialized in the constructor.
  ASTType m_ast_type;

public:
  AST() = delete;
  // super has to be initialized with the type.
  AST(ASTType ast_type) : m_ast_type{ast_type} {}
  virtual ~AST() {}

  auto type() const & -> const ASTType & { return m_ast_type; }
  // TODO: llvm codegen stuff.
  // This could be done by visitor, but since this is exclusively for codegen,
  // I think it suffices to have a concrete interface method for codegen.
  // If it at some point becomes desirable to have an Eh interpreter,
  //  refactor this AST to the visitor pattern or add an evaluate virtual
  //  method.
  // - (I'm lukewarm on visitors as a pattern; I think it's perfectly cromulent
  //    to do it procedurally by methods and functions);
  virtual void print_node(size_t depth) = 0;
};

// (Basically anything that's an rvalue is an expr).
class ASTExpr : public AST {
  // These are just pass-through up the inheritance hierarchy.
  // Is it difficult to just call AST{} in all concrete classes? No.
  // Do I want to have to think about it? Also no.
public:
  ASTExpr() = delete;
  ASTExpr(ASTType ast_type) : AST{ast_type} {};

  // LLVMExprCodegen is a tuple-struct holding LLVMValue* and ExprKind
  virtual LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) = 0;
};

// (Control flow, declarations -- things that can create or lead to an lvalue,
// basically).
class ASTStatement : public AST {
public:
  ASTStatement() = delete;
  ASTStatement(ASTType ast_type) : AST{ast_type} {};
  virtual LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) = 0;
};

// GLOBAL:
// --> Top level "eh-program" nodes.
// Function prototypes/defns.
//
//
// FUNCTION DEFINITIONS:
// NOTE: this needs to insert (at most) two hidden parameters (see below and in
// notes) arg1: the the number of arguments passed to this function
//
// arg2: the
// address of the first argument passed by the caller to this function.
// (in a nutshell, some sort of notion of argc/argv)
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
// - When performing codegen, assume the function does not return
//    - (use a flag to track whether it does or not)
//    - If it doesn't, then return "undefined"
class ASTFnDefn : public ASTStatement {
  std::string m_name;
  std::vector<std::string> m_args;
  std::unique_ptr<ASTStatement> m_block;

  // Same comment as above - these two AST nodes need to agree on the ffi
  // mechanisms.
  // At codegen time, inject the first two arguments as: arg1 ->
  // m_args.len();  ** call this .Nargs() arg2 -> the llvm::Argument* of the
  // first of m_args. ** call this .Arg
  //
  // NOTE TWICE: at the moment the idea for libc linking is to enforce an
  //             external syntactical convention e.g. c_printf c_malloc, etc.
  //             or: ffi_printf ffi_malloc, etc.
  //             ->further noodling is required -- (i.e. expect to have to
  //             change).
  //             -> I think since all ffi is easiest to do through libc,
  //                a c_prefix is easiest.
  //
  //
  //             ** I think at this time that's the easiest way to recognize and
  //             deal with foreign functions.
  //             ** On a foreign function -> don't inject .Nargs and .Arg()
  //
  // NOTE THRICE: Mangle .Arg(n) during lexing to be .Arg[n] (or just return an
  //              ASTWordDeref)
  //
  // NOTE QUATORCE: c_prefixed functions -written- in Eh are called with
  // C's calling conventions (except the variadic argument thing),
  // can be linked with C -> which means this can then do ffi with
  // other languages (albeit it'll be very difficult).
  //
  //
  // I think it suffices to just mention: when exposing eh code to be called in
  // c, - you must respect c's calling conventions and send the exact number of
  // args -
  bool m_ffi = false;

public:
  ASTFnDefn(const std::string &name, std::vector<std::string> args,
            std::unique_ptr<ASTStatement> block)
      : ASTStatement{ASTType::ASTFnDefn}, m_name{name}, m_args{std::move(args)},
        m_block{std::move(block)} {

    if (m_name.size() < FFI_PREFIX_LEN) {
      return;
    }
    // NOTE: if moving to C++ 20, this can call std::starts_with()
    // (But this is probably how starts_with() is implemented in the stdlib
    // anyway,
    //   so this is fine--at most it's going to be a single 4-byte comparison)
    m_ffi = m_name.rfind(FFI_PREFIX, 0) == 0;
  }

  explicit ASTFnDefn(const std::string &&name, std::vector<std::string> args,
                     std::unique_ptr<ASTStatement> block)
      : ASTStatement{ASTType::ASTFnDefn}, m_name{std::move(name)},
        m_args{std::move(args)}, m_block{std::move(block)} {

    if (m_name.size() < FFI_PREFIX_LEN) {
      return;
    }
    m_ffi = m_name.rfind(FFI_PREFIX, 0) == 0;
  }

  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  auto is_ffi() const & -> const bool & { return m_ffi; }
  virtual void print_node(size_t depth) override;
};

// VARIABLES:
// These are for External declarations
// - Since they are a compile-time declaration, these should be considered
// statements.
class ASTGlobalNumber : public ASTStatement {
  // Identifier
  std::string m_name;
  // This can either be ASTNumber or ASTVariableExpr
  // Anything else is an error.
  std::unique_ptr<ASTExpr> m_initial_value;

public:
  ASTGlobalNumber(const std::string &name, std::unique_ptr<ASTExpr> init)
      : ASTStatement{ASTType::ASTGlobalNumber}, m_name{name},
        m_initial_value{std::move(init)} {}

  explicit ASTGlobalNumber(const std::string &&name,
                           std::unique_ptr<ASTExpr> init)
      : ASTStatement{ASTType::ASTGlobalNumber}, m_name{std::move(name)},
        m_initial_value{std::move(init)} {}

  auto name() const & -> const std::string & { return m_name; }

  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

class ASTGlobalIdentifier : public ASTExpr {
  std::string m_name;

public:
  ASTGlobalIdentifier(const std::string &name)
      : ASTExpr{ASTType::ASTGlobalArray}, m_name{name} {}

  // This has to lookup in the external and function tables to find the correct
  // value.
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
};

class ASTGlobalArray : public ASTStatement {
  std::string m_name;
  // The size is going to be the greater of:
  // m_initial_values.size() or m_size;
  // m_size has to be updated accordingly.
  size_t m_size;
  std::vector<std::unique_ptr<ASTExpr>> m_initial_values;
  // During codegen, this must allocate according to m_size
  // Initial values can then be emplaced.
public:
  ASTGlobalArray(const std::string &name, size_t size,
                 std::vector<std::unique_ptr<ASTExpr>> initial_values)
      : ASTStatement{ASTType::ASTGlobalArray}, m_name{name}, m_size{size},
        m_initial_values{std::move(initial_values)} {}

  explicit ASTGlobalArray(const std::string &&name, size_t size,
                          std::vector<std::unique_ptr<ASTExpr>> initial_values)
      : ASTStatement{ASTType::ASTGlobalArray}, m_name{std::move(name)},
        m_size{size}, m_initial_values{std::move(initial_values)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
  void add_value(std::unique_ptr<ASTExpr> value) {
    m_initial_values.push_back(std::move(value));
  }
  virtual void print_node(size_t depth) override;
};

class ASTGlobalString : public ASTStatement {
  std::string m_name;
  size_t m_size;
  // NOTE: this -has- to be a string-constant.
  // Otherwise, there is an error.
  std::unique_ptr<ASTExpr> m_initial_string;

public:
  ASTGlobalString(const std::string &name, size_t size,
                  std::unique_ptr<ASTExpr> initial_string)
      : ASTStatement{ASTType::ASTGlobalString}, m_name{name}, m_size{size},
        m_initial_string{std::move(initial_string)} {}

  explicit ASTGlobalString(const std::string &&name, size_t size,
                           std::unique_ptr<ASTExpr> initial_string)
      : ASTStatement{ASTType::ASTGlobalString}, m_name{std::move(name)},
        m_size{size}, m_initial_string{std::move(initial_string)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
  virtual void print_node(size_t depth) override;
};

// The only use for this class (as of this moment)
// is to handle arbitrarily nested initialization lists in the global scope.
// A global array can be: A[] 1, 2, [a, b, c], [x, "hello"], 3...
// (And this is legal since words = numbers = pointers)
class ASTExprList : public ASTExpr {
  std::vector<std::unique_ptr<ASTExpr>> m_exprs;

public:
  ASTExprList(std::vector<std::unique_ptr<ASTExpr>> exprs)
      : ASTExpr(ASTType::ASTExprList), m_exprs{std::move(exprs)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;

  void add_expr(std::unique_ptr<ASTExpr> expr) {
    m_exprs.push_back(std::move(expr));
  }
  virtual void print_node(size_t depth) override;
};

// This is a load for an auto/extern variable
// These should also work for globals.
// *** NTS, TRACK POINTERS WHEN PARSING
//     ** Use additional tables.
//     ** It's going to be much trickier if this information is
//        stored in the AST.
class ASTVariableExpr : public ASTExpr {
  std::string m_name;

public:
  ASTVariableExpr(const std::string &name)
      : ASTExpr{ASTType::ASTVariableExpr}, m_name{name} {}

  explicit ASTVariableExpr(const std::string &&name)
      : ASTExpr{ASTType::ASTVariableExpr}, m_name{std::move(name)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  virtual void print_node(size_t depth) override;
};

// I think it's probably fine to just switch internally on the operation.
// TODO: handle this later.
// --> assignment can be part of this, as with augmented assignment.
// it just needs to be handled internally
// -> see kaleidoscope pt 7.
// -> NOTE** when parsing is fully implemented, identifier information
//    from auto/extern decls need to be tracked.
//
//    - Check whether they're identifiers (this is baked into the
//    classes)
//    - If both lhs and rhs are pointers (arr/str, arr/str), this is UB.
//    - If one is an array pointer, the other is assumed to evaluate to a
//    number.
//    - If it's addition/subtraction, the non word pointer has to
//      be corrected (i.e. multiplied by the word size).
//    - The easiest thing to do here (since I'm not handwriting the asm)
//      is to inject an ASTBinop (mul) into the rhs, call its codegen()
//      and -then- do the addition codegen.
//    - LLVM -should- be able to recognize this pattern when it lowers
//      down (and then further optimized)
//    - If this were done by hand, this would amount to:
//        -> move lhs into rax
//        -> add rax ( rhs evaluated value ) * word_size
//        -> ...
//      -> Or with more knowledge (look ahead into the tree)
//        -> move [lhs + rhs * word_size] into rax.
//    - String pointers are byte-reference, so there's no pointer arithmetics.
//
class ASTBinop : public ASTExpr {
  Binop m_op;
  std::unique_ptr<ASTExpr> m_lhs, m_rhs;

public:
  ASTBinop(Binop op, std::unique_ptr<ASTExpr> lhs, std::unique_ptr<ASTExpr> rhs)
      : ASTExpr{ASTType::ASTBinop}, m_op{op}, m_lhs{std::move(lhs)},
        m_rhs{std::move(rhs)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  auto op() const & -> const Binop & { return m_op; }
  virtual void print_node(size_t depth) override;
};

// Pre/postinc -> perhaps these may be best handled as separate AST nodes...
class ASTUnaryop : public ASTExpr {
  Unop m_op;
  std::unique_ptr<ASTExpr> m_expr;

public:
  ASTUnaryop(Unop op, std::unique_ptr<ASTExpr> expr)
      : ASTExpr{ASTType::ASTUnaryop}, m_op{op}, m_expr{std::move(expr)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  auto op() const & -> const Unop & { return m_op; }
  virtual void print_node(size_t depth) override;
};

// NOTE TO SELF: remember to retain tables during codegen.
// Some level of type interrogation can be done over m_lhs, m_rhs
// --i.e. find which of the two is an array identifier.
// -- 1[a] = a[1]
// -- 1[8][a] is *((1 + 8) + a) which is a semantic error.
// -- a[1][8] is *((a + 1) + 8) which is defined.
// -- double-check the ast to make sure this is true.
// -- ONE of these has to be treated as the absolute pointer.
// -- An identifier can be looked up.
// -- A word-dereference is also a likely absolute ptr.
// -- If it's ambiguous, pick the lhs.
//
class ASTWordDeref : public ASTExpr {
  std::unique_ptr<ASTExpr> m_lhs, m_rhs;

public:
  ASTWordDeref(std::unique_ptr<ASTExpr> lhs, std::unique_ptr<ASTExpr> rhs)
      : ASTExpr{ASTType::ASTWordDeref}, m_lhs{std::move(lhs)},
        m_rhs{std::move(rhs)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  LLVMValue *address(LlvmCodegenCtx &llc_ctx);
  virtual void print_node(size_t depth) override;
};

// This does not have the commutativity semantics of a Word Deref
// and machines are byte-addressable.
// -since- most of all machines -are- byte addressable,
// this doesn't actually need to do any pointer arithmetic.
// And so it -could- be commutative.
//
// -- I'm not sure how strict I should be with semantic evaluation here
//  --> The language specifically states the responsibility falls upon the
//      programmer to write correct programs (see. section on assignments).
//
// -- One of these can be assumed to resolve to a pointer address during codegen
//    (Unless the programmer has made a boo-boo)
//    I think it's probably fine to just implement the codegen on those
//    assumptions and let it be a thing that programmers can abuse for
//    byte-access.
class ASTStringDeref : public ASTExpr {
  std::unique_ptr<ASTExpr> m_lhs, m_rhs;

public:
  ASTStringDeref(std::unique_ptr<ASTExpr> lhs, std::unique_ptr<ASTExpr> rhs)
      : ASTExpr{ASTType::ASTStringDeref}, m_lhs{std::move(lhs)},
        m_rhs{std::move(rhs)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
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

public:
  ASTPreIncDec(IncrementType inc_type, std::unique_ptr<ASTExpr> var)
      : ASTExpr{ASTType::ASTPreIncDec}, m_inc_type{inc_type},
        m_variable{std::move(var)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  auto inc_type() const & -> const IncrementType & { return m_inc_type; }
  virtual void print_node(size_t depth) override;
};

class ASTPostIncDec : public ASTExpr {
  IncrementType m_inc_type;
  std::unique_ptr<ASTExpr> m_variable;

public:
  ASTPostIncDec(IncrementType inc_type, std::unique_ptr<ASTExpr> var)
      : ASTExpr{ASTType::ASTPostIncDec}, m_inc_type{inc_type},
        m_variable{std::move(var)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  auto inc_type() const & -> const IncrementType & { return m_inc_type; }
  virtual void print_node(size_t depth) override;
};

// This is going to need some care, see implementation_notes.txt
// -> some of the stdlib needs to be implemented as pseudofunctions
// -> and this needs to load hidden information about the number of arguments
//    passed into the function (+ a base pointer).
class ASTFnCall : public ASTExpr {
  std::unique_ptr<ASTExpr> m_lvalue;
  // NOTE: at codetime, m_args gets desugared into
  // argc/argv-like semantics to handle arbitrary amounts of arguments to a
  // function.
  //
  // It's easiest to just treat every function as (?)
  // and not enforce a particular maximum potential arity for
  // functions(). The working mechanism idea is the same regardless.
  std::vector<std::unique_ptr<ASTExpr>> m_args;

public:
  ASTFnCall(std::unique_ptr<ASTExpr> lvalue,
            std::vector<std::unique_ptr<ASTExpr>> args)
      : ASTExpr{ASTType::ASTFnCall}, m_lvalue{std::move(lvalue)},
        m_args{std::move(args)} {}

  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  void add_arg(std::unique_ptr<ASTExpr> arg) {
    m_args.push_back(std::move(arg));
  }
  virtual void print_node(size_t depth) override;
};

// NOTE: all arithmetic is signed, but like in B, numbers are just words.
class ASTNumber : public ASTExpr {
  size_t m_val;

public:
  ASTNumber(size_t val) : ASTExpr{ASTType::ASTNumber}, m_val{val} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  auto value() const & -> const size_t & { return m_val; }
  auto value() & -> size_t & { return m_val; }
  auto s_value() -> std::ptrdiff_t {
    return static_cast<std::ptrdiff_t>(m_val);
  }
  virtual void print_node(size_t depth) override;
};

class ASTByte : public ASTExpr {
  uint8_t m_byte;

public:
  ASTByte(uint8_t byte) : ASTExpr{ASTType::ASTByte}, m_byte{byte} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  auto value() const & -> const uint8_t & { return m_byte; }
  virtual void print_node(size_t depth) override;
};

// TODO: look into how to use llvm's builder api to implement a data section
// + string pointers.
// TODO TWICE: Perhaps this should instead store size_t, and behave like a
// number. Since this is, in-effect, supposed to be pointing to the data
// section.
// -- This will need to be looked into.
// -- I'm not 100% sure if this should actually exist in the AST.
// -- Perhaps it should be ripped out during parsing and stored elsewhere.
class ASTStringConst : public ASTExpr {
  std::string m_value;

public:
  ASTStringConst(const std::string &val)
      : ASTExpr{ASTType::ASTStringConst}, m_value{val} {}

  explicit ASTStringConst(const std::string &&val)
      : ASTExpr{ASTType::ASTStringConst}, m_value{std::move(val)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  auto value() const & -> const std::string & { return m_value; }
  virtual void print_node(size_t depth) override;
};
// This is for holding input/output operands.
class ASTTwitOp : public ASTExpr {
  // m_constraint is expected to be of type ASTStringConst
  // m_identifier is expected to be a VariableExpr.
  std::unique_ptr<ASTExpr> m_constraint, m_identifier;

public:
  ASTTwitOp(std::unique_ptr<ASTExpr> constraint,
            std::unique_ptr<ASTExpr> identifier)
      : ASTExpr{ASTType::ASTTwitOp}, m_constraint{std::move(constraint)},
        m_identifier{std::move(identifier)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

class ASTTernary : public ASTExpr {
  std::unique_ptr<ASTExpr> m_test, m_then, m_else;

public:
  ASTTernary(std::unique_ptr<ASTExpr> test_expr,
             std::unique_ptr<ASTExpr> then_expr,
             std::unique_ptr<ASTExpr> else_expr)
      : ASTExpr{ASTType::ASTTernary}, m_test{std::move(test_expr)},
        m_then{std::move(then_expr)}, m_else{std::move(else_expr)} {}
  LLVMExprCodegen codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

// STATEMENTS (var declarations, control flow, etc).

// NOTE: the semantics of Auto/Extern is such that they are expected to exist
// at the top of a function declaration, and -only- there.
// This is -technically- out of pure limitation, and no longer a genuine
// problem that the language semantics need to solve.
//   - TODO: figure out whether this -should- be enforced to be as faithful as
//     possible, or whether to adopt -some- modern sensibilities
//   - If it is decided to expose a toggle for historical/modern,
//     string escapes and comments should also be brought up to match C.
//
//   - This can be enforced in parsing.
//
//   - FURTHER NOTE: The type information:
//     Array/Scalar/String should be tracked during parsing.
//     --> arrays index and dereference by word.
//     --> strings index and dereference by byte.
//     --> this presents a problem -only- for arrays.
class ASTAuto : public ASTStatement {
  // These can be ASTScalarVariable, ASTArray, ASTString.
  std::vector<std::unique_ptr<ASTStatement>> m_names;

public:
  ASTAuto(std::vector<std::unique_ptr<ASTStatement>> names)
      : ASTStatement{ASTType::ASTAuto}, m_names{std::move(names)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;

  void add_autovar(std::unique_ptr<ASTStatement> var) {
    m_names.push_back(std::move(var));
  }
  virtual void print_node(size_t depth) override;
};

// The semantics of this in this implementation are going to be a little
// murky. Extern was for externalizing global-scope identifiers in a single
// program. I assume the manifests/include macros were how code could
// be repurposed instead of the whole modern "relocatable, linkable code"
// thing.
//
// Since this implementation is using cc to link,
// the plan is to instead extend this to allow linking code together.
//
// Any global identifier visible within the module has to exist before
// an extern can refer to it per the original specification.
//
// Anything which does not exist within the global scope local to the
// program being compiled can, most likely, be assumed to be a function
// --and will be compiled as such.
//
// Any extern used before its declaration will therefore result in a linking
// error.
class ASTExtern : public ASTStatement {
  // NOTE: I'm not sure if this should/needs to be ASTExternVar (statement)?
  // It's a symbol-table lookup anyway, for the most part,
  // but it diverges slightly from the general expectation.
  //  -- If it becomes a headache to have to think about,
  //     just make ASTVariableExpr.
  std::vector<std::string> m_names;

public:
  ASTExtern(std::vector<std::string> names)
      : ASTStatement{ASTType::ASTExtern}, m_names{std::move(names)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

// This is for variable initialization -> i.e. alloca
// -> *but only for non-pointer variables
class ASTScalarVariable : public ASTStatement {
  std::string m_name;

public:
  ASTScalarVariable(const std::string &name)
      : ASTStatement{ASTType::ASTScalarVariable}, m_name{name} {}
  explicit ASTScalarVariable(const std::string &&name)
      : ASTStatement{ASTType::ASTScalarVariable}, m_name{std::move(name)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;

  auto name() const & -> const std::string & { return m_name; }
  virtual void print_node(size_t depth) override;
};

// These are for AutoVars only
// External (global) variables are handled differently.
//
// The codegen for these returns a pointer to the first element
// --to be stored in the symbol table.
class ASTArrayVariable : public ASTStatement {
  std::string m_name;
  size_t m_size;

public:
  ASTArrayVariable(const std::string &name, size_t size)
      : ASTStatement{ASTType::ASTArrayVariable}, m_name{name}, m_size{size} {}

  explicit ASTArrayVariable(const std::string &&name, size_t size)
      : ASTStatement{ASTType::ASTArrayVariable}, m_name{std::move(name)},
        m_size{size} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
  virtual void print_node(size_t depth) override;
};

class ASTStringVariable : public ASTStatement {
  std::string m_name;
  size_t m_size;

public:
  ASTStringVariable(const std::string &name, size_t size)
      : ASTStatement{ASTType::ASTStringVariable}, m_name{name}, m_size{size} {}

  explicit ASTStringVariable(const std::string &&name, size_t size)
      : ASTStatement{ASTType::ASTStringVariable}, m_name{std::move(name)},
        m_size{size} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
  virtual void print_node(size_t depth) override;
};

class ASTGoto : public ASTStatement {
  std::string m_label;
  // Codegen should create a branch/jump (CreateBr)
  // And said branch should be to BasicBlockValues[m_label];
public:
  ASTGoto(const std::string &label)
      : ASTStatement{ASTType::ASTGoto}, m_label{label} {}
  explicit ASTGoto(const std::string &&label)
      : ASTStatement{ASTType::ASTGoto}, m_label{std::move(label)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  auto label() const & -> const std::string & { return m_label; }
  virtual void print_node(size_t depth) override;
};
class ASTLabel : public ASTStatement {
  std::string m_name;
  std::unique_ptr<ASTStatement> m_block;

public:
  ASTLabel(const std::string &name, std::unique_ptr<ASTStatement> block)
      : ASTStatement{ASTType::ASTLabel}, m_name{name},
        m_block{std::move(block)} {}
  explicit ASTLabel(const std::string &&name,
                    std::unique_ptr<ASTStatement> block)
      : ASTStatement{ASTType::ASTLabel}, m_name{std::move(name)},
        m_block{std::move(block)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  virtual void print_node(size_t depth) override;
};

// NOTE: retval should probably return nullptr (0) if it's a void function.

// NOTE TWICE: figure out a clever way to propagate the return type of the
// function There are only two types in Eh; it shouldn't be too dificult to
// infer the type of the function.
class ASTReturn : public ASTStatement {
  std::unique_ptr<ASTExpr> m_retval;

public:
  ASTReturn(std::unique_ptr<ASTExpr> retval)
      : ASTStatement{ASTType::ASTReturn}, m_retval{std::move(retval)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

class ASTIf : public ASTStatement {
  std::unique_ptr<ASTExpr> m_cond;
  std::unique_ptr<ASTStatement> m_then, m_else;

public:
  ASTIf(std::unique_ptr<ASTExpr> cond, std::unique_ptr<ASTStatement> then_block,
        std::unique_ptr<ASTStatement> else_block)
      : ASTStatement{ASTType::ASTIf}, m_cond{std::move(cond)},
        m_then{std::move(then_block)}, m_else{std::move(else_block)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

class ASTFor : public ASTStatement {
  // Per the grammar, these are Expressions
  std::unique_ptr<ASTExpr> m_start, m_test, m_step;
  // And the body is a block of 0...n statements.
  std::unique_ptr<ASTStatement> m_body;

public:
  ASTFor(std::unique_ptr<ASTExpr> start, std::unique_ptr<ASTExpr> test,
         std::unique_ptr<ASTExpr> step, std::unique_ptr<ASTStatement> body)
      : ASTStatement{ASTType::ASTFor}, m_start{std::move(start)},
        m_test{std::move(test)}, m_step{std::move(step)},
        m_body{std::move(body)}

  {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};
class ASTWhile : public ASTStatement {
  std::unique_ptr<ASTExpr> m_cond;
  std::unique_ptr<ASTStatement> m_body;

public:
  ASTWhile(std::unique_ptr<ASTExpr> cond, std::unique_ptr<ASTStatement> body)
      : ASTStatement{ASTType::ASTWhile}, m_cond{std::move(cond)},
        m_body{std::move(body)} {};
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

class ASTRepeat : public ASTStatement {
  std::unique_ptr<ASTStatement> m_body;

public:
  ASTRepeat(std::unique_ptr<ASTStatement> body)
      : ASTStatement{ASTType::ASTRepeat}, m_body{std::move(body)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

enum class LoopControl { Break, Continue };

class ASTLoopControl : public ASTStatement {
  LoopControl m_control;

public:
  ASTLoopControl(LoopControl control)
      : ASTStatement{ASTType::ASTLoopControl}, m_control{control} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  auto control_type() const & -> const LoopControl & { return m_control; }
  virtual void print_node(size_t depth) override;
};

class ASTDefaultCase : public ASTStatement {
  std::unique_ptr<ASTStatement> m_block;

public:
  ASTDefaultCase(std::unique_ptr<ASTStatement> block)
      : ASTStatement{ASTType::ASTDefaultCase}, m_block{std::move(block)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;

  auto consume_block() -> std::unique_ptr<ASTStatement> {
    auto block = std::move(m_block);
    m_block = nullptr;
    return block;
  }
  virtual void print_node(size_t depth) override;
};

// TODO: think about how this should actually be implemented
// and how it's parsed.
// Should probably be:
// m_test
// std::vector<std::unique_ptr<ASTExpr>> m_cases;
// A Select case should probably be its own node.

// Llvm has a SwitchInst::addCase( OnVal, BasicBlock ) for constant
// expressions
// -> look at this further for ideas for how this should be handled.
// -> Eh has very specific semantics about its Select statements/ranges.
//  -> It may be easier to instead treat it completely like syntax sugar for
//  an if-else block, since the semantics of select statements are quite
//  specific.
//
//
//  I think this should probably lower into an if-else block over ranges.
//  ==> With the ASTType, some type interrogation can actually be done
//  in this compiler before passing over to llvm.
//  By the grammar, the cases -do- have to be constant ranges
//
//  ==> llvm probably has this baked into its optimizer though.
//
//  ==> Likely best to lower this into an ASTIf construct.
//  ==> Case 0 -> (if_cond, then_statement)
//      Case 1 -> else (if_cond, then_statement)
//      case 2 -> else (if_cond, then_statement)
//      .. and so on.
//      default: final else block.
//
//  ==> Traverse the vector in reverse to create an ASTIf tree bottom-up,
//      then just call the root's codegen method.
class ASTWordSelect : public ASTStatement {
  std::unique_ptr<ASTExpr> m_select;
  // These are expected to be ASTWordCase
  std::vector<std::unique_ptr<ASTStatement>> m_cases;

public:
  ASTWordSelect(std::unique_ptr<ASTExpr> select,
                std::vector<std::unique_ptr<ASTStatement>> cases)
      : ASTStatement{ASTType::ASTWordSelect}, m_select{std::move(select)},
        m_cases{std::move(cases)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

// The relational ops can probably just be tokens -> switch accordingly.
// --> again, consider desugaring to an if-else block, because select
// semantics don't really jive with a jump table.
class ASTWordCase : public ASTStatement {

  std::vector<std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>>
      m_cmps;
  std::unique_ptr<ASTStatement> m_block;
  bool m_holds_default = false;

public:
  ASTWordCase(std::unique_ptr<ASTExpr> min, std::unique_ptr<ASTExpr> max)
      : ASTStatement{ASTType::ASTWordCase}, m_cmps{}, m_holds_default{false} {
    m_cmps.emplace_back(std::move(min), std::move(max));
  }
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;

  // This consumes an ASTDefault and takes its statement block
  explicit ASTWordCase(ASTDefaultCase d_case)
      : ASTStatement{ASTType::ASTStringCase}, m_cmps{},
        m_block{std::move(d_case.consume_block())}, m_holds_default{true} {}

  // Like with String cases, this constructor is probably only
  // useful for creating test-cases. Per the parsing algorithm as written thus
  // far this really doesn't make a lot of sense.
  explicit ASTWordCase(
      std::vector<std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>>
          cmps,
      std::unique_ptr<ASTStatement> statement)
      : ASTStatement{ASTType::ASTWordCase}, m_cmps{std::move(cmps)},
        m_block{std::move(statement)}, m_holds_default{false} {}

  void
  add_case(std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>> cmp) {
    m_cmps.push_back(std::move(cmp));
  }

  void add_case(std::unique_ptr<ASTExpr> min, std::unique_ptr<ASTExpr> max) {
    m_cmps.push_back(
        std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>{
            std::move(min), std::move(max)});
  }

  auto cmps() const & -> const
      std::vector<std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>>
          & {
    return m_cmps;
  }
  auto holds_default() const & -> const bool & { return m_holds_default; }
  auto holds_default() & -> bool & { return m_holds_default; }
  virtual void print_node(size_t depth) override;
};

// Since the cases here -have- to be constant strings,
// A fair amount of this can -probably- be done at compile time.
// - The m_cmp(s) per case are string-constants per the grammar
//
// - If an additional string symbol table is maintained during
//   parsing/codegen, this can be lowered into a single number (boolean)
//   before llvm.
//
// - Mayhaps this should be left to llvm though.
//
// - The alternatives:
//   ==> manual llvm ir routine (load i8, ICmpEq, etc)
//   ==> call into libc strcmp()
//   --- strncmp is obviously preferable
//   --- strive to swap to that implementation
//       (i.e. additional stringval symbol
//        table).
class ASTStringSelect : public ASTStatement {
  std::unique_ptr<ASTExpr> m_select;
  std::vector<std::unique_ptr<ASTStatement>> m_cases;

public:
  ASTStringSelect(std::unique_ptr<ASTExpr> select,
                  std::vector<std::unique_ptr<ASTStatement>> cases)
      : ASTStatement{ASTType::ASTStringSelect}, m_select{std::move(select)},
        m_cases{std::move(cases)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

class ASTStringCase : public ASTStatement {
  std::vector<std::unique_ptr<ASTExpr>> m_cmps;
  std::unique_ptr<ASTStatement> m_block;
  bool m_holds_default = false;

public:
  // This constructor takes in a -single- case-statement pair and creates a
  // vector of comparisons.
  // Further cases can be added for fallthrough cases.
  ASTStringCase(std::unique_ptr<ASTExpr> cmp,
                std::unique_ptr<ASTStatement> block)
      : ASTStatement{ASTType::ASTStringCase}, m_cmps{},
        m_block{std::move(block)} {
    m_cmps.push_back(std::move(cmp));
  }

  // This consumes an ASTDefault and takes its statement block
  explicit ASTStringCase(ASTDefaultCase d_case)
      : ASTStatement{ASTType::ASTStringCase}, m_cmps{},
        m_block{std::move(d_case.consume_block())}, m_holds_default{true} {}

  // This constructor takes in a vector of case-statement comparisons as well
  // as their shared block. I think, based on how the parsing algorithm goes,
  // that this constructor should be avoided and might go unused.
  //
  // However; it might be a good way to create test cases, so for now it will
  // remain.
  explicit ASTStringCase(std::vector<std::unique_ptr<ASTExpr>> cmp,
                         std::unique_ptr<ASTStatement> block)
      : ASTStatement{ASTType::ASTStringCase}, m_cmps{std::move(cmp)},
        m_block{std::move(block)} {}

  void add_case(std::unique_ptr<ASTExpr> cmp) {
    m_cmps.push_back(std::move(cmp));
  }

  auto holds_default() const & -> const bool & { return m_holds_default; }
  auto holds_default() & -> bool & { return m_holds_default; }

  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

class ASTTwit : public ASTStatement {
  // This is expected to be a string-constant (literal)
  // If not, I've done something wrong because the grammar should prevent
  // anything else.
  std::unique_ptr<ASTExpr> m_asm_template;
  // Similarly, m_out_ops and m_in_ops have to be holding type ASTTwitOps,
  // m_clob_regs has to be holding type string-literal (constant).
  std::vector<std::unique_ptr<ASTExpr>> m_out_ops, m_in_ops, m_clob_regs;

public:
  ASTTwit(std::unique_ptr<ASTExpr> asm_template,
          std::vector<std::unique_ptr<ASTExpr>> out_ops,
          std::vector<std::unique_ptr<ASTExpr>> in_ops,
          std::vector<std::unique_ptr<ASTExpr>> clob_regs)
      : ASTStatement{ASTType::ASTTwit}, m_asm_template{std::move(asm_template)},
        m_out_ops{std::move(out_ops)}, m_in_ops{std::move(in_ops)},
        m_clob_regs{std::move(clob_regs)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

enum class InterruptDelta { Enable, Disable };

class ASTInterruptControl : public ASTStatement {
  InterruptDelta m_delta;

public:
  ASTInterruptControl(InterruptDelta delta)
      : ASTStatement{ASTType::ASTInterruptControl}, m_delta{delta} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  auto control_type() const & -> const InterruptDelta & { return m_delta; }
  virtual void print_node(size_t depth) override;
};

// NOTE: An ASTProgram is effectively a giant block of statements.
// When parsing remember to use ASTStatementList for the top level parse
// declaration.
class ASTStatementList : public ASTStatement {
  std::vector<std::unique_ptr<ASTStatement>> m_statements;

public:
  ASTStatementList()
      : ASTStatement{ASTType::ASTStatementList}, m_statements{} {}
  ASTStatementList(std::vector<std::unique_ptr<ASTStatement>> statements)
      : ASTStatement{ASTType::ASTStatementList},
        m_statements{std::move(statements)} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  void add_statement(std::unique_ptr<ASTStatement> statement) {
    m_statements.push_back(std::move(statement));
  }
  virtual void print_node(size_t depth) override;
};

class ASTNop : public ASTStatement {
public:
  ASTNop() : ASTStatement{ASTType::ASTNop} {}
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};

// This -may- get removed if it can be.
class ASTExpressionStatement : public ASTStatement {
  std::unique_ptr<ASTExpr> m_expr;

public:
  ASTExpressionStatement(std::unique_ptr<ASTExpr> expr)
      : ASTStatement{ASTType::ASTExpressionStatement}, m_expr{std::move(expr)} {
  }
  LLVMValue *codegen(LlvmCodegenCtx &llc_ctx) override;
  virtual void print_node(size_t depth) override;
};
