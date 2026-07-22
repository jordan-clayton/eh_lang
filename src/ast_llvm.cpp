// TODO: rest of LLVM includes.
#include "ast.hpp"
#include <llvm/IR/Constants.h>
#include <llvm/IR/Value.h>
// Token definitions for Binop/Unop are already included in ast.hpp
// --they're in ops.hpp

using namespace llvm;
using Llctx = LlvmCodegenCtx;

// GLOBAL
Value *ASTFnDefn::codegen(Llctx &ctx) { return nullptr; }
Value *ASTGlobalNumber::codegen(Llctx &ctx) { return nullptr; }
Value *ASTGlobalArray::codegen(Llctx &ctx) { return nullptr; }
Value *ASTGlobalString::codegen(Llctx &ctx) { return nullptr; }
//--------------EXPRESSIONS-----------------------------
LLVMExprCodegen ASTVariableExpr::codegen(Llctx &ctx) {
  return LLVMExprCodegen();
}
LLVMExprCodegen ASTExprList::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
LLVMExprCodegen ASTBinop::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
LLVMExprCodegen ASTUnaryop::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
LLVMExprCodegen ASTWordDeref::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
LLVMExprCodegen ASTStringDeref::codegen(Llctx &ctx) {
  return LLVMExprCodegen();
}
LLVMExprCodegen ASTPreIncDec::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
LLVMExprCodegen ASTPostIncDec::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
LLVMExprCodegen ASTFnCall::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
LLVMExprCodegen ASTNumber::codegen(Llctx &ctx) {
  // Get the target's "word" size.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Get the LLVM repr for said word.
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);

  // Construct a ConstantInt -> All numbers are signed,
  // get(type, uint64_t value, IsSigned, ImplicitTrunc)
  // ** the above get method (with ImplicitTruncation = false) is only
  // in llvm 22+
  //
  // Since ASTNumber holds size_t, this -shouldn't- be a problem.
  // ** there may be some issues wrt C++ implicit conversions,
  //    but that's a bridge to be crossed later.
  auto val = ConstantInt::get(type, m_val, true);

  // Prep the return struct
  LLVMExprCodegen ret;
  ret.val = val;
  ret.kind = ExprKind::Word;
  return ret;
}
LLVMExprCodegen ASTByte::codegen(Llctx &ctx) {
  // If using llvm >=23, ConstantByte and ByteType are available.
  // For now, i8 is the fallback.
  auto type = Type::getInt8Ty(ctx.ctx());
  // All bytes are still considered signed for arithmetic.
  auto val = ConstantInt::get(type, m_byte, true);

  // Prep the return struct
  LLVMExprCodegen ret;
  ret.val = val;
  // Kind is set to byte to trigger bitcasts.
  // Adding a byte to a word is legal, so the rhs needs to be
  // cast and sign-extended before the add.
  ret.kind = ExprKind::Byte;
  return ret;
}

// I -think-? This is correct?  I'm not sure.
// Expect to have to return to this.
// Private Linkage here to keep all interned string constants that aren't
// ASTGlobalString within the current translation unit.
// ASTGlobalString needs to be handled differently.
LLVMExprCodegen ASTStringConst::codegen(Llctx &ctx) {
  // This creates a constant string array to be
  // emplaced in the global ".data" section
  auto data = ConstantDataArray::getString(ctx.ctx(), m_value, true);
  auto str_type = data->getType();
  // NOTE: not sure about ".lit" -> might be better to leave blank so its
  // internal name is the string literal.
  //
  // ** this has to be on the heap--apparently llvm will deallocate it whence
  // it's attached to a module.
  auto anon_arr = new GlobalVariable(
      ctx.mod(),                   // Reference to the given module
      str_type,                    // The internal string type for this target,
      true,                        // isConstant => read only
      GlobalValue::PrivateLinkage, // PrivateLinkage => only visible in module.
                                   // ExternalLinkage => visible outside module
      data,                        // The actual interned string ptr.
      "" // The name-> right now is just left to default.
  );

  anon_arr->setUnnamedAddr(
      GlobalValue::UnnamedAddr::Global); // This lets the optimizer deduplicate
                                         // strings

  // Get the target's "word" size.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Get the LLVM repr for said word.
  auto num_type = Type::getIntNTy(ctx.ctx(), ptr_size);
  // Create a zero index.
  auto zero = ConstantInt::get(num_type, 0, false);
  // ** GEP uses 2 indices to have to compute the address.
  //  -- pointers like this one in llvm are "pointers-to-pointers"
  //  -- the first offeset is always 0 for a single pointer
  //  (unless it -is- actually referring to list of pointers)
  //  -- the second offset is for the offset from the actual pointer.
  Constant *indices[] = {zero, zero};

  // Create an LLVM ConstantExpr for the address.
  // GetElementPointer (GEP) computes the address before a load/store.
  auto val =
      ConstantExpr::getInBoundsGetElementPtr(str_type, anon_arr, indices);

  // Prep the return struct
  LLVMExprCodegen ret;
  ret.val = val;
  ret.kind = ExprKind::BytePointer;
  return ret;
}

// ** Expect this to actually never "codegen"
//    -->ASTTwit is more than likely going to have to just
//       downcast and handle this manually.
//    -->It might actually be better to introduce clearer nodes
//       in the AST and use concrete types.
//    --> for now it's probably fine.
LLVMExprCodegen ASTTwitOp::codegen(Llctx &ctx) { return LLVMExprCodegen(); }

LLVMExprCodegen ASTTernary::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
// -------------STATEMENTS-------------------------------
Value *ASTAuto::codegen(Llctx &ctx) { return nullptr; }
Value *ASTExtern::codegen(Llctx &ctx) { return nullptr; }
Value *ASTScalarVariable::codegen(Llctx &ctx) { return nullptr; }
Value *ASTArrayVariable::codegen(Llctx &ctx) { return nullptr; }
Value *ASTStringVariable::codegen(Llctx &ctx) { return nullptr; }
Value *ASTGoto::codegen(Llctx &ctx) { return nullptr; }
Value *ASTLabel::codegen(Llctx &ctx) { return nullptr; }
Value *ASTReturn::codegen(Llctx &ctx) { return nullptr; }
Value *ASTIf::codegen(Llctx &ctx) { return nullptr; }
Value *ASTFor::codegen(Llctx &ctx) { return nullptr; }
Value *ASTWhile::codegen(Llctx &ctx) { return nullptr; }
Value *ASTRepeat::codegen(Llctx &ctx) { return nullptr; }
Value *ASTLoopControl::codegen(Llctx &ctx) { return nullptr; }
Value *ASTWordSelect::codegen(Llctx &ctx) { return nullptr; }
Value *ASTWordCase::codegen(Llctx &ctx) { return nullptr; }
Value *ASTStringSelect::codegen(Llctx &ctx) { return nullptr; }
Value *ASTStringCase::codegen(Llctx &ctx) { return nullptr; }
Value *ASTDefaultCase::codegen(Llctx &ctx) { return nullptr; }
Value *ASTTwit::codegen(Llctx &ctx) { return nullptr; }
Value *ASTInterruptControl::codegen(Llctx &ctx) { return nullptr; }
Value *ASTStatementList::codegen(Llctx &ctx) { return nullptr; }
Value *ASTNop::codegen(Llctx &ctx) { return nullptr; }
Value *ASTExpressionStatement::codegen(Llctx &ctx) { return nullptr; }
