#pragma once
#include "ast/ast_types.hpp"
// This holds most of the llvm-specific forward declarations.
#include "codegen/debug_info.hpp"
#include "codegen/llvm_codegen_ctx.hpp"
#include "common/errors.hpp"
#include "common/ops.hpp"
#include "common/result.hpp"
#include <memory>
#include <string>
#include <vector>

// TODO: move the relevant yapping somewhere else, otherwise
// delete and document properly.

// TODO: add [[nodiscard]] to all codegen methods to catch compiler errors
// for statements that didn't compile properly.

bool generate_main_entry_point(LlvmCodegenCtx &llc_ctx);

class AST {
  // NOTE: this has to be initialized in the constructor.
  ASTType m_ast_type;
  SourceLocation m_loc;

public:
  AST() = delete;
  // super has to be initialized with the type.
  AST(ASTType ast_type, SourceLocation loc)
      : m_ast_type{ast_type}, m_loc{loc} {}
  virtual ~AST() {}

  auto type() const & -> const ASTType & { return m_ast_type; }

  // ** The codegen signature diverges between
  //    ASTExpr and ASTStatement.
  // ** Implementations are in ast_llvm.cpp
  virtual void print_node(size_t depth) = 0;
  virtual void print_node(size_t depth, std::ostream &out) = 0;
  auto line() const & -> const size_t & { return m_loc.line; }
  auto col() const & -> const size_t & { return m_loc.col; }
  // For emitting debug information -> it's cheaper to
  // send a single (possibly null) pointer to the emit function,
  // than it is to send std::optional<SourceLocation>.
  // ** this -may- end up changed based on how debugging
  //    info is actually implemented.
  SourceLocation *get_location() { return &m_loc; }
};

// (Basically anything that's an rvalue is an expr).
class ASTExpr : public AST {
  // These are just pass-through up the inheritance hierarchy.
  // Is it difficult to just call AST{} in all concrete classes? No.
  // Do I want to have to think about it? Also no.
public:
  ASTExpr() = delete;
  ASTExpr(ASTType ast_type, SourceLocation loc) : AST{ast_type, loc} {};

  // LLVMExprCodegen is a tuple-struct holding LLVMValue* and ExprKind
  [[nodiscard]] virtual Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) = 0;
};

// (Control flow, declarations -- things that can create or lead to an lvalue,
// basically).
class ASTStatement : public AST {
public:
  ASTStatement() = delete;
  ASTStatement(ASTType ast_type, SourceLocation loc) : AST{ast_type, loc} {};
  // Currently using void pointer to represent the empty type "()"
  [[nodiscard]] virtual Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) = 0;
};

// GLOBAL:
// --> Top level "eh-program" nodes.
// Function prototypes/defns.

// FUNCTION DEFINITIONS:
class ASTFnDefn : public ASTStatement {
  std::string m_name;
  std::vector<std::string> m_args;
  std::unique_ptr<ASTStatement> m_block;

public:
  ASTFnDefn(const std::string &name, std::vector<std::string> args,
            std::unique_ptr<ASTStatement> block, SourceLocation loc)
      : ASTStatement{ASTType::ASTFnDefn, loc}, m_name{name},
        m_args{std::move(args)}, m_block{std::move(block)} {}

  explicit ASTFnDefn(const std::string &&name, std::vector<std::string> args,
                     std::unique_ptr<ASTStatement> block, SourceLocation loc)
      : ASTStatement{ASTType::ASTFnDefn, loc}, m_name{std::move(name)},
        m_args{std::move(args)}, m_block{std::move(block)} {}

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
  ASTGlobalNumber(const std::string &name, std::unique_ptr<ASTExpr> init,
                  SourceLocation loc)
      : ASTStatement{ASTType::ASTGlobalNumber, loc}, m_name{name},
        m_initial_value{std::move(init)} {}

  explicit ASTGlobalNumber(const std::string &&name,
                           std::unique_ptr<ASTExpr> init, SourceLocation loc)
      : ASTStatement{ASTType::ASTGlobalNumber, loc}, m_name{std::move(name)},
        m_initial_value{std::move(init)} {}

  auto name() const & -> const std::string & { return m_name; }

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTGlobalIdentifier : public ASTExpr {
  std::string m_name;

public:
  ASTGlobalIdentifier(const std::string &name, SourceLocation loc)
      : ASTExpr{ASTType::ASTGlobalArray, loc}, m_name{name} {}

  // This has to lookup in the external and function tables to find the correct
  // value.
  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
                 std::vector<std::unique_ptr<ASTExpr>> initial_values,
                 SourceLocation loc)
      : ASTStatement{ASTType::ASTGlobalArray, loc}, m_name{name}, m_size{size},
        m_initial_values{std::move(initial_values)} {}

  explicit ASTGlobalArray(const std::string &&name, size_t size,
                          std::vector<std::unique_ptr<ASTExpr>> initial_values,
                          SourceLocation loc)
      : ASTStatement{ASTType::ASTGlobalArray, loc}, m_name{std::move(name)},
        m_size{size}, m_initial_values{std::move(initial_values)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
  void add_value(std::unique_ptr<ASTExpr> value) {
    m_initial_values.push_back(std::move(value));
  }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTGlobalString : public ASTStatement {
  std::string m_name;
  size_t m_size;
  // NOTE: this -has- to be a string-constant.
  // Otherwise, there is an error.
  std::string m_initial_string;

public:
  ASTGlobalString(const std::string &name, size_t size,
                  const std::string &initial_string, SourceLocation loc)
      : ASTStatement{ASTType::ASTGlobalString, loc}, m_name{name}, m_size{size},
        m_initial_string{std::move(initial_string)} {}

  explicit ASTGlobalString(const std::string &&name, size_t size,
                           std::string &&initial_string, SourceLocation loc)
      : ASTStatement{ASTType::ASTGlobalString, loc}, m_name{std::move(name)},
        m_size{size}, m_initial_string{std::move(initial_string)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

// ---------------CASTING EXTENSIONS----------------
//
// This compiler extension is for explicitly disambiguating
// cases such as:
// *(arr[i] + n), where arr[i] is a pointer and n is expected to decay to an
// offset.
//
// - While it -may- be possible to model the original memory model fully using
//   LLVM's custom address spaces, it's a -lot- of overhead and would end up
//   slowing the code down on byte-addressable hardware.
// - For the most part, a lot of Eh's word-addressing is implemented using
//   proper pointer arithmetic--and it makes byte addressing much simpler.
// - In addition--it's a lot easier to interop with C to extend the language
//   even further (+ stdlib) if the implementation remains as is
//
// - Pointer tracking (to be implemented) will help, but it cannot solve the
//   above problem case, hence, add an explicit compiler extension to
//   explicitly communicate "I want pointer arithmetic."
//
// - It's a little inefficient to cast to byte, since it will end up re-extended
//   to fit a word, but it will effectively truncate to 8 bits, so it might
//   end up being somewhat useful in progamming.
//   ** (Though I doubt it will beat a mask).
//   It's exposed here since the machinery exists to support it.
//
enum class CastType { Word, Pointer, Byte };
class ASTCast : public ASTExpr {
  CastType m_type;
  std::unique_ptr<ASTExpr> m_expr;

public:
  ASTCast() = delete;
  ASTCast(std::unique_ptr<ASTExpr> expr, CastType cast, SourceLocation loc)
      : ASTExpr{ASTType::ASTCast, loc}, m_type{cast}, m_expr{std::move(expr)} {}
  auto cast_type() const & -> const CastType & { return m_type; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
};

// ---------------EXPRESSIONS-----------------------
// The only use for this class (as of this moment)
// is to handle arbitrarily nested initialization lists in the global scope.
// A global array can be: A[] 1, 2, [a, b, c], [x, "hello"], 3...
// (And this is legal since words = numbers = pointers)
class ASTExprList : public ASTExpr {
  std::vector<std::unique_ptr<ASTExpr>> m_exprs;

public:
  ASTExprList(std::vector<std::unique_ptr<ASTExpr>> exprs, SourceLocation loc)
      : ASTExpr{ASTType::ASTExprList, loc}, m_exprs{std::move(exprs)} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void add_expr(std::unique_ptr<ASTExpr> expr) {
    m_exprs.push_back(std::move(expr));
  }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
  ASTVariableExpr(const std::string &name, SourceLocation loc)
      : ASTExpr{ASTType::ASTVariableExpr, loc}, m_name{name} {}

  explicit ASTVariableExpr(const std::string &&name, SourceLocation loc)
      : ASTExpr{ASTType::ASTVariableExpr, loc}, m_name{std::move(name)} {}
  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTBinop : public ASTExpr {
  Binop m_op;
  std::unique_ptr<ASTExpr> m_lhs, m_rhs;

public:
  ASTBinop(Binop op, std::unique_ptr<ASTExpr> lhs, std::unique_ptr<ASTExpr> rhs,
           SourceLocation loc)
      : ASTExpr{ASTType::ASTBinop, loc}, m_op{op}, m_lhs{std::move(lhs)},
        m_rhs{std::move(rhs)} {}
  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto op() const & -> const Binop & { return m_op; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

// Pre/postinc -> perhaps these may be best handled as separate AST nodes...
class ASTUnaryop : public ASTExpr {
  Unop m_op;
  std::unique_ptr<ASTExpr> m_expr;

public:
  ASTUnaryop(Unop op, std::unique_ptr<ASTExpr> expr, SourceLocation loc)
      : ASTExpr{ASTType::ASTUnaryop, loc}, m_op{op}, m_expr{std::move(expr)} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto op() const & -> const Unop & { return m_op; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTWordDeref : public ASTExpr {
  std::unique_ptr<ASTExpr> m_lhs, m_rhs;

public:
  ASTWordDeref(std::unique_ptr<ASTExpr> lhs, std::unique_ptr<ASTExpr> rhs,
               SourceLocation loc)
      : ASTExpr{ASTType::ASTWordDeref, loc}, m_lhs{std::move(lhs)},
        m_rhs{std::move(rhs)} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  Result<LLVMValue *, errors::EhErrorLocated> address(LlvmCodegenCtx &llc_ctx);
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTStringDeref : public ASTExpr {
  std::unique_ptr<ASTExpr> m_lhs, m_rhs;

public:
  ASTStringDeref(std::unique_ptr<ASTExpr> lhs, std::unique_ptr<ASTExpr> rhs,
                 SourceLocation loc)
      : ASTExpr{ASTType::ASTStringDeref, loc}, m_lhs{std::move(lhs)},
        m_rhs{std::move(rhs)} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  Result<LLVMValue *, errors::EhErrorLocated> address(LlvmCodegenCtx &llc_ctx);
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
  ASTPreIncDec(IncrementType inc_type, std::unique_ptr<ASTExpr> var,
               SourceLocation loc)
      : ASTExpr{ASTType::ASTPreIncDec, loc}, m_inc_type{inc_type},
        m_variable{std::move(var)} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto inc_type() const & -> const IncrementType & { return m_inc_type; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTPostIncDec : public ASTExpr {
  IncrementType m_inc_type;
  std::unique_ptr<ASTExpr> m_variable;

public:
  ASTPostIncDec(IncrementType inc_type, std::unique_ptr<ASTExpr> var,
                SourceLocation loc)
      : ASTExpr{ASTType::ASTPostIncDec, loc}, m_inc_type{inc_type},
        m_variable{std::move(var)} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto inc_type() const & -> const IncrementType & { return m_inc_type; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
            std::vector<std::unique_ptr<ASTExpr>> args, SourceLocation loc)
      : ASTExpr{ASTType::ASTFnCall, loc}, m_lvalue{std::move(lvalue)},
        m_args{std::move(args)} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void add_arg(std::unique_ptr<ASTExpr> arg) {
    m_args.push_back(std::move(arg));
  }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

// NOTE: all arithmetic is signed, but like in B, numbers are just words.
class ASTNumber : public ASTExpr {
  size_t m_val;

public:
  ASTNumber(size_t val, SourceLocation loc)
      : ASTExpr{ASTType::ASTNumber, loc}, m_val{val} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto value() const & -> const size_t & { return m_val; }
  auto value() & -> size_t & { return m_val; }
  auto s_value() -> std::ptrdiff_t {
    return static_cast<std::ptrdiff_t>(m_val);
  }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTByte : public ASTExpr {
  uint8_t m_byte;

public:
  ASTByte(uint8_t byte, SourceLocation loc)
      : ASTExpr{ASTType::ASTByte, loc}, m_byte{byte} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto value() const & -> const uint8_t & { return m_byte; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTStringConst : public ASTExpr {
  std::string m_value;

public:
  ASTStringConst(const std::string &val, SourceLocation loc)
      : ASTExpr{ASTType::ASTStringConst, loc}, m_value{val} {}

  explicit ASTStringConst(const std::string &&val, SourceLocation loc)
      : ASTExpr{ASTType::ASTStringConst, loc}, m_value{std::move(val)} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto value() const & -> const std::string & { return m_value; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

// This is for holding input/output operands.
// It doesn't do "codegen", so much as it serves as a
// tuple-struct class for ASTTwit
class ASTTwitOp : public AST {
  std::string m_constraint;
  std::unique_ptr<ASTVariableExpr> m_identifier;

public:
  ASTTwitOp(std::string constraint, std::unique_ptr<ASTVariableExpr> identifier,
            SourceLocation loc)
      : AST{ASTType::ASTTwitOp, loc}, m_constraint{std::move(constraint)},
        m_identifier{std::move(identifier)} {}

  auto constraint() const & -> const std::string & { return m_constraint; }
  // TODO: if all codegen methods are const, this should be changed so that
  // this can also be const.
  // It's error-prone to have a non-const reference to a node in the AST.
  auto identifier() & -> ASTVariableExpr & { return *m_identifier; }

  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTTernary : public ASTExpr {
  std::unique_ptr<ASTExpr> m_test, m_then, m_else;

public:
  ASTTernary(std::unique_ptr<ASTExpr> test_expr,
             std::unique_ptr<ASTExpr> then_expr,
             std::unique_ptr<ASTExpr> else_expr, SourceLocation loc)
      : ASTExpr{ASTType::ASTTernary, loc}, m_test{std::move(test_expr)},
        m_then{std::move(then_expr)}, m_else{std::move(else_expr)} {}

  Result<LLVMExprCodegen, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

// STATEMENTS (var declarations, control flow, etc).

// NOTE: this does not purely enforce that all declarations must
// happen at the top level of a function.
// (it'd be a pain to emulate historical object code incorrectness.)

// The only invariant that must hold is that an autovar is declared
// before it's used.
class ASTAuto : public ASTStatement {
  // These can be ASTScalarVariable, ASTArray, ASTString.
  std::vector<std::unique_ptr<ASTStatement>> m_names;

public:
  ASTAuto(std::vector<std::unique_ptr<ASTStatement>> names, SourceLocation loc)
      : ASTStatement{ASTType::ASTAuto, loc}, m_names{std::move(names)} {}

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;

  void add_autovar(std::unique_ptr<ASTStatement> var) {
    m_names.push_back(std::move(var));
  }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTExtern : public ASTStatement {
  std::vector<std::string> m_names;

public:
  ASTExtern(std::vector<std::string> names, SourceLocation loc)
      : ASTStatement{ASTType::ASTExtern, loc}, m_names{std::move(names)} {}

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

// This is for variable initialization -> i.e. alloca
// -> *but only for non-pointer variables
class ASTScalarVariable : public ASTStatement {
  std::string m_name;

public:
  ASTScalarVariable(const std::string &name, SourceLocation loc)
      : ASTStatement{ASTType::ASTScalarVariable, loc}, m_name{name} {}
  explicit ASTScalarVariable(const std::string &&name, SourceLocation loc)
      : ASTStatement{ASTType::ASTScalarVariable, loc}, m_name{std::move(name)} {
  }
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;

  auto name() const & -> const std::string & { return m_name; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
  ASTArrayVariable(const std::string &name, size_t size, SourceLocation loc)
      : ASTStatement{ASTType::ASTArrayVariable, loc}, m_name{name},
        m_size{size} {}

  explicit ASTArrayVariable(const std::string &&name, size_t size,
                            SourceLocation loc)
      : ASTStatement{ASTType::ASTArrayVariable, loc}, m_name{std::move(name)},
        m_size{size} {}

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTStringVariable : public ASTStatement {
  std::string m_name;
  size_t m_size;

public:
  ASTStringVariable(const std::string &name, size_t size, SourceLocation loc)
      : ASTStatement{ASTType::ASTStringVariable, loc}, m_name{name},
        m_size{size} {}

  explicit ASTStringVariable(const std::string &&name, size_t size,
                             SourceLocation loc)
      : ASTStatement{ASTType::ASTStringVariable, loc}, m_name{std::move(name)},
        m_size{size} {}

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTGoto : public ASTStatement {
  std::string m_label;
  // Codegen should create a branch/jump (CreateBr)
  // And said branch should be to BasicBlockValues[m_label];
public:
  ASTGoto(const std::string &label, SourceLocation loc)
      : ASTStatement{ASTType::ASTGoto, loc}, m_label{label} {}
  explicit ASTGoto(const std::string &&label, SourceLocation loc)
      : ASTStatement{ASTType::ASTGoto, loc}, m_label{std::move(label)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto label() const & -> const std::string & { return m_label; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};
class ASTLabel : public ASTStatement {
  std::string m_name;
  std::unique_ptr<ASTStatement> m_block;

public:
  ASTLabel(const std::string &name, std::unique_ptr<ASTStatement> block,
           SourceLocation loc)
      : ASTStatement{ASTType::ASTLabel, loc}, m_name{name},
        m_block{std::move(block)} {}
  explicit ASTLabel(const std::string &&name,
                    std::unique_ptr<ASTStatement> block, SourceLocation loc)
      : ASTStatement{ASTType::ASTLabel, loc}, m_name{std::move(name)},
        m_block{std::move(block)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto name() const & -> const std::string & { return m_name; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

// NOTE: retval should probably return nullptr (0) if it's a void function.

// NOTE TWICE: figure out a clever way to propagate the return type of the
// function There are only two types in Eh; it shouldn't be too dificult to
// infer the type of the function.
class ASTReturn : public ASTStatement {
  std::unique_ptr<ASTExpr> m_retval;

public:
  ASTReturn(std::unique_ptr<ASTExpr> retval, SourceLocation loc)
      : ASTStatement{ASTType::ASTReturn, loc}, m_retval{std::move(retval)} {}

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTIf : public ASTStatement {
  std::unique_ptr<ASTExpr> m_cond;
  std::unique_ptr<ASTStatement> m_then, m_else;

public:
  ASTIf(std::unique_ptr<ASTExpr> cond, std::unique_ptr<ASTStatement> then_block,
        std::unique_ptr<ASTStatement> else_block, SourceLocation loc)
      : ASTStatement{ASTType::ASTIf, loc}, m_cond{std::move(cond)},
        m_then{std::move(then_block)}, m_else{std::move(else_block)} {}

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTFor : public ASTStatement {
  // Per the grammar, these are Expressions
  std::unique_ptr<ASTExpr> m_start, m_test, m_step;
  // And the body is a block of 0...n statements.
  std::unique_ptr<ASTStatement> m_body;

public:
  ASTFor(std::unique_ptr<ASTExpr> start, std::unique_ptr<ASTExpr> test,
         std::unique_ptr<ASTExpr> step, std::unique_ptr<ASTStatement> body,
         SourceLocation loc)
      : ASTStatement{ASTType::ASTFor, loc}, m_start{std::move(start)},
        m_test{std::move(test)}, m_step{std::move(step)},
        m_body{std::move(body)}

  {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};
class ASTWhile : public ASTStatement {
  std::unique_ptr<ASTExpr> m_cond;
  std::unique_ptr<ASTStatement> m_body;

public:
  ASTWhile(std::unique_ptr<ASTExpr> cond, std::unique_ptr<ASTStatement> body,
           SourceLocation loc)
      : ASTStatement{ASTType::ASTWhile, loc}, m_cond{std::move(cond)},
        m_body{std::move(body)} {};

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTRepeat : public ASTStatement {
  std::unique_ptr<ASTStatement> m_body;

public:
  ASTRepeat(std::unique_ptr<ASTStatement> body, SourceLocation loc)
      : ASTStatement{ASTType::ASTRepeat, loc}, m_body{std::move(body)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

enum class LoopControl { Break, Continue };

class ASTLoopControl : public ASTStatement {
  LoopControl m_control;

public:
  ASTLoopControl(LoopControl control, SourceLocation loc)
      : ASTStatement{ASTType::ASTLoopControl, loc}, m_control{control} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto control_type() const & -> const LoopControl & { return m_control; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTDefaultCase : public ASTStatement {
  std::unique_ptr<ASTStatement> m_block;

public:
  ASTDefaultCase(std::unique_ptr<ASTStatement> block, SourceLocation loc)
      : ASTStatement{ASTType::ASTDefaultCase, loc}, m_block{std::move(block)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;

  auto consume_block() -> std::unique_ptr<ASTStatement> {
    auto block = std::move(m_block);
    m_block = nullptr;
    return block;
  }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
                std::vector<std::unique_ptr<ASTStatement>> cases,
                SourceLocation loc)
      : ASTStatement{ASTType::ASTWordSelect, loc}, m_select{std::move(select)},
        m_cases{std::move(cases)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
  ASTWordCase(std::unique_ptr<ASTExpr> min, std::unique_ptr<ASTExpr> max,
              SourceLocation loc)
      : ASTStatement{ASTType::ASTWordCase, loc}, m_cmps{},
        m_holds_default{false} {
    m_cmps.emplace_back(std::move(min), std::move(max));
  }
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;

  // This consumes an ASTDefault and takes its statement block
  explicit ASTWordCase(ASTDefaultCase d_case, SourceLocation loc)
      : ASTStatement{ASTType::ASTStringCase, loc}, m_cmps{},
        m_block{std::move(d_case.consume_block())}, m_holds_default{true} {}

  // Like with String cases, this constructor is probably only
  // useful for creating test-cases. Per the parsing algorithm as written thus
  // far this really doesn't make a lot of sense.
  explicit ASTWordCase(
      std::vector<std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>>
          cmps,
      std::unique_ptr<ASTStatement> statement, SourceLocation loc)
      : ASTStatement{ASTType::ASTWordCase, loc}, m_cmps{std::move(cmps)},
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

  auto cmps() const & -> const std::vector<
      std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>> & {
    return m_cmps;
  }
  auto holds_default() const & -> const bool & { return m_holds_default; }
  auto holds_default() & -> bool & { return m_holds_default; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
                  std::vector<std::unique_ptr<ASTStatement>> cases,
                  SourceLocation loc)
      : ASTStatement{ASTType::ASTStringSelect, loc},
        m_select{std::move(select)}, m_cases{std::move(cases)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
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
                std::unique_ptr<ASTStatement> block, SourceLocation loc)
      : ASTStatement{ASTType::ASTStringCase, loc}, m_cmps{},
        m_block{std::move(block)} {
    m_cmps.push_back(std::move(cmp));
  }

  // This consumes an ASTDefault and takes its statement block
  explicit ASTStringCase(ASTDefaultCase d_case, SourceLocation loc)
      : ASTStatement{ASTType::ASTStringCase, loc}, m_cmps{},
        m_block{std::move(d_case.consume_block())}, m_holds_default{true} {}

  // This constructor takes in a vector of case-statement comparisons as well
  // as their shared block. I think, based on how the parsing algorithm goes,
  // that this constructor should be avoided and might go unused.
  //
  // However; it might be a good way to create test cases, so for now it will
  // remain.
  explicit ASTStringCase(std::vector<std::unique_ptr<ASTExpr>> cmp,
                         std::unique_ptr<ASTStatement> block,
                         SourceLocation loc)
      : ASTStatement{ASTType::ASTStringCase, loc}, m_cmps{std::move(cmp)},
        m_block{std::move(block)} {}

  void add_case(std::unique_ptr<ASTExpr> cmp) {
    m_cmps.push_back(std::move(cmp));
  }

  auto holds_default() const & -> const bool & { return m_holds_default; }
  auto holds_default() & -> bool & { return m_holds_default; }

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTTwit : public ASTStatement {
  std::vector<std::string> m_asm_template;
  // Similarly, m_out_ops and m_in_ops have to be holding type ASTTwitOps,
  // m_clob_regs has to be holding type string-literal (constant).
  std::vector<std::unique_ptr<ASTTwitOp>> m_out_ops, m_in_ops;
  std::vector<std::string> m_clob_regs;
  std::vector<std::string> m_goto_labels;

public:
  ASTTwit(std::vector<std::string> asm_template,
          std::vector<std::unique_ptr<ASTTwitOp>> out_ops,
          std::vector<std::unique_ptr<ASTTwitOp>> in_ops,
          std::vector<std::string> clob_regs,
          std::vector<std::string> goto_labels, SourceLocation loc)
      : ASTStatement{ASTType::ASTTwit, loc},
        m_asm_template{std::move(asm_template)}, m_out_ops{std::move(out_ops)},
        m_in_ops{std::move(in_ops)}, m_clob_regs{std::move(clob_regs)},
        m_goto_labels{std::move(goto_labels)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

enum class InterruptDelta { Enable, Disable };

class ASTInterruptControl : public ASTStatement {
  InterruptDelta m_delta;

public:
  ASTInterruptControl(InterruptDelta delta, SourceLocation loc)
      : ASTStatement{ASTType::ASTInterruptControl, loc}, m_delta{delta} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  auto control_type() const & -> const InterruptDelta & { return m_delta; }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

// NOTE: An ASTProgram is effectively a giant block of statements.
// When parsing remember to use ASTStatementList for the top level parse
// declaration.
class ASTStatementList : public ASTStatement {
  std::vector<std::unique_ptr<ASTStatement>> m_statements;

public:
  ASTStatementList(SourceLocation loc)
      : ASTStatement{ASTType::ASTStatementList, loc}, m_statements{} {}
  ASTStatementList(std::vector<std::unique_ptr<ASTStatement>> statements,
                   SourceLocation loc)
      : ASTStatement{ASTType::ASTStatementList, loc},
        m_statements{std::move(statements)} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;

  void add_statement(std::unique_ptr<ASTStatement> statement) {
    m_statements.push_back(std::move(statement));
  }
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTNop : public ASTStatement {
public:
  ASTNop(SourceLocation loc) : ASTStatement{ASTType::ASTNop, loc} {}
  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};

class ASTExpressionStatement : public ASTStatement {
  std::unique_ptr<ASTExpr> m_expr;

public:
  ASTExpressionStatement(std::unique_ptr<ASTExpr> expr, SourceLocation loc)
      : ASTStatement{ASTType::ASTExpressionStatement, loc},
        m_expr{std::move(expr)} {}

  Result<void, errors::EhErrorLocated>
  codegen(LlvmCodegenCtx &llc_ctx) override;
  void print_node(size_t depth) override;
  void print_node(size_t depth, std::ostream &) override;
};
