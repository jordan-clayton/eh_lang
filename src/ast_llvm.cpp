// TODO: rest of LLVM includes.
#include "ast.hpp"
#include <cassert>
#include <llvm/IR/Constants.h>
#include <llvm/IR/Value.h>

// Remaining Codegen methods that need to be implemented are marked with
// TODO: ASTNode::codegen
// There are additional TODOs that need resolution, but for the most part
// the remaining nodes can be searched for relatively quickly.

// Token definitions for Binop/Unop are already included in ast.hpp
// --they're in ops.hpp if they need to be referenced.

using namespace llvm;
using Llctx = LlvmCodegenCtx;

//--------------GLOBAL---------------------------------
// TODO: ASTFnDefn::codegen
Value *ASTFnDefn::codegen(Llctx &ctx) { return nullptr; }

Value *ASTGlobalNumber::codegen(Llctx &ctx) {
  // Generate the codegen for the value.
  auto data = m_initial_value->codegen(ctx);
  // For sanity's sake, assert that data is type word.
  assert(data.kind == ExprKind::Word &&
         "Type invariant violated in ASTGlobalNumber codegen.");

  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);

  // Cast it to a Constant*:
  // this data can only be ConstantInt or GlobalVariable; both of which are
  // constant.
  Constant *init = static_cast<Constant *>(data.val);
  // Create the global variable
  auto g_num = new GlobalVariable(ctx.mod(), type, false,
                                  GlobalValue::ExternalLinkage, init, m_name);

  ctx.add_extern(m_name, g_num, ExprKind::Word);
  return g_num;
}

Value *ASTGlobalArray::codegen(Llctx &ctx) {
  // Perform the size tiebreak for the allocation
  auto size = std::max(m_size + 1, m_initial_values.size());

  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Bit-cast all pointer-types to Int, not the other way around.
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);

  // Handle the pointer-promotions at ASTWordDeref and similar.
  auto arr_type = ArrayType::get(type, size);

  auto arr_values = std::vector<Constant *>(size);
  for (size_t i = 0; i < m_initial_values.size(); ++i) {
    // Initializer lists can be of type: ASTNumber, ASTStringConst,
    // ASTGlobalIdentifier, Or a nested list: ASTExprList.
    //
    // ASTGlobalIdentifier's codegen just performs a symbol lookup
    // and returns ExprKind Pointer.
    // --The values for all globals decay to "pointer."
    //
    // ASTExprList is expected to be lowered to an anonymous array and return
    // "Pointer" as its expr kind. All Pointer types need to be constexpr cast
    // to integer.
    auto data = m_initial_values[i]->codegen(ctx);
    auto val = data.val;
    Constant *init_val;
    switch (data.kind) {
    case ExprKind::Word: {
      // ASTNumber evaluates with ExprKind::Word and is known to already be
      // constant.
      //  It can thusly just be pointer-cast.
      init_val = static_cast<Constant *>(val);
      break;
    }
    case ExprKind::Pointer:
    case ExprKind::BytePointer: {
      // For either of these, it's a global variable to a constant array,
      // bitcast the first element pointer to.
      init_val = ConstantExpr::getPtrToInt(static_cast<Constant *>(val), type);
      break;
    }
    default:
      assert(false &&
             "TODO:Fix parser.y, byte constants should never appear in "
             "global init lists.");
    }

    arr_values[i] = init_val;
  }

  // Emplace the remaining as null value.
  for (size_t i = m_initial_values.size(); i < size; ++i) {
    arr_values[i] = Constant::getNullValue(type);
  }

  Constant *init = ConstantArray::get(arr_type, arr_values);
  // Initialize the global variable.
  auto g_arr = new GlobalVariable(ctx.mod(), arr_type, false,
                                  GlobalValue::ExternalLinkage, init, m_name);
  ctx.add_extern(m_name, g_arr, ExprKind::Pointer);
  return g_arr;
}

// NOTE: It's a little bit clearer (and probably faster)
// to refactor the grammar and AST a bit.
// --There's no reason for m_initial_string to be ASTExpr, it can just be
//   either STRING_CONST token, or the empty string
//
// --TODO: Refactor parser.y and ASTGlobalString to take std::string for initial
//         string instead of ASTStringConst,
//         Then reduce the branch to just the size tiebreak and string resize.
Value *ASTGlobalString::codegen(Llctx &ctx) {
  // Perform the size tiebreak for the allocation
  size_t size;
  std::string str{};

  // If we don't have an initial string, just allocate m_size + 1 bytes.
  if (!m_initial_string) {
    size = m_size + 1;
  } else {
    // Otherwise we do have a string.
    assert(m_initial_string->type() == ASTType::ASTStringConst &&
           "Type invariant violated in ASTGlobalString.");

    // Dereference the node to unpack the value.
    auto ast_str = *static_cast<ASTStringConst *>(m_initial_string.get());
    // Copy the string over to str.
    str = ast_str.value();
    // Do the size tiebreak.
    // --> do str.size() + 1 here to make room for the null byte.
    size = std::max(m_size + 1, str.size() + 1);
  }

  // Resize the string to size, "size", so that the null byte(s) get
  // filled in properly.
  str.resize(size);

  // Create the global string.
  // Don't add null here -- they've already been added with the resize.
  auto data = ConstantDataArray::getString(ctx.ctx(), str, false);
  auto str_type = data->getType();

  auto g_str = new GlobalVariable(ctx.mod(), str_type, false,
                                  GlobalValue::ExternalLinkage, data, m_name);

  ctx.add_extern(m_name, g_str, ExprKind::BytePointer);
  return g_str;
}

// TODO: the semantics of this should actually be "first declared"
// rather than "extern var" vs "function".
//
// Could track modules/and let that be first lookup point.
// For now, this is fine.
//
// NOTE: it is perfectly cromulent to emplace a function pointer in the
// global Array.
//
//
// The grammar doesn't necessarily necessitate it to be the case that
// an identifier has to be a label.
// It just specifies that the identifier's "name" has to point to
// the first word of the function call.
//
// Since dereferencing: *a, and a[n] both result in a "name",
// it's interpreted to be such that function pointers
// stored in an array are callable.
//
LLVMExprCodegen ASTGlobalIdentifier::codegen(Llctx &ctx) {
  // Get the pointer value from the ctx global identifier tables.

  // These are all guaranteed to be Constant*, so they can be cast and then
  // PtrToInt in global arrays.
  auto val = ctx.get_extern(m_name);
  if (!val) {
    // Try the function table.
    val = ctx.get_function(m_name);
  }

  assert(val && "TODO: handle proper error message for identifier use before "
                "declare in ASTGlobalIdentifier.");

  LLVMExprCodegen ret;
  ret.val = val;
  ret.kind = ExprKind::Pointer;
  return ret;
}
//--------------EXPRESSIONS-----------------------------
//
// NOTE: Even though this is a valid lvalue in the ASTFnCall,
// I think it's probably smartest to avoid trying to emit
// ASTVariableExpr's codegen since it'll make the decision/lookup logic
// ludicrous.
//
// ** similarly for the Address operator -> this needs to be handled
// differently (i.e. don't CreateLoad/CreateGEP).
//
//
// TODO: factor out the top part of this method into a static function
// --The symbol table lookup behavior is identical to what's needed for
//   address-of unary codegen.
LLVMExprCodegen ASTVariableExpr::codegen(Llctx &ctx) {

  // See below: I'm not particularly enthused to the implementation
  // decisions thus far for how to resolve this.
  //
  // ** It may be better to wrap using std::optional, at least for ExprKind.
  // Rather than relying on nullptr to indicate "missing"
  //
  // ** or, return the iterator and do checking in codegen.
  auto foreign_kind = ExprKind::Foreign;

  // TODO: come back and correct this if there are semantics for how to resolve
  // autovars/extrns that have identical names
  // More research is required--at this time I haven't found explicit semantics
  // for naming conflicts.
  //
  // For now, let it be the case that in practice,
  // an auto var will always shadow an extern var.

  // NOTE: since extrns are Global pointers and not Alloca,
  // this has to be Value*
  Value *var = ctx.get_auto(m_name);
  auto kind = ctx.get_auto_kind(m_name);

  // If var is nullptr, then check extern.
  if (!var) {
    // First assert that they are -both- null
    // They should be either both pointing, or both null.
    assert(!kind && "Auto is null but kind is not in ASTVariableExpr codegen.");

    // Check for the ExternIdKind (to make sure it's visible).
    // --> TODO: revisit this after mild refactor.
    // -This -does not make sense- and is making the case checking
    // extremely wiggly.
    //
    // -ASTExtern has not yet been implemented.
    // Finish that before trying to correct this, as the obvious solution will
    // be made clearer.
    //
    auto extern_kind = ctx.visible_extern_kind(m_name);

    if (extern_kind) {
      // I'm not -completely- married to this decision yet--the foreign
      // identifier tracking may be eliminated, but for now I think it's
      // probably somewhat reasonable to keep here.

      // If it's local to the module, then check the local table.
      if (*extern_kind == ExternIdKind::Local) {
        // Check the extern table and set accordingly.
        // --> I think this might actually be incorrect; I'm not fully sure
        // here.
        var = ctx.get_extern(m_name);
        kind = ctx.get_extern_kind(m_name);
        // Otherwise, treat it as foreign linkage.
      } else {
        var = ctx.get_foreign(m_name);
        kind = &foreign_kind;
      }
    }
  }

  // Last try -> check functions and if it's there, treat as a word pointer.
  // There's no need to call GEP, since the address is the value.
  if (!var) {
    auto try_fn = ctx.get_function(m_name);

    // If it -is- a function, just return its address and let it be treated as a
    // pointer.
    if (try_fn) {
      LLVMExprCodegen ret;
      ret.val = try_fn;
      ret.kind = ExprKind::Pointer;
      return ret;
    }
  }

  if (!var) {

    // This indicates a use before declare issue, which is a semantic error.
    // (or a "wrote a function name instead of a variable-variable")
    //
    // This should -probably- still crash the program, but it could return
    // nullptr.
    // If this were a jit interpreter, then it would follow to just return
    // nullptr, but since this is AOT, I think crashing with an appropriate
    // errormessage (WITH location data and debug when I get there), is the
    // thing to do.
    assert(false && "TODO: handle error case for a null variable value in "
                    "ASTVariableExpr.");
  }

  // If this does not hold, there is an error in the implementation.
  // --> i.e. I forgot to add the kind when doing the codegen for one
  // of the 3 variable types.
  assert(kind &&
         "Null Kind pointer in ASTVariableExpr after valid var pointer.");

  // Handle the "Load" based on what the variable is.
  auto expr_kind = *kind;

  // Move this up here, since it's used in both pointers vs scalars.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();

  if (expr_kind == ExprKind::Word || expr_kind == ExprKind::Byte) {

    // Get the type and upcast.
    auto type = (expr_kind == ExprKind::Word)
                    ? static_cast<Type *>(Type::getIntNTy(ctx.ctx(), ptr_size))
                    : static_cast<Type *>(Type::getByte8Ty(ctx.ctx()));

    // Then we just use the builder to create a scalar word/byte/foreign ptr
    // load.
    auto val = ctx.builder().CreateLoad(type, var);
    // Construct a return value struct
    LLVMExprCodegen ret;
    ret.val = val;
    ret.kind = expr_kind;
    return ret;
  }

  // Otherwise, we have a pointer.
  Type *ptr_type;
  auto idx_type = Type::getIntNTy(ctx.ctx(), ptr_size);
  Type *type;

  // -> this branching here is -technically- unncessary
  // ExprKind::Foreign could also just be ExprKind::pointer
  // --I haven't decided on what to do there.
  if (expr_kind == ExprKind::Pointer || expr_kind == ExprKind::Foreign) {
    // WordPointers have the same type as the idx type,
    // which is the same size as the pointer type.
    //
    // For arbitrary foreign identifiers (functions/words/strings),
    // this just decays to the address of the first element
    // --string indexing doesn't actually matter here
    // --but what does matter is knowing that it is a pointer of some type for
    // dereferencing.
    type = idx_type;

    // I'm not sure whether to make expr_kind ExprKind::Pointer, or just leave
    // it and handle it elsewhere.
    // --ExprKind::Foreign may not remain anyway, since it has to be treated as
    // an opaque word pointer
    // --For now, and until I get to the point of cleanup, this will do.
    //
    // NOTE: this will need to be documented in-case someone wants to extrn an
    // external constant from another compiled module.
    // If they use a manifest import that just holds extrn constants, then
    // the tagged info is known and thus
    // there's no problem, but if they're not, the default is to assume it's a
    // pointer. And thus it will need to be dereferenced.
    //
    // B(and B-like)'s machinery was such that pointer variables were "cells",
    // such that -all- identifiers would first need to be loaded to -get- the
    // actual pointer address value (I believe) before doing any
    // indexing/dereferencing.
    // --This implementation skips that by decaying arrays/strings to the
    // pointer such that they can just be a GEP, introducing this rather
    // troublesome issue.
    //
    // Of what I'll be able to implement of the stdlib, I don't forsee this to
    // be much of an issue if there -are- scalars in the stdlib; these can be
    // resolved with a manifest that can eliminate the ambiguity.
    //
    // Since I'm working with a completely different linking model here,
    // this has to be a -best effort- sort of deal, or the alternative is to
    // adopt a B-style "memory cell that holds a pointer" which will result
    // in slower code and additional thinking overhead.
    expr_kind = ExprKind::Pointer;
  } else {
    // Byte pointers are i8;
    // This -technically- doesn't matter here, since the GEP is zero-indexed.
    type = Type::getInt8Ty(ctx.ctx());
  }

  auto zero = ConstantInt::get(idx_type, 0);

  // Get a pointer to the first element.
  // NOTE: the InBounds contract is not enforced by llvm.
  // An incorrect program indexing out of bounds is UB, and optimization passes
  // will make this difficult to differentiate between an implementation error
  // and a genuine program error.
  // --i.e. test on correct programs to make sure -this- works correctly.
  auto val = ctx.builder().CreateInBoundsGEP(type, var, {zero});
  LLVMExprCodegen ret;
  ret.val = val;
  ret.kind = expr_kind;
  return ret;
}

LLVMExprCodegen ASTExprList::codegen(Llctx &ctx) {
  auto size = m_exprs.size();
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // This deals exclusively in words.
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);

  auto arr_type = ArrayType::get(type, size);
  auto arr_values = std::vector<Constant *>(size);

  // NOTE: this is identical to ASTGlobalArray
  // --This -could- be factored into a function.
  for (size_t i = 0; i < m_exprs.size(); ++i) {

    // Same logic here as ASTGlobalArray:
    // Initializer lists can be of type: ASTNumber, ASTStringConst,
    // ASTGlobalIdentifier, Or a nested list: ASTExprList.
    // -- Since ASTExprList can be arbitrarily nested, ASTExprList can appear
    // recursively.
    //
    // ASTGlobalIdentifier's codegen just performs a symbol lookup
    // and returns ExprKind Pointer.
    // --The values for all globals decay to "pointer."
    //
    // ASTExprList is expected to be lowered to an anonymous array and return
    // "Pointer" as its expr kind. All Pointer types need to be constexpr cast
    // to integer.
    auto data = m_exprs[i]->codegen(ctx);
    auto val = data.val;
    Constant *init_val;
    switch (data.kind) {
    case ExprKind::Word: {
      // ASTNumber evaluates with ExprKind::Word and is known to already be
      // constant.
      //  It can thusly just be pointer-cast.
      init_val = static_cast<Constant *>(val);
      break;
    }
    case ExprKind::Pointer:
    case ExprKind::BytePointer: {
      // For either of these, it's a global variable to a constant array,
      // bitcast the first element pointer to.
      init_val = ConstantExpr::getPtrToInt(static_cast<Constant *>(val), type);
      break;
    }
    default:
      assert(false &&
             "TODO: Fix parser.y, byte constants should never appear in "
             "global init lists.");
    }

    arr_values[i] = init_val;
  }

  Constant *init = ConstantArray::get(arr_type, arr_values);
  auto anon_arr = new GlobalVariable(ctx.mod(), arr_type, true,
                                     GlobalValue::PrivateLinkage, init);

  // Same as ASTStringConst; don't treat the address as significant.
  // Just the constant values in the array.
  anon_arr->setUnnamedAddr(GlobalValue::UnnamedAddr::Global);

  // Prep the return struct
  LLVMExprCodegen ret;
  ret.val = anon_arr;
  ret.kind = ExprKind::Pointer;
  return ret;
}

// TODO: ASTBinop::codegen
LLVMExprCodegen ASTBinop::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
// TODO: ASTUnaryop::codegen
LLVMExprCodegen ASTUnaryop::codegen(Llctx &ctx) { return LLVMExprCodegen(); }

// NOTE: as mentioned above the InBounds contract is not enforced by llvm.
// An incorrect program indexing out of bounds is UB, and optimization passes
// will make this difficult to differentiate between an implementation error
// and a genuine program error.
// --i.e. test on correct programs first to make sure the implementation is
// correct.
//
// TODO: ASTWordDeref::codegen
LLVMExprCodegen ASTWordDeref::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
// TODO ASTStringDeref::codegen
LLVMExprCodegen ASTStringDeref::codegen(Llctx &ctx) {
  return LLVMExprCodegen();
}

// TODO ASTPreIncDec::codegen
LLVMExprCodegen ASTPreIncDec::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
// TODO ASTPostIncDec::codegen
LLVMExprCodegen ASTPostIncDec::codegen(Llctx &ctx) { return LLVMExprCodegen(); }

// TODO ASTFnCall::codegen --> slightly tricky, need to handle lvalues.
// -> promote ASTWordDeref to a pointer callable (IntToPtr).
// -> ASTVariableExpr -> needs to stick to function table lookups.
// ** Anything else should -never- ever be lvalue--this should probably be
// asserted for now, but it -should- be caught by the grammar in parsing.
LLVMExprCodegen ASTFnCall::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
LLVMExprCodegen ASTNumber::codegen(Llctx &ctx) {
  // Get the target's "word" size.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Get the LLVM repr for said word.
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);

  // Construct a ConstantInt -> All numbers are signed,
  // get(type, uint64_t value, IsSigned, ImplicitTrunc = false)
  auto val = ConstantInt::get(type, m_val, true, false);

  // Prep the return struct
  LLVMExprCodegen ret;
  ret.val = val;
  ret.kind = ExprKind::Word;
  return ret;
}

LLVMExprCodegen ASTByte::codegen(Llctx &ctx) {
  // NOTE: this requires llvm version >= 22.
  auto type = Type::getByte8Ty(ctx.ctx());

  auto val = ConstantByte::get(type, m_byte, true, false);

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

  // "The address is not semantically significant. Just the constant is."
  anon_arr->setUnnamedAddr(
      GlobalValue::UnnamedAddr::Global); // This lets the optimizer deduplicate

  // Prep the return struct
  LLVMExprCodegen ret;
  ret.val = anon_arr;
  ret.kind = ExprKind::BytePointer;
  return ret;
}

// ** Expect this to actually never "codegen"
//    -->ASTTwit is more than likely going to have to just
//       downcast and handle this manually.
//    -->It might actually be better to introduce clearer nodes
//       in the AST and use concrete types.
//    --> for now it's probably fine.
//
// ** TODO: resolve and come back to this
LLVMExprCodegen ASTTwitOp::codegen(Llctx &ctx) { return LLVMExprCodegen(); }

// TODO: ASTTernary::codegen
LLVMExprCodegen ASTTernary::codegen(Llctx &ctx) { return LLVMExprCodegen(); }
// -------------STATEMENTS-------------------------------
//
// NOTE: statements might make more sense to be void.
//    -- If these all end up returning nullptr (lol),
//    -- then switch the function signature.
Value *ASTAuto::codegen(Llctx &ctx) {
  // -> Loop through and codegen everything
  // -> Variable declarations are statements and update the symbol tables
  // accordingly.
  //
  // --> since these only happen within functions, there should always be a
  // basic block to get via the parent.

  for (auto &var : m_names) {
    assert(var && "Null pointer in ASTAuto node.");
    var->codegen(ctx);
  }
  return nullptr;
}
// TODO: ASTExtern::codegen -> this one is a little tricky
// --> not sure what/how I want to bother with this.
Value *ASTExtern::codegen(Llctx &ctx) { return nullptr; }
Value *ASTScalarVariable::codegen(Llctx &ctx) {
  // Create an alloca for a "word" at the beginning of the function block.
  // get the parent (function).
  auto fn = ctx.builder().GetInsertBlock()->getParent();
  // Declarations are separate from initialization, so just create the
  // entry-block alloca.

  // It would be lovely to just cop CreateEntryBlockAlloca from Kaleidoscope,
  // but the alloca need to be handled differently for each.

  // Create a temporary builder pointing to the top of the function
  auto tmp = IRBuilder<>(&(fn->getEntryBlock()), fn->getEntryBlock().begin());

  // Get the target's "word" size.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Get the LLVM repr for said word.
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);

  // Create the temp alloca.
  auto alloca = tmp.CreateAlloca(type, nullptr, m_name);

  // Push the alloca to the local auto symbol tables
  // -> store both the value and the kind.
  ctx.add_auto(m_name, alloca, ExprKind::Word);
  // This doesn't actually -need- to, nor probably should it get returned.
  // But until this is properly reasoned out, just return the alloca.
  return alloca;
}
Value *ASTArrayVariable::codegen(Llctx &ctx) {
  // Create an alloca for an array of words  at the beginning of the function
  // block. get the parent (function).
  auto fn = ctx.builder().GetInsertBlock()->getParent();

  auto tmp = IRBuilder<>(&(fn->getEntryBlock()), fn->getEntryBlock().begin());

  // Get the target's "word" size.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Get the LLVM repr for said word.
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);

  // Create the array type -> the size is allocated m_size + 1
  auto arr_type = ArrayType::get(type, m_size + 1);

  // Create the temp alloca.
  auto alloca = tmp.CreateAlloca(arr_type, nullptr, m_name);

  // Push the alloca to the local auto symbol tables
  // -> store both the value and the kind.
  ctx.add_auto(m_name, alloca, ExprKind::Pointer);
  // This doesn't actually -need- to, nor probably should it get returned.
  // But until this is properly reasoned out, just return the alloca.
  return alloca;
}

Value *ASTStringVariable::codegen(Llctx &ctx) {
  // To my knowledge, llvm uses i8* for its strings, so this
  // will effectively be an i8 array.

  auto fn = ctx.builder().GetInsertBlock()->getParent();
  auto tmp = IRBuilder<>(&(fn->getEntryBlock()), fn->getEntryBlock().begin());
  auto type = Type::getInt8Ty(ctx.ctx());
  auto arr_type = ArrayType::get(type, m_size + 1);
  auto alloca = tmp.CreateAlloca(arr_type, nullptr, m_name);
  // I'm not sure whether automatic strings have to be null-initialized or not.
  // TODO: come back to this after further research --> it's most likely
  // supposed to be left completely uninitialized to place responsibility
  // on the programmer.
  // If not, and it should be null-initialized, uncomment these few lines
  // auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // // Get the LLVM repr for said word.
  // auto size_type = Type::getIntNTy(ctx.ctx(), ptr_size);
  // auto size = ConstantInt::get(size_type, m_size + 1);
  // tmp.CreateMemSet(alloca, ConstantInt::get(type, 0), size, MaybeAlign(1));

  ctx.add_auto(m_name, alloca, ExprKind::BytePointer);
  // This doesn't actually -need- to, nor probably should it get returned.
  // But until this is properly reasoned out, just return the alloca.
  return alloca;
}

// TODO: remaining codegen.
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
