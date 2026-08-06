#include "llvm_codegen_ctx.hpp"
#include "llvm_output.hpp"

using namespace llvm;

LlvmCodegenCtx::LlvmCodegenCtx(const fs::path &file_name, bool debug) {
  m_ctx = std::make_unique<LLVMCtx>();
  m_module = std::make_unique<LLVMMod>(file_name.string(), *m_ctx);
  m_builder = std::make_unique<LLVMBuilder>(*m_ctx);

  // Set the target triple and data layout.
  auto &triple = llvm_init::get_target_triple();
  auto &target = llvm_init::get_target();
  TargetOptions opt;
  // TODO: return to this once it's clear what these mean, lol.
  // --> these should probably be something stored in the CompilerContext and
  //     modified by tack-args.
  auto cpu = "generic";
  auto features = "";

  // I'm not 100% sure how clang does -fPIE, but PIC is fine--the linker
  // should link as a PIE.
  auto rm = Reloc::Model::PIC_;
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
    // Handle MACOS -> see kaleidoscope ch 9
    if (llvm::Triple(llvm::sys::getProcessTriple()).isOSDarwin()) {
      // Darwin kernel only supports dwarf2.
      m_module->addModuleFlag(llvm::Module::Warning, "Dwarf Version", 2);
    }

    m_debug_ctx = LlvmDebugCtx(file_name, *m_module);
  }

  // Set the member types.
  auto ptr_size = m_module->getDataLayout().getPointerSizeInBits();
  m_word_type = Type::getIntNTy(*m_ctx, ptr_size);
  m_byte_type = Type::getInt8Ty(*m_ctx);
  m_ptr_type = PointerType::get(*m_ctx, 0);
}

// I'm not quite sure whether this should purely be a delegate method
// ** if that's the case, move the definition back to the header if it's simple.
void debug_prep_new_fn(const std::string &name, size_t line_no) {}
void debug_declare_auto_var(LLVMValue *val, const std::string &arg_name,
                            size_t line_no, ExprKind kind) {}

void debug_declare_extern_var() {}

void debug_declare_global_var() {}

void debug_declare_param(const std::string &arg_name, size_t arg_idx,
                         size_t line_no, ExprKind kind) {}
