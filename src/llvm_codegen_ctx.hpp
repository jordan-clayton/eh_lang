#pragma once

// ** pain.
// ** Most of these need to remain, otherwise there'll be a lot of "incomplete
// type" errors
//    that I just don't want to have to deal with.
//
// ** For now, build times aren't that bad, but they can probably be accelerated
//    with a precompiled header.
// ** It'll cut down on having to re-parse the includes waaaay faster and let
//    all of this pragma warning nonsense be in one single spot.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Value.h>
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/TargetParser/Host.h>
#pragma GCC diagnostic pop

#include "debug_info.hpp"
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

// This may no longer be necessary with all the llvm imported.
// TODO: look at doing an LLVM precompiled header with -everything-
// and just bring that single include in. (might chop down on compile times).

// TODO: pre-get the type pointers for word, byte, and pointer types at
// construction time.
//
// ** Add an optional LlvmDebugCtx
// (std::optional or pointer) based on whether -g is set.

// TODO: reconsider migrating all methods (yes, even simple ones)
// to the implementation file -> name collision logic may make them less simple,
// lol.
//
// Otherwise, they should be marked "inline".

using namespace llvm_dwarf;

using LLVMCtx = llvm::LLVMContext;
using LLVMBuilder = llvm::IRBuilder<>;
using LLVMMod = llvm::Module;
using LLVMValue = llvm::Value;
using LLVMFunction = llvm::Function;
using LLVMAllocaInst = llvm::AllocaInst;
using LLVMBasicBlock = llvm::BasicBlock;
using LLVMTargetMachine = llvm::TargetMachine;
using LLVMTargetOptions = llvm::TargetOptions;
using LLVMType = llvm::Type;
using LLVMPointerType = llvm::PointerType;

// Loop context pair-struct for (next, break) statements.
struct LoopContext {
  LLVMBasicBlock *b_next;
  LLVMBasicBlock *b_break;
  // Constructor for {} initializaton
  LoopContext(LLVMBasicBlock *n, LLVMBasicBlock *b) : b_next{n}, b_break{b} {}
};

struct SelectContext {
  LLVMValue *select;
  LLVMBasicBlock *b_merge;
  // This is mainly for verification purposes
  // -> this has to be set before entering the case generation loop.
  int case_no = -1;
  SelectContext(LLVMValue *s, LLVMBasicBlock *m) : select{s}, b_merge{m} {};
};

// TODO: see ASTPreIncDec and PostIncDec comments.
// I think this should have an explicit Array type with some minor changes to
// ASTWordDeref/ASTStringDeref. The Pointer exprkind can and should remain.
//
// If an &id is the rvalue of an assignment, and the lvalue is a
// scalar auto/extern var, it can be promoted to a "Pointer"
// until it's reassigned to another scalar.
//
// This symbol information -is- tracked, so the behavior can be dealt with.
// Such that ++p and p++, and additional binops can instead turn into GEP's
// such that the original word-pointer semantics can be replicated.
// ** if this does end up being the decision, remember to document it.

// NOTE: one major caveat and likely big pain point is in branching.
// If a scalar autovar gets assigned an address in one branch,
// and a pointer in the other, the IF branch will always decide,
// what the variable is, regardless of how it's used later.
// (And while that would be a -wild- program, it still is -legal-)
// --the "pointer arithmetic" I'm emulating was doine in HW, so it didn't
// matter.

// - In most contexts where it ends up used, this will at most just force an
//   unnecessary IntToPointer
//   (since it's assumed "Pointer" and not "Array", is a word autovar holding a
//   pointer)

// - Where it's likely to cause inconsistency is future binops.
// -> though again, if one branch is pointer, and one is scalar,
//    and the value is -used- in a binop, it's unclear to this compiler what's
//    supposed to happen, since all supported targets are byte addressable.
//
// -> The most reasonable assumption is to assume its future use -as- a pointer,
//    but if the address is assigned in the else block, then this will not be
//    known.
//
// -> This -could- be tracked with an additional IfContext stack that tracks all
//    promotions to pointers and let pointer assignments clobber as the default
//    assumed intent (simple hashset of names of variables that got pointer
//    promoted)

// This is to alleviate pointer-arithmetic and casting woes.
// Word = number,
// Pointer = Word pointer (default implied pointer)
// BytePointer = Strings/Byte indexing
// Byte = byte (needs casting when rvalue).
// Foreign = unknown, treat as a word-pointer.
//
// Unknown => most likely a foreign function, has to be resolved
// by the Node that holds the expr as one of its operands.
enum ExprKind { Word, Pointer, BytePointer, Function, Byte, Foreign, Unknown };

struct LLVMExprCodegen {
  LLVMValue *val;
  ExprKind kind;
};

// This -could- be removed, but it might be handy for resolving weird bugs.
enum class ExternIdKind { Local, Foreign };

// Proxy object to extract the IR after building.
// Consider owning the fs::path used to generate this LlvmIr
// ** Notes to follow at LlvmCodegenCtx.
class LlvmIr {

  std::unique_ptr<LLVMCtx> m_ctx;
  std::unique_ptr<LLVMMod> m_module;
  std::unique_ptr<LLVMTargetMachine> m_tm;

  LlvmIr(std::unique_ptr<LLVMCtx> ctx, std::unique_ptr<LLVMMod> mod,
         std::unique_ptr<LLVMTargetMachine> tm)
      : m_ctx{std::move(ctx)}, m_module{std::move(mod)}, m_tm{std::move(tm)} {}

public:
  LlvmIr() = delete;
  // This may require additional methods to expose the target machine.
  // Insofar as I know, a TargetMachine needs to accompany a ctx/module
  // for parallel compilers.
  auto ctx() & -> LLVMCtx & { return *m_ctx; }
  auto mod() & -> LLVMMod & { return *m_module; }
  auto mod_raw() -> LLVMMod * { return m_module.get(); }
  // I'm not sure whether this is something I'm allowed to -do-
  // or whether it's helpful
  // --Most things seem to just take in a raw TargetMachine*
  auto target_machine() -> LLVMTargetMachine & { return *m_tm; }
  auto target_machine_raw() -> LLVMTargetMachine * { return m_tm.get(); }

  friend class LlvmCodegenCtx;
};

// At the moment there isn't a need to construct template cls/inheritance
// hierarchies. If, at some point, this compiler supports different
// architectures, then this can be refactored to be more flexible.
//
// * this could be refactored into a visitor, but then that would make
// retrieving the data more difficult than I care to deal with;
// * A function return is much easier and clearer.
// ---
// *** TODO: This should have a constructor that takes in the codegen context
//     --> For OptimizationLevel Os/Oz, optsize/minsize flags should be set
//         and handled at the function site.
//     --> Llvm 23 removes Os/Oz completely so upgrading -will- break things.
//
// *** TODO: consume the fs::path once the AST is passed in via DTO.
class LlvmCodegenCtx {
  // Insofar as I know, there needs to be 1 ctx, 1 module per
  // thread.
  std::unique_ptr<LLVMCtx> m_ctx;
  std::unique_ptr<LLVMMod> m_module;
  std::unique_ptr<LLVMBuilder> m_builder;
  std::unique_ptr<LLVMTargetMachine> m_tm;

  // CANONICAL TYPE INFORMATION
  // - This is guaranteed by llvm to be canonical and will exist
  //   for at least as long as this context.
  LLVMType *m_word_type;
  LLVMType *m_ptr_type;
  LLVMType *m_byte_type;

  // GLOBAL:
  std::unordered_map<std::string, LLVMValue *> m_named_extern{};
  std::unordered_map<std::string, ExprKind> m_extern_kind{};

  // FOREIGN:
  // --> These are all treated as WORD,
  // --> They get implicitly loaded whenever they appear in rvalue contexts.
  // --> i.e. to get the address of a foreign linked identifier, use &
  std::unordered_map<std::string, LLVMValue *> m_foreign{};

  // This could probably be just Value*(?) but only functions should be in this
  // table.
  //
  // m_named_functions here is intended to hold a pointer to functions which
  // have already been compiled.
  // (It can also be looked up using the module, but that's likely to be rather
  // slow.).
  std::unordered_map<std::string, LLVMFunction *> m_named_fns{};

  // FnArgs
  std::unordered_map<std::string, LLVMValue *> m_fn_args{};

  // LOCAL:
  // ** Storing Alloca* is getting really annoying for
  //    implementation tricks
  // ** For now it's probably still fine, but Value* would be a lot
  //    more flexible.
  //    Narg/Arg are the current pain point, but they can go in fn_args
  std::unordered_map<std::string, LLVMAllocaInst *> m_named_auto{};
  std::unordered_map<std::string, ExprKind> m_auto_kind{};

  // EXTERN VISIBILITY:
  // -> this -may- just be able to be a hashset.
  std::unordered_map<std::string, ExternIdKind> m_visible_extern{};

  // LABEL/GOTO:
  std::unordered_map<std::string, LLVMBasicBlock *> m_named_bbs{};

  // LOOP CONTEXT (nested next/break stmts)
  std::vector<LoopContext> m_loop_context_stack{};

  // SELECT STACK (nested select cases)
  std::vector<SelectContext> m_select_stack{};

  // Sentinel for main function.
  // --> upon successfully doing codegen for a main() function,
  // this needs to be set.
  // --> (redefinitions of main need to be a warning, and skipped over).
  // --> TODO: don't skip over a second main :
  //     Generate it and get the name that llvm uses to avoid collisions;
  //     Use that to emplace in the function table.
  //
  //     ** do the same for all functions pls.
  //        that'll give the "first use" behavior for free.
  bool m_has_main = false;

  // DEBUG SYMBOLS
  std::optional<LlvmDebugCtx> m_debug_ctx;

public:
  // TODO: Once DTO/pipeline object transformation idea is a bit more mature,
  //       look at owning the fs_path to then emplace in the LlvmIr that results
  //       from codegen.
  //
  // TODO: migrate this constructor to the implementation file required for
  // all of the debug methods.
  //
  // TODO: take in an enumeration for function code size--
  // -- llvm 23 is removing Os/Oz in favour of doing size optimization at
  // function generation sites.
  // -- Create a function near the OptimizationLevel enum that can map to size
  //    optimization.

  LlvmCodegenCtx(const fs::path &file_name, bool debug = false);
  auto builder() & -> LLVMBuilder & { return *m_builder; }
  auto ctx() & -> LLVMCtx & { return *m_ctx; }
  auto mod() & -> LLVMMod & { return *m_module; }
  auto mod_raw() -> LLVMMod * { return m_module.get(); }
  auto has_main() const & -> const bool & { return m_has_main; }
  // This has to return by value.
  auto has_debug() {
    if (m_debug_ctx)
      return true;
    else
      return false;
  }

  auto word_type() -> LLVMType * { return m_word_type; }
  auto ptr_type() -> LLVMType * { return m_ptr_type; }
  auto byte_type() -> LLVMType * { return m_byte_type; }

  void finalize_debug() {
    assert(m_debug_ctx &&
           "Attempt to finalize debug information without a debug ctx.");
    m_debug_ctx->finalize();
  }

  // In lieu of a mutatable reference with has_main,
  // this function is (annoying, and) to be used to update the context,
  // upon visiting ASTFnDefn with an Eh main function.
  void alert_has_main() { m_has_main = true; }

  // ** DEBUG DELEGATES **
  // --> Easiest would be to just have the branch check in here.
  // --> but it does get a little gnarly with the method arguments.
  // ** I am not yet sure.

  // I'm not quite sure about how this should be handled.
  // All functions technically have the same internal type when it comes to
  // codegen, but for debugging it will be significantly less useful.
  //
  // -- It -might- be better to emit a separate signature for debugging
  //    purposes.
  //
  // -- Name mangling might have to be pushed further down:
  //    -- When looking at the program with gdb/gf2, the variable names
  //       aren't going to match the source code.
  //
  // ** It may be better to create a DTO that holds all parameter/variable
  //    information
  //
  // ** Kaleidoscope skips a lot of complexity by restricting everything to
  //    doubles. I cannot do this, lol.
  //
  void debug_prep_new_fn(const std::string &name, size_t line_no);
  // I'm not sure whether there's a "createLocalvariable" that would necessitate
  // this method be all that different from "createParametervariable."
  void debug_declare_auto_var(LLVMValue *val, const std::string &arg_name,
                              size_t line_no, ExprKind kind);

  // Not quite sure if this is needed for "extern statements".
  void debug_declare_extern_var();

  // This will -definitely- be needed for global variables.
  void debug_declare_global_var();

  // ** This should all happen in the debug_prep_new_fn method.
  //    Get rid of this method.
  // ** Given the different calling conventions, I'm not quite sure how
  //    this is going to end up being handled.
  void debug_declare_param(const std::string &arg_name, size_t arg_idx,
                           size_t line_no, ExprKind kind);

  void debug_emit_location(SourceLocation *loc) {
    if (m_debug_ctx) {
      m_debug_ctx->emit_location(loc, builder());
    }
  };

  // This -needs- to be accessed by ASTFnDefn (unfortunately).
  // It needs to pop the function scope after generating the function.
  void debug_clear_fn_scope() {
    if (m_debug_ctx) {
      m_debug_ctx->pop_fn_scope();
    }
  }

  void add_function(const std::string &name, LLVMFunction *fn) {
    m_named_fns[name] = fn;
  }

  // TODO: these should all emit a warning if the programmer
  // has duplicated the name of a function argument.
  // ** These do not have their own alloca and are passed in
  //    via an argument vector at the call site
  // ** To ensure "first-use" rule per most of the semantics
  // of this language, mangle the name again if there's a collision
  // after emitting the warning.
  void add_fn_arg(const std::string &name, LLVMValue *arg) {
    m_fn_args[name] = arg;
  }

  void add_auto(const std::string &name, LLVMAllocaInst *var) {
    m_named_auto[name] = var;
  }

  void add_auto(const std::string &name, LLVMAllocaInst *var, ExprKind kind) {
    m_named_auto[name] = var;
    m_auto_kind[name] = kind;
  }

  // "type" information for externs is known, except for
  // when linking with functions/libc.
  void add_extern(const std::string &name, LLVMValue *var, ExprKind kind) {
    m_named_extern[name] = var;
    m_extern_kind[name] = kind;
  }

  // If an extern identifier is defined within the module
  // but not before its used in an extrn statement,
  // it should still link--but its ExprKind information
  // gets lost.
  // --For the most part, it should be expected to still behave properly,
  //   but implicit pointer decay in rvalue expressions will not.
  // --If the address is required, use &id, otherwise it will assume
  //   it's a scalar and load the pointer.
  void add_foreign(const std::string &name, LLVMValue *var) {
    m_foreign[name] = var;
  }

  void add_visible_extern(const std::string &name, ExternIdKind kind) {
    m_visible_extern[name] = kind;
  }

  void add_goto_label(const std::string &name, LLVMBasicBlock *block) {
    m_named_bbs[name] = block;
  }

  void push_loop_context(const LoopContext &l_ctx) {
    m_loop_context_stack.push_back(l_ctx);
  }

  void pop_loop_context() {
    if (m_loop_context_stack.empty())
      assert(false && "Popping empty loop context stack.");
    m_loop_context_stack.pop_back();
  }

  void push_select_context(SelectContext s_ctx) {
    m_select_stack.push_back(s_ctx);
  }

  void update_select_context_current_case(int case_no) {
    if (m_select_stack.empty())
      assert(false && "Updating select context case with empty stack.");
    m_select_stack.back().case_no = case_no;
  }

  void pop_select_context() {
    if (m_select_stack.empty())
      assert(false && "Popping empty select context stack.");

    m_select_stack.pop_back();
  }

  LoopContext *loop_top() {
    if (m_loop_context_stack.empty()) {
      return nullptr;
    }
    return &m_loop_context_stack.back();
  }

  SelectContext *select_top() {
    if (m_select_stack.empty()) {
      return nullptr;
    }
    return &m_select_stack.back();
  }

  LLVMValue *get_fn_arg(const std::string &name) {
    auto it = m_fn_args.find(name);
    if (it != m_fn_args.end()) {
      return it->second;
    } else {
      return nullptr;
    }
  }

  LLVMAllocaInst *get_auto(const std::string &name) {
    auto it = m_named_auto.find(name);
    if (it != m_named_auto.end()) {
      return it->second;
    } else {
      return nullptr;
    }
  }

  // NOTE: these probably -should- be std::optional or similar,
  // but nullptr communicates pretty much the same thing.
  ExprKind *get_auto_kind(const std::string &name) {
    auto it = m_auto_kind.find(name);
    if (it != m_auto_kind.end()) {
      return &(it->second);
    } else {
      return nullptr;
    }
  }

  LLVMValue *get_extern(const std::string &name) {
    auto it = m_named_extern.find(name);
    if (it != m_named_extern.end()) {
      return it->second;
    } else {
      return nullptr;
    }
  }

  ExprKind *get_extern_kind(const std::string &name) {
    auto it = m_extern_kind.find(name);
    if (it != m_extern_kind.end()) {
      return &(it->second);
    } else {
      return nullptr;
    }
  }

  LLVMValue *get_foreign(const std::string &name) {
    auto it = m_foreign.find(name);
    if (it != m_foreign.end()) {
      return it->second;
    } else {
      return nullptr;
    }
  }

  // The idea here is to dereference and branch based on the storage kind to
  // know where to check.
  // Word -> get_extern
  // Fn -> check if it's in named functions;
  //   if not, generate an external linkage.
  //   Eh functions always have only two arguments (.Nargs, and .Arg),
  //     and thus should be very simple.
  //   (no header required, since this wasn't thing in Eh).
  //
  //   C functions are to be handled--there's a lot that can be done via
  //   type punning, but C's explicit typing makes this a lot more difficult.
  ExternIdKind *visible_extern_kind(const std::string &name) {
    auto it = m_visible_extern.find(name);
    if (it != m_visible_extern.end()) {
      return &(it->second);
    } else {
      return nullptr;
    }
  }

  LLVMFunction *get_function(const std::string &name) {
    auto it = m_named_fns.find(name);
    if (it != m_named_fns.end()) {
      return it->second;
    } else {
      return nullptr;
    }
  }

  LLVMBasicBlock *get_goto_block(const std::string &name) {
    auto it = m_named_bbs.find(name);
    if (it != m_named_bbs.end()) {
      return it->second;
    } else {
      return nullptr;
    }
  }

  void start_new_function() {
    clear_autovars();
    clear_extern_visibility();
    clear_goto_blocks();

    // Clear the function arguments table.
    m_fn_args.clear();

    // TODO: remove these asserts once inevitable bugs are stomped
    assert(m_select_stack.empty() &&
           "Select stack not empty on function clear.");
    assert(m_loop_context_stack.empty() &&
           "Loop context stack not empty on function clear.");
  }

  void clear_autovars() {
    m_named_auto.clear();
    m_auto_kind.clear();
  }

  void clear_extern_visibility() { m_visible_extern.clear(); }

  void clear_goto_blocks() { m_named_bbs.clear(); }

  LlvmIr extract_ir() && {
    return LlvmIr(std::move(m_ctx), std::move(m_module), std::move(m_tm));
  };

  LlvmIr extract_ir() & = delete;
};
