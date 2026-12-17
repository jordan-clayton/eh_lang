#include "codegen/debug_info.hpp"

namespace llvm_dwarf {
using namespace llvm::dwarf;
// --------------PRIVATE-------------------------

// This creates the debug "fn type" for an Eh function (per this
// implementation). The first two arguments are .Nargs (word), .Arg (ptr), then
// the remaining are assumed to be "word."
ll::DISubroutineType *LlvmDebugCtx::create_fn_type(size_t num_args) {
  // This is a "small-vector" optimization type that allocates for 8 elements
  // on the stack (8 seems like a reasonable choice here, and it's what's used
  // in kaleidoscope).
  //
  // Pushing more than 8 elements will result in this array being moved to the
  // heap.
  ll::SmallVector<ll::Metadata *, 8> element_types;

  // Push the return type as the first arg.
  element_types.push_back(m_word_type);
  // Push the first arg, .Narg
  element_types.push_back(m_word_type);
  // Push .Arg
  // ** I'm not sure whether this has to be "word" or ptr.
  // ** if it's wrong/errors out, swap to the word type.
  element_types.push_back(m_ptr_type);
  // Then push the remaining parameters to the element array.
  for (size_t i = 0; i < num_args; ++i) {
    element_types.push_back(m_word_type);
  }

  return m_di_builder->createSubroutineType(
      m_di_builder->getOrCreateTypeArray(element_types));
}

LLVMDIType *LlvmDebugCtx::get_array_type(size_t size) {
  auto it = m_array_type_cache.find(size);
  if (it != m_array_type_cache.end())
    return it->second;

  ll::DINodeArray sub = m_di_builder->getOrCreateArray(
      {m_di_builder->getOrCreateSubrange(0, size)});

  // Align-in-bits is set to 0 here to get gdb/lldb to use "natural" alignment.
  // If this causes issues, the alignment should be sizeof(uintptr_t) * 8 (I
  // believe).
  // **It can also be queried from a module's data layout.
  ll::DIType *arr_type = m_di_builder->createArrayType(
      size * sizeof(uintptr_t) * 8, 0, m_word_type, sub);
  m_array_type_cache[size] = arr_type;
  return arr_type;
}

// Strings are internally byte-arrays in this implementation,
// so they -can- be treated as their actual type.
LLVMDIType *LlvmDebugCtx::get_string_type(size_t size) {
  auto it = m_array_type_cache.find(size);
  if (it != m_array_type_cache.end())
    return it->second;

  ll::DINodeArray sub = m_di_builder->getOrCreateArray(
      {m_di_builder->getOrCreateSubrange(0, size)});

  // Align-in-bits is set to 0 here to get gdb/lldb to use "natural" alignment.
  // If this causes issues, the alignment should be sizeof(uintptr_t) * 8 (I
  // believe).
  // **It can also be queried from a module's data layout.
  ll::DIType *arr_type = m_di_builder->createArrayType(size * sizeof(char) * 8,
                                                       0, m_byte_type, sub);
  m_array_type_cache[size] = arr_type;
  return arr_type;
}

// --------------PUBLIC--------------------------
// Right now:
// isOptimized = false
//               ** this needs to remain false (I think) for the initial
//                  generation.
// flags = "" -> I'm not quite sure what flags might be necessary
// here. RV = 0
// --> this is "runtime version"
//
LlvmDebugCtx::LlvmDebugCtx(const fs::path &file_name, ll::Module &mod) {
  assert(!file_name.empty() && "Empty file in debug ctx.");
  m_di_builder = std::make_unique<ll::DIBuilder>(mod);
  m_cu = m_di_builder->createCompileUnit(
      DW_LANG_C,
      m_di_builder->createFile(file_name.filename().string(),
                               file_name.parent_path().string()),
      "Ehlang Compiler", false, "", 0);

  // Set the unit pointer.
  m_unit = m_di_builder->createFile(m_cu->getFilename(), m_cu->getDirectory());

  // These -technically- aren't real types in the language so much as they're
  // types used to replicate the semantics of the language.
  auto byte_size = 8;
  auto word_size = sizeof(uintptr_t) * byte_size;
  m_word_type = m_di_builder->createBasicType("word", word_size, DW_ATE_signed);
  m_ptr_type = m_di_builder->createPointerType(m_word_type, word_size);
  m_byte_type = m_di_builder->createBasicType("byte", byte_size, DW_ATE_signed);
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
    builder.SetCurrentDebugLocation(ll::DebugLoc());
    return;
  }
  // If we're in the global scope, don't emit the breakpoint,
  // since it's not possible to break--> and llvm is going to
  // loudly segfault or worse.
  if (!m_current_scope) {
    return;
  }

  ll::DIScope *scope = m_current_scope;

  builder.SetCurrentDebugLocation(
      ll::DILocation::get(scope->getContext(), loc->line, loc->col, scope));
}

LLVMDISubprogram *LlvmDebugCtx::emit_subprogram(const std::string &fn_name,
                                                llvm::StringRef link_name,
                                                size_t line_no,
                                                size_t num_args) {

  assert(m_unit && "DIFile unit was not set properly.");

  ll::DIScope *f_ctx = m_unit;

  auto fn_type = create_fn_type(num_args);

  ll::DISubprogram *sp = m_di_builder->createFunction(
      f_ctx, fn_name, link_name, m_unit, line_no, fn_type, line_no,
      ll::DINode::FlagPrototyped, ll::DISubprogram::SPFlagDefinition);

  // Since we've just created a subprogram DIE, it's assumed that
  // we're generating debug data for a function.  Set the sp as the current
  // scope in which we're generating debug info.
  m_current_scope = sp;
  return sp;
}

void LlvmDebugCtx::declare_ssa_param(ll::Value *arg,
                                     const std::string &arg_name,
                                     size_t arg_idx, int offset_from_argv,
                                     size_t line_no,
                                     ll::IRBuilder<> &ir_builder) {
  assert(m_current_scope && "Function scope not set in debug ctx.");
  assert(m_unit && "DIFile unit was not set properly.");

  auto loc = ll::DILocation::get(m_current_scope->getContext(), line_no, 0,
                                 m_current_scope);
  // -1, or any negative number here is being used as a sentinel to indicate
  // "this is arg/argv."
  if (offset_from_argv < 0) {
    // The local variable has to be pointer type if it's the argument vector.
    // NOTE: the arg counting for dwarf/debug is 1-based.
    ll::DILocalVariable *d = m_di_builder->createParameterVariable(
        m_current_scope, arg_name, arg_idx + 1, m_unit, line_no, m_ptr_type,
        true);
    m_di_builder->insertDbgValueIntrinsic(arg, d,
                                          m_di_builder->createExpression(), loc,
                                          ir_builder.GetInsertBlock());
  } else {
    // Otherwise, we have a function parameter that's named.
    // NOTE: the arg counting for dwarf/debug is 1-based.
    ll::DILocalVariable *d = m_di_builder->createParameterVariable(
        m_current_scope, arg_name, arg_idx + 1, m_unit, line_no, m_word_type,
        true);
    // Generate an expression for it.
    // This is (I think) how you basically say "this label is an offset from the
    // given value" DW_OP_plus_uconst is a stack operation to
    // offset: (offset_from_argv * sizeof(word) bytes.
    //
    // DW_OP_deref -> dereference the top of the expression stack.
    // SEE: https://llvm.org/docs/SourceLevelDebugging.html
    // for more on intrinsics.
    auto expr = m_di_builder->createExpression(
        {DW_OP_plus_uconst,
         static_cast<uint64_t>(offset_from_argv * sizeof(uintptr_t)),
         DW_OP_deref});

    m_di_builder->insertDbgValueIntrinsic(arg, d, expr, loc,
                                          ir_builder.GetInsertBlock());
  }
}
void LlvmDebugCtx::declare_alloca_param(ll::AllocaInst *arg,
                                        const std::string &arg_name,
                                        size_t arg_idx, size_t line_no,
                                        ll::IRBuilder<> &ir_builder) {
  assert(m_current_scope && "Function scope not set in debug ctx.");
  assert(m_unit && "DIFile unit was not set properly.");

  // Create the debug descriptor.
  ll::DILocalVariable *d = m_di_builder->createParameterVariable(
      m_current_scope, arg_name, arg_idx + 1, m_unit, line_no, m_word_type,
      true);

  // Insert a declare using the DILocalVariable.
  m_di_builder->insertDeclare(arg, d, m_di_builder->createExpression(),
                              ll::DILocation::get(m_current_scope->getContext(),
                                                  line_no, 0, m_current_scope),
                              ir_builder.GetInsertBlock());
}

// TODO: Refactor the signatures of these--
// The local and global variables need to have a mapping that sets their
void LlvmDebugCtx::declare_alloca_local(ll::AllocaInst *val,
                                        const std::string &var_name,
                                        DebugTypeInfo type_info, size_t line_no,
                                        size_t col,
                                        ll::IRBuilder<> &ir_builder) {
  assert(m_current_scope && "Function scope not set in debug ctx.");
  assert(m_unit && "DIFile unit was not set properly.");

  ll::DIType *type;
  switch (type_info.type) {
  case DebugType::Word: {
    type = m_word_type;
    break;
  }
  case DebugType::Array: {
    type = get_array_type(type_info.size);
    break;
  }
  case DebugType::String: {
    type = get_string_type(type_info.size);
    break;
  }
  }

  // I -think- this is correct. I'm not sure.
  // This needs testing.
  ll::DILocalVariable *d = m_di_builder->createAutoVariable(
      m_current_scope, var_name, m_unit, line_no, type, true);

  m_di_builder->insertDeclare(val, d, m_di_builder->createExpression(),
                              ll::DILocation::get(m_current_scope->getContext(),
                                                  line_no, col,
                                                  m_current_scope),
                              ir_builder.GetInsertBlock());
}

ll::DIGlobalVariableExpression *LlvmDebugCtx::declare_global_var(
    const std::string &var_name, LLVMStringRef link_name,
    DebugTypeInfo type_info, size_t line_no, bool is_extern_visible) {
  assert(m_unit && "DIFile unit was not set properly.");

  ll::DIType *type;
  switch (type_info.type) {
  case DebugType::Word: {
    type = m_word_type;
    break;
  }
  case DebugType::Array: {
    type = get_array_type(type_info.size);
    break;
  }
  case DebugType::String: {
    type = get_string_type(type_info.size);
    break;
  }
  }

  return m_di_builder->createGlobalVariableExpression(
      m_cu, var_name, link_name, m_unit, line_no, type, !is_extern_visible);
}

void LlvmDebugCtx::finalize() { m_di_builder->finalize(); }
} // namespace llvm_dwarf
