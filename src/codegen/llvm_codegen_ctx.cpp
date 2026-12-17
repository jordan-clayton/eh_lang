#include "codegen/llvm_codegen_ctx.hpp"
#include "codegen/llvm_init.hpp"
#include "common/errors.hpp"

void LlvmCodegenCtx::add_function(const std::string &mangled,
                                  const std::string &fn_name,
                                  const std::string &fallback_name,
                                  LLVMFunction *fn, size_t line, size_t col) {
  if (m_named_fns.find(mangled) != m_named_fns.end()) {
    emit_warning(line, col,
                 "Function: " + fn_name +
                     " already defined. Only first declaration will be used "
                     "on invocation.");
    m_named_fns[fallback_name] = fn;

    return;
  }
  m_named_fns[mangled] = fn;
}

void LlvmCodegenCtx::add_fn_arg(const std::string &mangled,
                                const std::string &arg_name,
                                const std::string &fallback_name,
                                LLVMValue *arg, size_t line, size_t col) {
  if (m_fn_args.find(mangled) != m_fn_args.end()) {
    emit_warning(line, col,
                 "Parameter: " + arg_name +
                     " already defined. Only first declaration will be used.");
    m_fn_args[fallback_name] = arg;
    return;
  }
  m_fn_args[mangled] = arg;
}

void LlvmCodegenCtx::add_auto(const std::string &mangled,
                              const std::string &var_name,
                              const std::string &fallback_name,
                              LLVMAllocaInst *var, ExprKind kind, size_t line,
                              size_t col) {
  if (m_named_auto.find(mangled) != m_named_auto.end()) {
    emit_warning(line, col,
                 "Variable: " + var_name +
                     " already defined. Only first declaration will be used.");
    m_named_auto[fallback_name] = var;
    m_auto_kind[fallback_name] = kind;
    return;
  }
  m_named_auto[mangled] = var;
  m_auto_kind[mangled] = kind;
}

void LlvmCodegenCtx::add_extern(const std::string &mangled,
                                const std::string &var_name,
                                const std::string &fallback_name,
                                LLVMValue *var, ExprKind kind, size_t line,
                                size_t col) {
  if (m_named_extern.find(mangled) != m_named_extern.end()) {
    emit_warning(line, col,
                 "Identifier: " + var_name +
                     " already defined. Only first declaration will be used.");

    m_named_extern[fallback_name] = var;
    m_extern_kind[fallback_name] = kind;
    return;
  }

  m_named_extern[mangled] = var;
  m_extern_kind[mangled] = kind;
}

void LlvmCodegenCtx::add_visible_extern(const std::string &mangled,
                                        const std::string &name,
                                        ExternIdKind kind, size_t line,
                                        size_t col) {
  if (m_visible_extern.find(mangled) != m_visible_extern.end()) {
    emit_warning(line, col,
                 "Duplicate identifier: " + name + " in extrn statement.");
  }
  m_visible_extern[mangled] = kind;
}

void LlvmCodegenCtx::add_goto_label(const std::string &label_name,
                                    const std::string &fallback_name,
                                    LLVMBasicBlock *block, size_t line,
                                    size_t col) {
  if (m_named_bbs.find(label_name) != m_named_bbs.end()) {
    emit_warning(
        line, col,
        "Label: " + label_name +
            "already defined. Only the first will be used during GOTO.");
    m_named_bbs[fallback_name] = block;
    return;
  }
  m_named_bbs[label_name] = block;
}

LlvmCodegenCtx::LlvmCodegenCtx(fs::path file_path, bool debug,
                               bool emit_warnings, SizeOpt size_opt)
    : m_file_path{std::move(file_path)}, m_emit_warnings{emit_warnings},
      m_size_opt{size_opt} {

  m_ctx = std::make_unique<LLVMCtx>();
  m_module = std::make_unique<LLVMMod>(m_file_path.string(), *m_ctx);
  m_builder = std::make_unique<LLVMBuilder>(*m_ctx);

  // Set the target triple and data layout.
  auto &triple = llvm_init::get_target_triple();
  auto &target = llvm_init::get_target();
  ll::TargetOptions opt;

  // TODO: return to this once it's clear what these mean, lol.
  // --> these should probably be something stored in the CompilerContext and
  //     modified by tack-args.
  // --> Since LLVM can target different target-triples, this
  //     compiler should also allow that.

  auto cpu = "generic";
  auto features = "";

  // I'm not 100% sure how clang does -fPIE, but PIC is fine--the linker
  // should link as a PIE.
  auto rm = ll::Reloc::Model::PIC_;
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

  if (debug) {
    // Add the debug info version
    m_module->addModuleFlag(ll::Module::Warning, "Debug Info Version",
                            ll::DEBUG_METADATA_VERSION);

    // Handle MACOS -> see kaleidoscope ch 9
    if (llvm::Triple(llvm::sys::getProcessTriple()).isOSDarwin()) {
      // Darwin kernel only supports dwarf2.
      m_module->addModuleFlag(llvm::Module::Warning, "Dwarf Version", 2);
    }

    // This is only taken in by const reference, since the information
    // kinda gets shared between both the Llvm context and the debug builder.
    // ** i.e. don't care too much about this.
    m_debug_ctx = LlvmDebugCtx(m_file_path, *m_module);
  }

  // Set the member types.
  auto ptr_size = m_module->getDataLayout().getPointerSizeInBits();
  m_word_type = ll::Type::getIntNTy(*m_ctx, ptr_size);
  m_byte_type = ll::Type::getInt8Ty(*m_ctx);
  m_ptr_type = ll::PointerType::get(*m_ctx, 0);
}

LLVMDISubprogram *
LlvmCodegenCtx::debug_emit_subprogram(const std::string &ast_name,
                                      LLVMStringRef link_name, size_t line_no,
                                      size_t num_args) {

  if (!m_debug_ctx) {
    return nullptr;
  }

  return m_debug_ctx->emit_subprogram(ast_name, link_name, line_no, num_args);
}

void LlvmCodegenCtx::debug_declare_ssa_param(LLVMValue *arg,
                                             const std::string &arg_name,
                                             size_t arg_idx,
                                             int offset_from_argv,
                                             size_t line_no) {
  if (m_debug_ctx) {
    m_debug_ctx->declare_ssa_param(arg, arg_name, arg_idx, offset_from_argv,
                                   line_no, builder());
  }
}

void LlvmCodegenCtx::debug_declare_alloca_param(ll::AllocaInst *arg,
                                                const std::string &arg_name,
                                                size_t arg_idx,
                                                size_t line_no) {

  if (m_debug_ctx) {
    m_debug_ctx->declare_alloca_param(arg, arg_name, arg_idx, line_no,
                                      builder());
  }
}

void LlvmCodegenCtx::debug_declare_auto_var(ll::AllocaInst *var,
                                            const std::string &var_name,
                                            DebugTypeInfo type_info,
                                            size_t line_no, size_t col) {
  if (m_debug_ctx) {
    m_debug_ctx->declare_alloca_local(var, var_name, type_info, line_no, col,
                                      builder());
  }
}

// Technically is_extern_visible is always true (afaik),
// for this language, so this could probably just be removed from the signature
// and call sites.
ll::DIGlobalVariableExpression *LlvmCodegenCtx::debug_declare_global_var(
    const std::string &var_name, LLVMStringRef link_name,
    DebugTypeInfo type_info, size_t line_no, bool is_extern_visible) {

  if (!m_debug_ctx) {
    return nullptr;
  }
  return m_debug_ctx->declare_global_var(var_name, link_name, type_info,
                                         line_no, is_extern_visible);
}

ll::DIGlobalVariableExpression *LlvmCodegenCtx::debug_declare_foreign_var(
    const std::string &var_name, LLVMStringRef link_name, size_t line_no) {

  if (!m_debug_ctx) {
    return nullptr;
  }

  // It's the same function as a known global variable,
  // except it's always assumed to be non-pointer (i.e. word type),
  // and it's always extern visible.
  // ** I'm not sure whether this actually has to be
  return m_debug_ctx->declare_global_var(var_name, link_name, {}, line_no,
                                         true);
}

void LlvmCodegenCtx::emit_warning(size_t line, size_t col,
                                  const std::string &message) {
  if (!m_emit_warnings) // Skip warning if warnings are turned off.
    return;
  // Qualify the name here to avoid collisions with the class method,
  // (or change the class method name).
  errors::emit_warning(m_file_path.filename().string(), line, col, message);
}

void LlvmCodegenCtx::emit_warning(const std::string &message) {
  if (!m_emit_warnings)
    return;
  errors::emit_warning(m_file_path.filename().string(), message);
}
