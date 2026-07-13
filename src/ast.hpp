#pragma once
#include "ast_types.hpp"
#include <llvm/IR/Value.h>
#include <memory>
#include <string>
#include <vector>

using LLVMValue = llvm::Value;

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
  virtual LLVMValue *codegen() = 0;
};

// (Basically anything that's an rvalue is an expr).
class ASTExpr : public AST {
  // These are just pass-through up the inheritance hierarchy.
  // Is it difficult to just call AST{} in all concrete classes? No.
  // Do I want to have to think about it? Also no.
public:
  ASTExpr() = delete;
  ASTExpr(ASTType ast_type) : AST{ast_type} {};
};

// (Control flow, declarations -- things that can create or lead to an lvalue,
// basically).
class ASTStatement : public AST {
public:
  ASTStatement() = delete;
  ASTStatement(ASTType ast_type) : AST{ast_type} {};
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
  std::vector<std::unique_ptr<ASTExpr>> m_args;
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
  // I think it suffices to just mention: when exposing eh code to be called in
  // c, - you must respect c's calling conventions and send the exact number of
  // args -
  bool m_ffi = false;

public:
  ASTFnDefn(const std::string &name, std::vector<std::unique_ptr<ASTExpr>> args,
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

  LLVMValue *codegen() override;
  auto name() const & -> const std::string & { return m_name; }
  auto is_ffi() const & -> const bool & { return m_ffi; }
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

  auto name() const & -> const std::string & { return m_name; }

  LLVMValue *codegen() override;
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
  LLVMValue *codegen() override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
  void add_value(std::unique_ptr<ASTExpr> value) {
    m_initial_values.push_back(std::move(value));
  }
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
  LLVMValue *codegen() override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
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
  LLVMValue *codegen() override;
  auto name() const & -> const std::string & { return m_name; }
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
  int m_op;
  std::unique_ptr<ASTExpr> m_lhs, m_rhs;

public:
  ASTBinop(int op, std::unique_ptr<ASTExpr> lhs, std::unique_ptr<ASTExpr> rhs)
      : ASTExpr{ASTType::ASTBinop}, m_op{op}, m_lhs{std::move(lhs)},
        m_rhs{std::move(rhs)} {}
  LLVMValue *codegen() override;
  auto op() const & -> const int & { return m_op; }
};

// Pre/postinc -> perhaps these may be best handled as separate AST nodes...
class ASTUnaryop : public ASTExpr {
  int m_op;
  std::unique_ptr<ASTExpr> m_expr;

  ASTUnaryop(int op, std::unique_ptr<ASTExpr> expr)
      : ASTExpr{ASTType::ASTUnaryop}, m_op{op}, m_expr{std::move(expr)} {}
  LLVMValue *codegen() override;
  auto op() const & -> const int & { return m_op; }
};

// NOTE: This may be condensed into a single ASTDeref, depending on how easy it
// is to express pointer arithmetic with LLVM's IRBuilder.
//
// NOTE TWICE: These are explicitly for ARRAY/BYTE INDEXING, and not the
// dereferencing operator *identifier -> they will lower down to very similar if
// not identical code, but array references are more like a binop with extra
// jazz.
// -> Further NOTE: I'm not 100% sure if it'll be an issue, but it might be
// difficult to determine
//    which of the m_lhs/m_rhs is the base pointer.
//
// -> TODO: note in the documentation that at least -one- of the two
//    arguments -must- be an absolute pointer.
//
// -> the typeless semantics make this... difficult, since there's nothing
//    in the grammar or the semantics that explicitly forbid swapping between
//    words as signed integers, or words as signed pointers
//    -- since they are just words -- and the spec places responsibility on
//    -- the programmer to write a correct program, I'm not sure how to approach
//    So, in-essence, I don't quite know whether it's possible to actually
//    know this without a dynamic metadata stack.
//    I am unsure.
//
// * HOWEVER * it is such that the semantics explicitly say -how- to implement
//   arrays and strings, and that their form should -be- a pointer.
//
// - I think a reasonable assumption to make here is to add a small amount of
//   metadata.
//   If pointer information is known at compile time, add it to the symbol
//   table.
//
//   --> it has to be known whether the symbol is an identifier to pre-look up
//       metadata added to the symbol table, which is a chicken-and-egg problem.
//
//   --> Tracking identifiers during parse time could alleviate the problem,
//       but again, inheritance hierarchies hide that information
//
//   --> interrogating type information at runtime with typeid/casting is
//       probably not particularly smart, since it's extremely expensive.
//
//    --> Polymorphism is extremely cheap and OOP-y. Consider a virtual methoda
//    --> But most cheap is to treat the inheritance hierarchy like a tagged
//        union (i.e. how this would be done in Rust or C),
//        an enumeration identifier in the base class is going to be (nearly)
//        free.
//        (TODO: once all concrete AST nodes are added, create the enum.
//
//    --> On amgibuous semantics (i.e. Both are integers), I think the most
//        reasonable thing to do here is to treat the lhs as the pointer.
//        -- Since the stdlib has a notion of "malloc",
//           and the plan is to also link with libc (so, also actual malloc),
//           there needs to be either be some notion of type inference (for
//           pointers), or the user is expected adhere to proper use (as is
//           explicitly mentioned in reference material).
//
//        -- There -is- a way to know whether a "pointer" is being returned
//           from a function:
//           return ( value ) -> value can be somewhat interrogated.
//
//           If it's:
//            - ASTStringConst it's a pointer to a static string value.
//
//            - ASTVariableExpr and ASTVariable is known to be a pointer
//
//              (This will be a segfault if ASTVariable points to a local stack
//              frame).
//
//            - ASTUnaryOp and the Unary op is &
//              (This will most likely always be a segfault);
//           Then it is a pointer.
//
//    ---> *** This should probably just be kept track of during parsing/codegen
//         *** (most likely codegen)
//             (i.e. follow the NamedValues -> when it gets cleared/stack
//              pushed, do the same for an AutoPtrs table)
//         *** Keep an additional dynamic table like the one for AutoVars
//         *** As well as one for ExternVars.
//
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
// Whichever is the pointer has to be the base pointer to
// getElementPtr.
//
// -- Or, just interrogate the types
//    make sure either m_lhs/rhs is the pointer
//    If the other is a number, a new number with the offset can be codegen'd
//    If it's not, inject ASTMul.
//
// -- I'm not sure whether to skip pointer arithmetic if
//    one operand is ASTNumber(0) just yet.
//    --LLVM might detect that and prune it from the optimization pass.
//
class ASTWordDeref : public ASTExpr {
  std::unique_ptr<ASTExpr> m_lhs, m_rhs;

public:
  ASTWordDeref(std::unique_ptr<ASTExpr> lhs, std::unique_ptr<ASTExpr> rhs)
      : ASTExpr{ASTType::ASTWordDeref}, m_lhs{std::move(lhs)}, m_rhs{std::move(
                                                                   rhs)} {}
  LLVMValue *codegen() override;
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
  LLVMValue *codegen() override;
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
  LLVMValue *codegen() override;
  auto inc_type() const & -> const IncrementType & { return m_inc_type; }
};

class ASTPostIncDec : public ASTExpr {
  IncrementType m_inc_type;
  std::unique_ptr<ASTExpr> m_variable;

public:
  ASTPostIncDec(IncrementType inc_type, std::unique_ptr<ASTExpr> var)
      : ASTExpr{ASTType::ASTPostIncDec}, m_inc_type{inc_type},
        m_variable{std::move(var)} {}
  LLVMValue *codegen() override;
  auto inc_type() const & -> const IncrementType & { return m_inc_type; }
};

// This is going to need some care, see implementation_notes.txt
// -> some of the stdlib needs to be implemented as pseudofunctions
// -> and this needs to load hidden information about the number of arguments
//    passed into the function (+ a base pointer).
class ASTFnCall : public ASTExpr {
  std::string m_name;
  // At codegen time, inject the first two arguments as:
  // arg1 -> m_args.len();  ** call this .Nargs()
  // arg2 -> the llvm::Argument* of the first of m_args. ** call this .Arg
  // NOTE: the function declaration must also have the same first two arguments
  //       in the codegen.
  //
  // NOTE TWICE: at the moment the idea for libc linking is to enforce an
  //             external syntactical convention e.g. c_printf c_malloc, etc.
  //             or: ffi_printf ffi_malloc, etc.
  //             ->further noodling is required -- (i.e. expect to have to
  //             change).
  //             -> I think since all ffi is easiest to do through libc,
  //                a c_prefix is easiest.
  //
  //             ** I think at this time that's the easiest way to recognize and
  //             deal with foreign functions.
  //             ** On a foreign function -> don't inject .Nargs and .Arg()
  //
  // NOTE THRICE: Mangle .Arg(n) during lexing to be .Arg[n] (or just return an
  //              ASTWordDeref)
  std::vector<std::unique_ptr<ASTExpr>> m_args;
  bool m_ffi = false;

public:
  ASTFnCall(const std::string &name, std::vector<std::unique_ptr<ASTExpr>> args)
      : ASTExpr{ASTType::ASTFnCall}, m_name{name}, m_args{std::move(args)} {

    if (m_name.size() < FFI_PREFIX_LEN) {
      return;
    }
    // NOTE: if moving to C++ 20, this can call std::starts_with()
    // (But this is probably how starts_with() is implemented in the stdlib
    // anyway,
    //   so this is fine--at most it's going to be a single 4-byte comparison)
    m_ffi = m_name.rfind(FFI_PREFIX, 0) == 0;
  }
  LLVMValue *codegen() override;
  auto name() const & -> const std::string & { return m_name; }
  auto is_ffi() const & -> const bool & { return m_ffi; }
  void add_arg(std::unique_ptr<ASTExpr> arg) {
    m_args.push_back(std::move(arg));
  }
};

// NOTE: all arithmetic is signed, but like in B, numbers are just words.
class ASTNumber : public ASTExpr {
  size_t m_val;

public:
  ASTNumber(size_t val) : ASTExpr{ASTType::ASTNumber}, m_val{val} {}
  LLVMValue *codegen() override;
  auto value() const & -> const size_t & { return m_val; }
};

class ASTByte : public ASTExpr {
  int8_t m_byte;

public:
  ASTByte(int8_t byte) : ASTExpr{ASTType::ASTByte}, m_byte{byte} {}
  LLVMValue *codegen() override;
  auto value() const & -> const int8_t & { return m_byte; }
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
  LLVMValue *codegen() override;
  auto value() const & -> const std::string & { return m_value; }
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
  LLVMValue *codegen() override;
};

// STATEMENTS (var declarations, control flow, etc).

// NOTE: the semantics of Auto/Extern is such that they are expected to exist
// at the top of a function declaration, and -only- there.
// This is -technically- out of pure limitation, and no longer a genuine problem
// that the language semantics need to solve.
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
  LLVMValue *codegen() override;

  void add_autovar(std::unique_ptr<ASTStatement> var) {
    m_names.push_back(std::move(var));
  }
};

class ASTExtern : public ASTStatement {
  // These are also going to be parsed as
  // ASTScalarVariable.
  //
  // ** Extern was -originally- used for accessing global scope data.
  //
  // Relocatable (and linkable) object code didn't really... exist at the time,
  // to my knowledge, anyway.
  //
  // What I figure was probably done, was a full re-compilation of the program
  // imported by manifests (macros), where everything eventually just got
  // processed and spit out into a single binary.
  //
  // That's less fun, and it should be possible to link the code together
  // with a little care:
  //
  // -- I'm not 100% sure of what to do just yet, but this codegen
  //    might get a little tricky.
  //
  // -- C-ffi is expected to be prefixed with c_fname,
  //    but I'm not sure whether function type information needs to be known
  //    or compiled into llvm.
  //
  // -- It's probably smartest to track this during parsing,
  //    recognize when it's a function call, and update the extern metadata
  //
  //  -> This can then be queried at codegen time to make the appropriate
  //  decision
  //
  // -- Eh functions only have a single datatype (size_t)
  //    so this will be easier to resolve.
  //
  // -- C functions, I -think- the signature can actually be retrieved
  //    with llvm::TargetLibraryInfo -> getLibFunc(str)...
  //    should return the information required for codegen.
  // ** TODO: research this.
  //
  std::vector<std::unique_ptr<ASTStatement>> m_names;

public:
  ASTExtern(std::vector<std::unique_ptr<ASTStatement>> names)
      : ASTStatement{ASTType::ASTExtern}, m_names{std::move(names)} {}
  LLVMValue *codegen() override;
  void add_externvar(std::unique_ptr<ASTStatement> var) {
    m_names.push_back(std::move(var));
  }
};

// This is for variable initialization -> i.e. alloca
// -> *but only for non-pointer variables
class ASTScalarVariable : public ASTStatement {
  std::string m_name;

public:
  ASTScalarVariable(const std::string &name)
      : ASTStatement{ASTType::ASTScalarVariable}, m_name{name} {}
  LLVMValue *codegen() override;

  auto name() const & -> const std::string & { return m_name; }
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
  LLVMValue *codegen() override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
};

class ASTStringVariable : public ASTStatement {
  std::string m_name;
  size_t m_size;

public:
  ASTStringVariable(const std::string &name, size_t size)
      : ASTStatement{ASTType::ASTStringVariable}, m_name{name}, m_size{size} {}
  LLVMValue *codegen() override;
  auto name() const & -> const std::string & { return m_name; }
  auto size() const & -> const size_t & { return m_size; }
};

class ASTGoto : public ASTStatement {
  std::string m_label;
  // Codegen should create a branch/jump (CreateBr)
  // And said branch should be to BasicBlockValues[m_label];
public:
  ASTGoto(const std::string &label)
      : ASTStatement{ASTType::ASTGoto}, m_label{label} {}
  LLVMValue *codegen() override;
  auto label() const & -> const std::string & { return m_label; }
};
class ASTLabel : public ASTStatement {
  std::string m_name;
  // Codegen should create an insertion point.
public:
  ASTLabel(const std::string &name)
      : ASTStatement{ASTType::ASTLabel}, m_name{name} {}
  LLVMValue *codegen() override;
  auto name() const & -> const std::string & { return m_name; }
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
  LLVMValue *codegen() override;
};

class ASTIf : public ASTStatement {
  std::unique_ptr<ASTExpr> m_cond;
  std::unique_ptr<ASTStatement> m_then, m_else;

public:
  ASTIf(std::unique_ptr<ASTExpr> cond, std::unique_ptr<ASTStatement> then_block,
        std::unique_ptr<ASTStatement> else_block)
      : ASTStatement{ASTType::ASTIf}, m_cond{std::move(cond)},
        m_then{std::move(then_block)}, m_else{std::move(else_block)} {}
  LLVMValue *codegen() override;
};

class ASTFor : public ASTStatement {
  // Per the grammar, these are Expressions
  std::unique_ptr<ASTExpr> m_start, m_end, m_step;
  // And the body is a block of 0...n statements.
  std::unique_ptr<ASTStatement> m_body;

public:
  ASTFor(std::unique_ptr<ASTExpr> start, std::unique_ptr<ASTExpr> end,
         std::unique_ptr<ASTExpr> step)
      : ASTStatement{ASTType::ASTFor}, m_start{std::move(start)},
        m_end{std::move(end)}, m_step{std::move(step)}

  {}
  LLVMValue *codegen() override;
};
class ASTWhile : public ASTStatement {
  std::unique_ptr<ASTExpr> m_cond;
  std::unique_ptr<ASTStatement> m_body;

public:
  ASTWhile(std::unique_ptr<ASTExpr> cond, std::unique_ptr<ASTStatement> body)
      : ASTStatement{ASTType::ASTWhile}, m_cond{std::move(cond)},
        m_body{std::move(body)} {};
  LLVMValue *codegen() override;
};

class ASTRepeat : public ASTStatement {
  std::unique_ptr<ASTStatement> m_body;

public:
  ASTRepeat(std::unique_ptr<ASTStatement> body)
      : ASTStatement{ASTType::ASTRepeat}, m_body{std::move(body)} {}
  LLVMValue *codegen() override;
};

enum class LoopControl { Break, Continue };

class ASTLoopControl : public ASTStatement {
  LoopControl m_control;

public:
  ASTLoopControl(LoopControl control)
      : ASTStatement{ASTType::ASTLoopControl}, m_control{control} {}
  LLVMValue *codegen() override;
  auto control_type() const & -> const LoopControl & { return m_control; }
};

class ASTDefaultCase : public ASTStatement {
  std::unique_ptr<ASTStatement> m_block;

public:
  ASTDefaultCase(std::unique_ptr<ASTStatement> block)
      : ASTStatement{ASTType::ASTDefaultCase}, m_block{std::move(block)} {}
  LLVMValue *codegen() override;

  auto consume_block() -> std::unique_ptr<ASTStatement> {
    auto block = std::move(m_block);
    m_block = nullptr;
    return block;
  }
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
  LLVMValue *codegen() override;
};

// The relational ops can probably just be tokens -> switch accordingly.
// --> again, consider desugaring to an if-else block, because select semantics
// don't really jive with a jump table.
class ASTWordCase : public ASTStatement {

  std::vector<std::pair<std::unique_ptr<ASTExpr>, std::unique_ptr<ASTExpr>>>
      m_cmps;
  std::unique_ptr<ASTStatement> m_block;
  bool m_holds_default = false;

public:
  ASTWordCase(std::unique_ptr<ASTExpr> min, std::unique_ptr<ASTExpr> max)
      : ASTStatement{ASTType::ASTWordCase}, m_cmps{1}, m_holds_default{false} {
    m_cmps.emplace_back(std::move(min), std::move(max));
  }
  LLVMValue *codegen() override;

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

  auto holds_default() const & -> const bool & { return m_holds_default; }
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
  LLVMValue *codegen() override;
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
      : ASTStatement{ASTType::ASTStringCase}, m_cmps{1}, m_block{
                                                             std::move(block)} {
    m_cmps.push_back(std::move(cmp));
  }

  // This consumes an ASTDefault and takes its statement block
  explicit ASTStringCase(ASTDefaultCase d_case)
      : ASTStatement{ASTType::ASTStringCase}, m_cmps{},
        m_block{std::move(d_case.consume_block())}, m_holds_default{true} {}

  // This constructor takes in a vector of case-statement comparisons as well as
  // their shared block. I think, based on how the parsing algorithm goes, that
  // this constructor should be avoided and might go unused.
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

  LLVMValue *codegen() override;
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
  LLVMValue *codegen() override;
};

enum class InterruptDelta { Enable, Disable };

class ASTInterruptControl : public ASTStatement {
  InterruptDelta m_delta;

public:
  ASTInterruptControl(InterruptDelta delta)
      : ASTStatement{ASTType::ASTInterruptControl}, m_delta{delta} {}
  LLVMValue *codegen() override;
  auto control_type() const & -> const InterruptDelta & { return m_delta; }
};

// NOTE: An ASTProgram is effectively a giant block of statements.
// When parsing remember to use ASTStatementList for the top level parse
// declaration.
class ASTStatementList : public ASTStatement {
  std::vector<std::unique_ptr<ASTStatement>> m_statements;

public:
  ASTStatementList(std::vector<std::unique_ptr<ASTStatement>> statements)
      : ASTStatement{ASTType::ASTStatementList}, m_statements{
                                                     std::move(statements)} {}
  LLVMValue *codegen() override;
  void add_statement(std::unique_ptr<ASTStatement> statement) {
    m_statements.push_back(std::move(statement));
  }
};
