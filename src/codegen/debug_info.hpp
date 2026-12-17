#pragma once
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/IR/DIBuilder.h>
#include <llvm/IR/IRBuilder.h>
#include <llvm/IR/Module.h>
#pragma GCC diagnostic pop
#include "common/ns_aliases.hpp"
#include <cassert>
#include <filesystem>
#include <memory>
#include <unordered_map>

// ** This -could- go in the llvm context.
// --otherwise, it'll need to be #included, since it's
//   required at codegen time.

// ** Apparently size_t is brought in transitively in <vector> and <string>
// (and probably) <memory>
// It is apparently recommended to use "size_type" over std::size_t, but...
// I don't know that I care enough. Size_t is easier to read and know.
// ** (there should probably be a using statement, but it's already exported in
// <memory>).

// ** Look at forward-declaring the classes here and moving everything to the
// implementation
//    class.
using LLVMDICompileUnit = llvm::DICompileUnit;
using LLVMDIBuilder = llvm::DIBuilder;
using LLVMBuilder = llvm::IRBuilder<>;
using LLVMDIType = llvm::DIType;
using LLVMDIScope = llvm::DIScope;
using LLVMDIFile = llvm::DIFile;
using LLVMMod = llvm::Module;
using LLVMValue = llvm::Value;
using LLVMDISubprogram = llvm::DISubprogram;
using LLVMDISubroutineType = llvm::DISubroutineType;
using LLVMValue = llvm::Value;
using LLVMAlloca = llvm::AllocaInst;
using LLVMStringRef = llvm::StringRef;
using LLVMDIGve = llvm::DIGlobalVariableExpression;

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

enum class DebugType {
  Word,
  Array,
  String,
};

struct DebugTypeInfo {
  DebugType type;
  size_t size;
  DebugTypeInfo() : type{DebugType::Word}, size{0} {};
  DebugTypeInfo(DebugType t) : type{t}, size{0} {}
  DebugTypeInfo(DebugType t, size_t s) : type{t}, size{s} {}
};

namespace llvm_dwarf {
class LlvmDebugCtx {
  std::unique_ptr<LLVMDIBuilder> m_di_builder{};
  LLVMDICompileUnit *m_cu = nullptr;
  LLVMDIType *m_word_type = nullptr;
  LLVMDIType *m_byte_type = nullptr;
  LLVMDIType *m_ptr_type = nullptr;
  LLVMDIFile *m_unit = nullptr;
  LLVMDIScope *m_current_scope = nullptr;
  std::unordered_map<size_t, LLVMDIType *> m_array_type_cache{};
  std::unordered_map<size_t, LLVMDIType *> m_string_type_cache{};

  LLVMDISubroutineType *create_fn_type(size_t num_args);

  LLVMDIType *get_array_type(size_t size);
  LLVMDIType *get_string_type(size_t size);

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

  // Fn-Name is the "name" that lives in the AST
  // link_name is the mangled name -> pull this from the llvm function
  // object.
  LLVMDISubprogram *emit_subprogram(const std::string &fn_name,
                                    LLVMStringRef link_name, size_t line_no,
                                    size_t num_args);

  // NOTE: use -1 as offset_from_argv to indicate the "arg" variable.
  void declare_ssa_param(LLVMValue *arg, const std::string &arg_name,
                         size_t arg_idx, int offset_from_argv, size_t line_no,
                         LLVMBuilder &ir_builder);

  void declare_alloca_param(LLVMAlloca *arg, const std::string &arg_name,
                            size_t arg_idx, size_t line_no,
                            LLVMBuilder &ir_builder);

  void declare_alloca_local(LLVMAlloca *var, const std::string &var_name,
                            DebugTypeInfo type_info, size_t line_no, size_t col,
                            LLVMBuilder &ir_builder);

  LLVMDIGve *declare_global_var(const std::string &var_name,
                                LLVMStringRef link_name,
                                DebugTypeInfo type_info, size_t line_no,
                                bool is_extern_visible);

  void finalize();
};
} // namespace llvm_dwarf
