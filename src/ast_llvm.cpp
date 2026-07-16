// TODO: rest of LLVM includes.
#include <llvm/IR/Value.h>

#include "ast.hpp"
// Token definitions for Binop/Unop are already included in ast.hpp
// --they're in ops.hpp

using namespace llvm;

// TODO: implement codegen.

Value *ASTFnDefn::codegen() { return nullptr; }
Value *ASTGlobalNumber::codegen() { return nullptr; }
Value *ASTGlobalArray::codegen() { return nullptr; }
Value *ASTGlobalString::codegen() { return nullptr; }
Value *ASTVariableExpr::codegen() { return nullptr; }
Value *ASTExprList::codegen() { return nullptr; }
Value *ASTBinop::codegen() { return nullptr; }
Value *ASTUnaryop::codegen() { return nullptr; }
Value *ASTWordDeref::codegen() { return nullptr; }
Value *ASTStringDeref::codegen() { return nullptr; }
Value *ASTPreIncDec::codegen() { return nullptr; }
Value *ASTPostIncDec::codegen() { return nullptr; }
Value *ASTFnCall::codegen() { return nullptr; }
Value *ASTNumber::codegen() { return nullptr; }
Value *ASTByte::codegen() { return nullptr; }
Value *ASTStringConst::codegen() { return nullptr; }
Value *ASTTwitOp::codegen() { return nullptr; }
Value *ASTTernary::codegen() { return nullptr; }
Value *ASTAuto::codegen() { return nullptr; }
Value *ASTExtern::codegen() { return nullptr; }
Value *ASTScalarVariable::codegen() { return nullptr; }
Value *ASTArrayVariable::codegen() { return nullptr; }
Value *ASTStringVariable::codegen() { return nullptr; }
Value *ASTGoto::codegen() { return nullptr; }
Value *ASTLabel::codegen() { return nullptr; }
Value *ASTReturn::codegen() { return nullptr; }
Value *ASTIf::codegen() { return nullptr; }
Value *ASTFor::codegen() { return nullptr; }
Value *ASTWhile::codegen() { return nullptr; }
Value *ASTRepeat::codegen() { return nullptr; }
Value *ASTLoopControl::codegen() { return nullptr; }
Value *ASTWordSelect::codegen() { return nullptr; }
Value *ASTWordCase::codegen() { return nullptr; }
Value *ASTStringSelect::codegen() { return nullptr; }
Value *ASTStringCase::codegen() { return nullptr; }
Value *ASTDefaultCase::codegen() { return nullptr; }
Value *ASTTwit::codegen() { return nullptr; }
Value *ASTInterruptControl::codegen() { return nullptr; }
Value *ASTStatementList::codegen() { return nullptr; }
Value *ASTNop::codegen() { return nullptr; }
Value *ASTExpressionStatement::codegen() { return nullptr; }
