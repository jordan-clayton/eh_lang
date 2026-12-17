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

#include "codegen/debug_info.hpp"
#include "compiler/optimization_level.hpp"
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

// NOTE: these are getting a little crusty with all the codegen/debug
// information
// ** They're also declared in multiple spots, which is not ideal.
// The type information is still fine and these should take precedence
// regardless, But it's an indication that these should probably exist within
// some sort of single header.
//
// Look into organizing this a bit more nicely once the precompiled header moves
// along.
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
using LLVMDISubprogram = llvm::DISubprogram;
using LLVMDIGve = llvm::DIGlobalVariableExpression;
using LLVMStringRef = llvm::StringRef;
using LLVMInstruction = llvm::Instruction;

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

// Promotions should happen when an address is assigned to a word.
// Demotions should happen when a word/byte are assigned to a word.
// Promoted pointers should:
//  -Force GEP address calculations (pointer arithmetic) in +/- binops
//  -Promote other words when they're assigned to them
//  -Be treated as pointers in indexing/dereferencing
//
// This is to alleviate pointer-arithmetic and casting woes.
// Word = number,
// Pointer = Word pointer (default implied pointer)
// BytePointer = Strings/Byte indexing
// Byte = byte (needs casting when rvalue).
// Foreign = unknown, treat as a word-pointer.
// Promoted = Number that's assumed to hold an address.
// Unknown => most likely a foreign function, has to be resolved
// by the Node that holds the expr as one of its operands.
enum ExprKind {
  Word,
  Pointer,
  BytePointer,
  Function,
  Byte,
  Foreign,
  Promoted,
  Unknown
};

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
  fs::path m_file_path;

  LlvmIr(std::unique_ptr<LLVMCtx> ctx, std::unique_ptr<LLVMMod> mod,
         std::unique_ptr<LLVMTargetMachine> tm, fs::path file_path)
      : m_ctx{std::move(ctx)}, m_module{std::move(mod)}, m_tm{std::move(tm)},
        m_file_path{std::move(file_path)} {}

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
  // This is used for finalizers to take in a copy and transform it for the
  // output file path.
  auto in_file() const & -> const fs::path & { return m_file_path; }

  fs::path consume_file_path() & = delete;
  // The finalizer needs to rip out the path after finalizing.
  fs::path consume_file_path() && { return std::move(m_file_path); }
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
class LlvmCodegenCtx {

  fs::path m_file_path;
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

  // INSERTION
  LLVMInstruction *m_last_entry;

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
  // ** NOTE: adding autovars expects AllocaInst* when -adding- to the table.
  // However: to support doing silly (but legal) things like incrementing an
  // auto array or string, this is swapped to LLVMValue*
  std::unordered_map<std::string, LLVMValue *> m_named_auto{};
  std::unordered_map<std::string, ExprKind> m_auto_kind{};

  // CLOBBERS:
  // To be able to emulate bad decisions like: arr++ and such,
  // a shadow alloca needs to be created in case of uses like:
  // while ( *(arr++)) or while (*(str++))
  // (the latter is highly discouraged, since it advances by word.)
  std::unordered_map<std::string, std::string> m_shadowed{};

  // EXTERN VISIBILITY:
  // -> this -may- just be able to be a hashset.
  std::unordered_map<std::string, ExternIdKind> m_visible_extern{};

  // LABEL/GOTO:
  std::unordered_map<std::string, LLVMBasicBlock *> m_named_bbs{};

  // LOOP CONTEXT (nested next/break stmts)
  std::vector<LoopContext> m_loop_context_stack{};

  // SELECT STACK (nested select cases)
  std::vector<SelectContext> m_select_stack{};

  // BRANCH STACK (select or if/else)
  // This is (assumed to be) a bitfield to serve as a stack of bits;
  //  -When entering branching control flow, this gets a bit pushed to
  //   the stack to indicate the current level of nesting in control flow
  //  -It's used for tracking whether to implicitly promote/demote words
  //   to pointers during assignment.
  std::vector<bool> m_branch_stack{};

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

  // WARNINGS
  bool m_emit_warnings;
  // DEBUG SYMBOLS
  std::optional<LlvmDebugCtx> m_debug_ctx;
  SizeOpt m_size_opt;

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

  LlvmCodegenCtx(fs::path file_path, bool debug = false,
                 bool emit_warnings = false, SizeOpt size_opt = SizeOpt::None);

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
  auto size_opt() const & -> const SizeOpt & { return m_size_opt; }

  auto last_entry_inst() -> LLVMInstruction * { return m_last_entry; }
  void set_last_entry_inst(LLVMInstruction *inst) { m_last_entry = inst; }
  auto entry_builder() -> LLVMBuilder {
    auto fn = m_builder->GetInsertBlock()->getParent();
    assert(fn && "Attempting to declare variable without a function.");
    // If there is no "last entry point"
    // Start from the beginning of the function.
    if (!m_last_entry) {
      return LLVMBuilder(&(fn->getEntryBlock()), fn->getEntryBlock().begin());
    }
    // Otherwise, get the last known alloca.
    return LLVMBuilder(&(fn->getEntryBlock()),
                       std::next(m_last_entry->getIterator()));
  }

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
  LLVMDISubprogram *debug_emit_subprogram(const std::string &ast_name,
                                          LLVMStringRef link_name,
                                          size_t line_no, size_t num_args);

  void debug_declare_ssa_param(LLVMValue *arg, const std::string &arg_name,
                               size_t arg_idx, int offset_from_argv,
                               size_t line_no);

  void debug_declare_alloca_param(LLVMAlloca *arg, const std::string &arg_name,
                                  size_t arg_idx, size_t line_no);

  // I'm not sure whether there's a "createLocalvariable" that would necessitate
  // this method be all that different from "createParametervariable."
  void debug_declare_auto_var(LLVMAlloca *var, const std::string &var_name,
                              DebugTypeInfo type_info, size_t line_no,
                              size_t col);

  LLVMDIGve *debug_declare_global_var(const std::string &var_name,
                                      LLVMStringRef link_name,
                                      DebugTypeInfo type_info, size_t line_no,
                                      bool is_extern_visible);

  LLVMDIGve *debug_declare_foreign_var(const std::string &var_name,
                                       LLVMStringRef link_name, size_t line_no);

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

  // TODO: these should all emit a warning if the programmer
  // has duplicated the name of a function argument.
  // ** These do not have their own alloca and are passed in
  //    via an argument vector at the call site
  // ** To ensure "first-use" rule per most of the semantics
  // of this language, mangle the name again if there's a collision
  // after emitting the warning.
  //
  // ** Right now, this problem is just silently avoided,
  //    which is -historically correct-, but makes debugging difficult.
  //
  // ** I think it's fine to emit a small warning about what's going to happen,
  //    since this language's semantics are a lot different than modern
  //    languages.
  //
  // ** NOTE: the fallback_name could be derived implicitly from the
  //    function value pointer, but in-case the implementation decision
  //    changes, this is left as an argument.
  void add_function(const std::string &mangled, const std::string &fn_name,
                    const std::string &fallback_name, LLVMFunction *fn,
                    size_t line, size_t col);

  void add_fn_arg(const std::string &mangled, const std::string &arg_name,
                  const std::string &fallback_name, LLVMValue *arg, size_t line,
                  size_t col);

  // Autos can only be defined in an auto statement, which has
  // type information baked into the grammar.
  void add_auto(const std::string &mangled, const std::string &var_name,
                const std::string &fallback_name, LLVMAllocaInst *var,
                ExprKind kind, size_t line, size_t col);

  // The alloca for this has to be done before calling this function.
  void add_shadow(const std::string &mangled, const std::string &new_name,
                  ExprKind kind) {
    m_shadowed[mangled] = new_name;
    m_auto_kind[mangled] = kind;
  }

  // This may continue to be helpful.
  bool is_shadowed(const std::string &mangled) {
    if (m_shadowed.find(mangled) != m_shadowed.end())
      return true;
    return false;
  }

  std::string *get_shadow_name(const std::string &mangled) {
    auto it = m_shadowed.find(mangled);
    if (it != m_shadowed.end())
      return &(it->second);
    return nullptr;
  }

  // "type" information for externs is known, except for
  // when linking with functions/libc.
  // ** NOTE: functions and externs could also check
  //    the opposite table for additional redefinitions.
  // ** Per the specification, these do -technically- collide
  //    even if in a modern context, those collisions are artificial
  //
  // ** TODO: decide on what to do about this and refactor accordingly.
  void add_extern(const std::string &mangled, const std::string &var_name,
                  const std::string &fallback_name, LLVMValue *var,
                  ExprKind kind, size_t line, size_t col);

  // These are from extern statements where a name has been used
  // before declared/or is completely foreign to the module.
  // ** This implementation assumes undeclared extern storage are foreign
  //    and pushes the problem to the linker.
  //
  // ** It's not possible for this to have a "first-use" only problem
  //    representation.
  //    It will end up being the same getOrInsert pointer returned from llvm,
  //    so there are no collisions.
  //
  // ** Duplicate foreign identifiers in an extern statement get warned in
  //    add visible extern.
  void add_foreign(const std::string &name, LLVMValue *var) {
    m_foreign[name] = var;
  }

  // This cannot possibly be foreign vs in module,
  // but a duplicated identifier should still be warned.
  void add_visible_extern(const std::string &mangled, const std::string &name,
                          ExternIdKind kind, size_t line, size_t col);

  void add_goto_label(const std::string &label_name,
                      const std::string &fallback_name, LLVMBasicBlock *block,
                      size_t line, size_t col);

  // Swap the variable ExprKind
  // TODO: maybe just return a boolean here and let the error information
  // be composed at the call site.
  // -> if using result, take -in- the node's actual name/location data.
  bool promote_to_pointer(const std::string &mangled) {
    // If it's autovar
    if (m_auto_kind.find(mangled) != m_auto_kind.end()) {
      // Double-check that this is either Promoted or Word
      {
        auto kind = m_auto_kind[mangled];
        assert((kind == ExprKind::Word || kind == ExprKind::Promoted) &&
               "Tried to promote an existing auto pointer.");
      }
      m_auto_kind[mangled] = ExprKind::Promoted;
      return true;
    }
    // Otherwise, try extrnvar
    if (m_extern_kind.find(mangled) != m_extern_kind.end()) {
      // Double-check that this is either Promoted or Word
      {
        auto kind = m_extern_kind[mangled];
        assert((kind == ExprKind::Word || kind == ExprKind::Promoted) &&
               "Tried to promote an existing extern pointer.");
      }
      m_extern_kind[mangled] = ExprKind::Promoted;
    }

    return false;
  }

  // -> if using result, take -in- the node's actual name/location data.
  bool demote_to_word(const std::string &mangled) {
    // If it's autovar
    if (m_auto_kind.find(mangled) != m_auto_kind.end()) {

      // Double-check that this is either Promoted or Word
      {
        auto kind = m_auto_kind[mangled];
        assert((kind == ExprKind::Word || kind == ExprKind::Promoted) &&
               "Tried to demote an existing pointer.");
      }
      m_auto_kind[mangled] = ExprKind::Word;
      return true;
    }
    // Otherwise, try extrnvar
    if (m_extern_kind.find(mangled) != m_extern_kind.end()) {
      // Double-check that this is either Promoted or Word
      {
        auto kind = m_extern_kind[mangled];
        assert((kind == ExprKind::Word || kind == ExprKind::Promoted) &&
               "Tried to demote an existing extern pointer.");
      }
      m_extern_kind[mangled] = ExprKind::Word;
    }

    return false;
  }

  void push_loop_context(const LoopContext &l_ctx) {
    m_loop_context_stack.push_back(l_ctx);
  }

  void pop_loop_context() {
    assert(!m_loop_context_stack.empty() &&
           "Popping empty loop context stack.");
    m_loop_context_stack.pop_back();
  }

  void push_select_context(SelectContext s_ctx) {
    m_select_stack.push_back(s_ctx);
  }

  void update_select_context_current_case(int case_no) {
    assert(!m_select_stack.empty() &&
           "Updating select context case with empty stack.");
    m_select_stack.back().case_no = case_no;
  }

  void pop_select_context() {
    assert(!m_select_stack.empty() && "Popping empty select context stack.");

    m_select_stack.pop_back();
  }

  void push_branch_context() { m_branch_stack.push_back(true); }
  bool in_branch_context() { return !m_branch_stack.empty(); }
  void pop_branch_context() {
    assert(!m_branch_stack.empty() && "Popping empty select context stack");
    m_branch_stack.pop_back();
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

  LLVMValue *get_auto(const std::string &name) {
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

    // TODO: decide whether to leave these here.
    // These are invariants that need to hold for the implementation to be
    // correct.
    assert(m_select_stack.empty() &&
           "Select stack not empty on function clear.");
    assert(m_loop_context_stack.empty() &&
           "Loop context stack not empty on function clear.");
    assert(m_branch_stack.empty() &&
           "Branch stack not empty on function clear.");
  }

  void clear_autovars() {
    m_named_auto.clear();
    m_auto_kind.clear();
    m_shadowed.clear();
    m_last_entry = nullptr;
  }

  void clear_extern_visibility() { m_visible_extern.clear(); }

  void clear_goto_blocks() { m_named_bbs.clear(); }

  void emit_warning(size_t line, size_t col, const std::string &message);
  void emit_warning(const std::string &message);

  // Sad path for codegen should pull the path out
  // to compose a full error.
  // *** TODO: revisit this once SourceLocation holds the input filename
  // *** Codegen and the rest of the pipeline are expected to be parallelized
  //     in batches when linking, to support better optimization
  fs::path extract_path() & = delete;
  fs::path extract_path() && { return std::move(m_file_path); }

  // Happy path for codegen pulls out an LlvmIr
  LlvmIr extract_ir() && {
    return LlvmIr(std::move(m_ctx), std::move(m_module), std::move(m_tm),
                  std::move(m_file_path));
  };

  LlvmIr extract_ir() & = delete;
};
