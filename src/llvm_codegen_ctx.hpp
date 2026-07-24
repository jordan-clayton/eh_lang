#pragma once
#include <llvm/IR/Function.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Instructions.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/IR/Value.h>
#include <memory>
#include <string>
#include <unordered_map>

// TODO: add remaining llvm headers if/where necessary.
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
//
//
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
  std::unique_ptr<LLVMMod> m_mod;

  LlvmIr(std::unique_ptr<LLVMCtx> ctx, std::unique_ptr<LLVMMod> mod)
      : m_ctx{std::move(ctx)}, m_mod{std::move(mod)} {}

public:
  LlvmIr() = delete;

  friend class LlvmCodegenCtx;
};

// At the moment there isn't a need to construct template cls/inheritance
// hierarchies. If, at some point, this compiler supports different
// architectures, then this can be refactored to be more flexible.
//
//
// * this could be refactored into a visitor, but then that would make
// retrieving the data more difficult than I care to deal with;
// * A function return is much easier and clearer.
// ---
// TODO: Bring in an IterStack or a std::stack/std::vector for
//       loopblock context.
//
// TODO: Create a small pair-struct to hold BB* for "break" and "next"
//       (continue) to jump to for loop control.
class LlvmCodegenCtx {
  // Insofar as I know, there needs to be 1 ctx, 1 module per
  // thread.
  std::unique_ptr<LLVMCtx> m_ctx;
  std::unique_ptr<LLVMMod> m_module;
  std::unique_ptr<LLVMBuilder> m_builder;

  // GLOBAL:
  std::unordered_map<std::string, LLVMValue *> m_named_extern{};
  std::unordered_map<std::string, ExprKind> m_extern_kind{};

  // FOREIGN:
  // --> These are all treated as ptr.
  // --> In expressions, the pointer arithmetic is equivalent
  //     to a WordPointer offset.
  //
  // --> This may disappear if it's completely unnecessary.
  std::unordered_map<std::string, LLVMValue *> m_foreign{};

  // This could probably be just Value*(?) but only functions should be in this
  // table.
  //
  // m_named_functions here is intended to hold a pointer to functions which
  // have already been compiled.
  // (It can also be looked up using the module, but that's likely to be rather
  // slow.).
  std::unordered_map<std::string, LLVMFunction *> m_named_fns{};

  // LOCAL:
  std::unordered_map<std::string, LLVMAllocaInst *> m_named_auto{};
  std::unordered_map<std::string, ExprKind> m_auto_kind{};

  // EXTERN VISIBILITY:
  // -> this -may- just be able to be a hashset.
  std::unordered_map<std::string, ExternIdKind> m_visible_extern{};

  // LABEL/GOTO:
  std::unordered_map<std::string, LLVMBasicBlock *> m_named_bbs{};

public:
  LlvmCodegenCtx(const std::string &filename) {
    m_ctx = std::make_unique<LLVMCtx>();
    m_module = std::make_unique<LLVMMod>(filename, *m_ctx);
    m_builder = std::make_unique<LLVMBuilder>(*m_ctx);
  }

  auto builder() & -> LLVMBuilder & { return *m_builder; }
  auto ctx() & -> LLVMCtx & { return *m_ctx; }
  auto mod() & -> LLVMMod & { return *m_module; }
  auto mod_raw() -> LLVMMod * { return m_module.get(); }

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

  void add_visible_extern(const std::string &name, ExternIdKind kind) {
    // ---> TODO: migrate this comment to ASTExtern; this should just record
    // info.
    //
    // TODO: handle symbol table lookup to determine -what- the identifier
    // "name" refers to -> and store its metadata in the map.
    //
    // e.g. Lookup module externvars,
    //      - If it's in there, look up the type and emplace it in map.
    //
    //      Lookup named functions (in-case it's already used somewhere else)
    //      - If it's in there, emplace the type info in the map.
    //
    //      --If both of these fail, -assume- it's a function and generate
    //      linkage
    //
    //      --c stdlib functions -can- be looked up using llvm afaik,
    //        arbitrary c will require type information to link properly :<
    //
    //      ** I'm still not sure how to handle this.
    //      ** perhaps the easiest way is to enforce an entry point wrapper
    //      function with the Eh function signature.
    //
    // --->

    m_visible_extern[name] = kind;
  }

  void add_goto_label(const std::string &name, LLVMBasicBlock *block) {
    m_named_bbs[name] = block;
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
  }

  void clear_autovars() {
    m_named_auto.clear();
    m_auto_kind.clear();
  }

  void clear_extern_visibility() { m_visible_extern.clear(); }

  void clear_goto_blocks() { m_named_bbs.clear(); }

  LlvmIr extract_ir() && {
    return LlvmIr(std::move(m_ctx), std::move(m_module));
  };

  LlvmIr extract_ir() & = delete;
};
