#pragma once
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/IR/DIBuilder.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>
#pragma GCC diagnostic pop
#include <cassert>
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

// ** Look at forward-declaring the classes here and moving everything to the
// implementation
//    class.
using LLVMDICompileUnit = llvm::DICompileUnit;
using LLVMDIBuilder = llvm::DIBuilder;
using LLVMBuilder = llvm::IRBuilder<>;
using LLVMDIType = llvm::DIType;
using LLVMDIScope = llvm::DIScope;
using LLVMMod = llvm::Module;

// This is just a simple pair-struct to hold the line-start and column-start
// from the parser.
// --> for adding debugging information and providing better error messages.

struct SourceLocation {
  size_t line;
  size_t col;
  SourceLocation(size_t li, size_t co) : line{li}, col{co} {}

  // Line/column come in from bison/flex as signed.
  SourceLocation(int li, int co) {
    // The line/column should never be negative unless I've set something weird.
    // --(i.e. -1 as a sentinel or similar).
    assert(li >= 0 && "Negative line number.");
    assert(co >= 0 && "Negative column number.");
    line = static_cast<size_t>(li);
    col = static_cast<size_t>(co);
  }
};

namespace llvm_dwarf {
class LlvmDebugCtx {
  std::unique_ptr<LLVMDIBuilder> m_di_builder;
  LLVMDICompileUnit *m_cu;
  LLVMDIType *m_word_type;
  LLVMDIType *m_ptr_type;
  LLVMDIType *m_byte_type;
  LLVMDIScope *m_current_scope;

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
  void push_fn_scope(LLVMDIScope *scope) { m_current_scope = scope; }
  void pop_fn_scope() { m_current_scope = nullptr; }
  // TODO: implement delegate methods for:
  // - Subprogram emission
  // - Variable declaration.
  void finalize();
};
} // namespace llvm_dwarf
