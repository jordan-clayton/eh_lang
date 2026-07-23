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

// This is to alleviate pointer-arithmetic and casting woes.
// Word = number,
// Pointer = Word pointer (default implied pointer)
// BytePointer = Strings/Byte indexing
// Byte = byte (needs casting when rvalue).
enum ExprKind { Word, Pointer, BytePointer, Byte };

struct LLVMExprCodegen {
  LLVMValue *val;
  ExprKind kind;
};

// Not sure yet for this: it can and probably should be pushed down in
// parsing/codegen.
// -> if an identifier is called(), then it's treated as a callable.
// -> it might be possible to be completely agnostic and treat it as an opaque
// ptr.
// -> need to look at this further..
enum class ExternIdKind { Word, Function };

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
class LlvmCodegenCtx {
  // Insofar as I know, there needs to be 1 ctx, 1 module per
  // thread.
  std::unique_ptr<LLVMCtx> m_ctx;
  std::unique_ptr<LLVMMod> m_module;
  std::unique_ptr<LLVMBuilder> m_builder;

  // GLOBAL:
  std::unordered_map<std::string, LLVMValue *> m_named_extern{};
  std::unordered_map<std::string, ExprKind> m_extern_kind{};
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

  // This might be better as an unordered hashset.
  // Only the names really need to be tracked, but it might make it easier
  // if some metadata is tracked.
  // --> or, maybe this should instead be an Auto/Extern to simplify lookups.
  // Not sure. May just as easily be removed.
  //
  // -->> I think an unordered set of names -is- the proper thing to do here.
  // -->> ASTExtern is most likely to default to treating unknown
  //      extern identifiers as "functions" and generate an extern function
  //      prototype.
  //
  // -->> If/when looking up visible externs as an identifier to load,
  //      there will not be a matching extern in the table, and thus will fail
  //      out as expected.
  std::unordered_map<std::string, ExternIdKind> m_visible_extern{};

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

  void clear_autovars() {
    m_named_auto.clear();
    m_auto_kind.clear();
  }

  void clear_extern_visibility() { m_visible_extern.clear(); }

  LlvmIr extract_ir() && {
    return LlvmIr(std::move(m_ctx), std::move(m_module));
  };

  LlvmIr extract_ir() & = delete;
};
