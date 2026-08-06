#include "debug_info.hpp"

using namespace llvm;
using namespace llvm::dwarf;

namespace llvm_dwarf {
// Right now:
// isOptimized = false
//               ** this needs to remain false (I think) for the initial
//                  generation.
// flags = "" -> I'm not quite sure what flags might be necessary
// here. RV = 0
// --> this is "runtime version"
//
LlvmDebugCtx::LlvmDebugCtx(const fs::path &file_name, Module &mod) {
  m_di_builder = std::make_unique<DIBuilder>(mod);
  m_cu = m_di_builder->createCompileUnit(
      DW_LANG_C,
      m_di_builder->createFile(file_name.filename().string(),
                               file_name.parent_path().string()),
      "Ehlang Compiler", false, "", 0);

  // These -technically- aren't real types in the language so much as they're
  // types used to replicate the semantics of the language.
  m_word_type =
      m_di_builder->createBasicType("word", sizeof(uintptr_t), DW_ATE_signed);

  m_ptr_type = m_di_builder->createPointerType(m_word_type, sizeof(uintptr_t));
  m_byte_type =
      m_di_builder->createBasicType("byte", sizeof(char), DW_ATE_signed);
}

// This is mostly copped from kaleidoscope.
// --> since functions only have function scope,
//     there should probably only be function + global scope.
// ** i.e. rename m_lexical_blocks to something clearer.
// ** take in the SourceLocation *loc by pointer.
//
//    *If -not- generating debug info, supply nullptr
//
//    *Otherwise, supply the address of the SourceLocation living in the ast
//    node.
// ** (This still has to be added to the AST).
void LlvmDebugCtx::emit_location(const SourceLocation *loc,
                                 LLVMBuilder &builder) {
  if (!loc) {
    builder.SetCurrentDebugLocation(DebugLoc());
    return;
  }

  // Since the only two scopes in this language are fn and global,
  // there isn't a need for a stack.
  // m_cu is "global scope"
  DIScope *scope = (m_current_scope) ? m_current_scope : m_cu;

  builder.SetCurrentDebugLocation(
      DILocation::get(scope->getContext(), loc->line, loc->col, scope));
}

void LlvmDebugCtx::finalize() { m_di_builder->finalize(); }
} // namespace llvm_dwarf
