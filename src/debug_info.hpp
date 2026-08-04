#pragma once
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/IR/DIBuilder.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>
#pragma GCC diagnostic pop
#include <filesystem>
#include <memory>

// ** This -could- go in the llvm context.
// --otherwise, it'll need to be #included, since it's
//   required at codegen time.

// ** Apparently size_t is brought in transitively in <vector> and <string>
// (and probably) <memory>
// It is apparently recommended to use "size_type" over std::size_t, but...
// I don't know that I care enough. Size_t is easier to read and know.
// ** (there should probably be a using statement, but it's already exported in
// <memory>).
namespace fs = std::filesystem;
using DICompileUnit = llvm::DICompileUnit;
using DIBuilder = llvm::DIBuilder;
using LLVMBuilder = llvm::IRBuilder<>;
using DIType = llvm::DIType;
using DIScope = llvm::DIScope;
using LLVMMod = llvm::Module;

// This is just a simple pair-struct to hold the line-start and column-start
// from the parser.
// --> for adding debugging information and providing better error messages.

struct SourceLocation {
  size_t line;
  size_t col;
};

namespace llvm_dwarf {
class LlvmDebugCtx {
  std::unique_ptr<DIBuilder> m_di_builder;
  DICompileUnit *m_cu;
  DIType *m_word_type;
  DIType *m_ptr_type;
  DIType *m_byte_type;
  std::vector<DIScope *> m_lexical_blocks{};

public:
  LlvmDebugCtx() = delete;
  // This is -slightly- more correct,
  // but it should instead take in the CompilerContext to flag whether
  // isOptimized is true
  LlvmDebugCtx(const fs::path &file_name, LLVMMod &mod);
  // This unfortunately can't be std::optional<&> without reference_wrapper or
  // modern-er c++
  // -> just use a raw pointer.
  void emit_location(const SourceLocation *loc, LLVMBuilder &builder);
};
} // namespace llvm_dwarf
