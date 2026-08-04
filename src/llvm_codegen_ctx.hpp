#pragma once
// This is used to get the machine target triple to set the
// data layout before generating IR.
// Since all integers and pointers are the same width
// --and that width is based on the target machine's pointer width,
// this needs to be specified before emitting IR.
// (or so I believe to be the case?).
#include "llvm_output.hpp"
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
#pragma GCC diagnostic pop
#include <memory>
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

namespace llvm {
class Value;
class Function;
class Module;
class LLVMContext;
class AllocaInst;
} // namespace llvm

using LLVMCtx = llvm::LLVMContext;
using LLVMBuilder = llvm::IRBuilder<>;
using LLVMMod = llvm::Module;
using LLVMValue = llvm::Value;
using LLVMFunction = llvm::Function;
using LLVMAllocaInst = llvm::AllocaInst;
using LLVMBasicBlock = llvm::BasicBlock;
using LLVMTargetMachine = llvm::TargetMachine;
using LLVMTargetOptions = llvm::TargetOptions;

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
class LlvmCodegenCtx {
  // Insofar as I know, there needs to be 1 ctx, 1 module per
  // thread.
  std::unique_ptr<LLVMCtx> m_ctx;
  std::unique_ptr<LLVMMod> m_module;
  std::unique_ptr<LLVMBuilder> m_builder;
  std::unique_ptr<LLVMTargetMachine> m_tm;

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
  bool m_has_main = false;

public:
  // TODO: either take in the compiler context with an index,
  // or:
  // - Take in filename as a path
  // - Take in a boolean for "generate debug"
  // ** if generate_debug, set a flag in the LlvmCodegenCtx
  // ** if MacOs, warn Dwarf version 2 only.
  // ** construct an optional LlvmDebugCtx
  LlvmCodegenCtx(const std::string &filename) {
    m_ctx = std::make_unique<LLVMCtx>();
    m_module = std::make_unique<LLVMMod>(filename, *m_ctx);
    m_builder = std::make_unique<LLVMBuilder>(*m_ctx);

    // Set the target triple and data layout.
    auto &triple = llvm_init::get_target_triple();
    auto &target = llvm_init::get_target();
    LLVMTargetOptions opt;
    // TODO: return to this once it's clear what these mean, lol.
    // --> these should probably be something stored in the CompilerContext and
    //     modified by tack-args.
    auto cpu = "generic";
    auto features = "";

    // I'm not 100% sure how clang does -fPIE, but PIC is fine--the linker
    // should link as a PIE.
    auto rm = llvm::Reloc::Model::PIC_;
    auto tm = target.createTargetMachine(triple, cpu, features, opt, rm);
    // Take ownership of the TargetMachine*
    m_tm = std::unique_ptr<LLVMTargetMachine>(std::move(tm));

    // Set the module's target triple.
    m_module->setTargetTriple(triple);
    // Set the module's data layout.
    // Since all integers have the same width as the pointer width,
    // this needs to be known before the IR gets generated.
    // --and, bonus, this stuff gets pre-set before all the optimization passes
    // and emission, so it doesn't need to be done again, as far as I know.
    m_module->setDataLayout(m_tm->createDataLayout());
  }

  auto builder() & -> LLVMBuilder & { return *m_builder; }
  auto ctx() & -> LLVMCtx & { return *m_ctx; }
  auto mod() & -> LLVMMod & { return *m_module; }
  auto mod_raw() -> LLVMMod * { return m_module.get(); }
  auto has_main() const & -> const bool & { return m_has_main; }

  // In lieu of a mutatable reference with has_main,
  // this function is (annoying, and) to be used to update the context,
  // upon visiting ASTFnDefn with an Eh main function.
  void alert_has_main() { m_has_main = true; }

  void add_function(const std::string &name, LLVMFunction *fn) {
    m_named_fns[name] = fn;
  }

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
