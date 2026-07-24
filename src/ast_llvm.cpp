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

// TODO: look at removing BytePointer from ExprKind
// if someone supplies a byte-pointer to a binop, the correct thing to
// do by the language is to offset it in words anyway.
//
// Function/Foreign/Word/String are all just pointer.
// The byte-name{n} operator is the only way to get byte ptr arithmetic.

using namespace llvm;
using Llctx = LlvmCodegenCtx;

// ------------- UTILITY ------------------------------

// The name conflict resolution isn't really specified and I cannot find a
// lot which would clarify how to implement this.
//
// The function/external is defined to be "first use", and so this will
// eventually need something clever to produce that.
//
// For now, lookups are auto -> (visible) extern -> functions

static std::pair<Value *, ExprKind> lookup_addr(Llctx &ctx,
                                                const std::string &name) {
  // Autovars
  {
    auto var = ctx.get_auto(name);
    if (var) {
      // This will segfault on nullptr kind.
      // This should -always- be expected to dereference, and if it doesn't,
      // I've got a bug to fix.
      return {var, *ctx.get_auto_kind(name)};
    }
  }

  // Externs
  {
    auto ext_kind = ctx.visible_extern_kind(name);
    // ASTExpr (is TODO) performs a lookup within the module and
    // resorts to foreign linkage if the identifier doesn't exist.
    //
    if (ext_kind) {
      if (*ext_kind == ExternIdKind::Local) {
        auto var = ctx.get_extern(name);
        assert(var && "ExternKind local recorded but no extern in table.");
        return {var, *ctx.get_extern_kind(name)};
      }
      auto var = ctx.get_foreign(name);
      assert(var && "Externkind foreign recorded but no extern in table.");
      return {var, ExprKind::Foreign};
    }
  }

  {
    auto fn = ctx.get_function(name);
    if (fn) {
      return {fn, ExprKind::Function};
    }
  }

  // This may not necessarily be an error -> it could be an implicit
  // link with a foreign function.
  // --It must therefore be left up to the caller of this function to resolve
  // the ambiguity.
  return {nullptr, ExprKind::Unknown};
}

// TODO: refactor all statement pairs here to just use the fncall.
Type *get_word_type(Llctx &ctx) {
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  return Type::getIntNTy(ctx.ctx(), ptr_size);
}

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

LLVMExprCodegen ASTVariableExpr::codegen(Llctx &ctx) {
  // Perform the lookup
  auto pair = lookup_addr(ctx, m_name);
  // If it's unknown, then this is considered a semantic violation
  // since this codegen is called up during rvalue evaluation.
  LLVMExprCodegen ret;
  ret.kind = pair.second;
  switch (pair.second) {
  case ExprKind::Word: {
    // Create a word load.
    auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
    auto type = Type::getIntNTy(ctx.ctx(), ptr_size);
    ret.val = ctx.builder().CreateLoad(type, pair.first);
    break;
  }
  case ExprKind::Byte: {
    // Create a byte load.
    auto type = Type::getInt8Ty(ctx.ctx());
    ret.val = ctx.builder().CreateLoad(type, pair.first);
    break;
  }
  case ExprKind::Unknown: {
    assert(false && "TODO: proper error handling for use-before-declare.");
  }
  default:
    // Pointer(/Function)/BytePointer/Foreign/ all just return the address.
    // A foreign extern identifier is -assumed- to be a word,
    // but is only evaluated as such in an rvalue context.
    {
      ret.val = pair.first;
      break;
    }
  }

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
      assert(false && "TODO: Fix parser.y, byte/foreign/unknown constants "
                      "should never appear in "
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
//
// TODO: factor out the bulk of this, up to the GEP
// into another method that can be called.
// Codegen finishes off the loading, but
//
// the address operator/PreIncDec need to be able to get the address.

Value *ASTWordDeref::address(Llctx &ctx) {
  // Get the dereferencing type for the GEP and the load.
  // TODO: this could probably be factored into a utility function,
  // since it's used pretty much everywhere.
  // Get the target's "word" size.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Get the LLVM repr for said word.
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);

  // Evaluate both halves
  auto rhs = m_rhs->codegen(ctx);
  auto lhs = m_lhs->codegen(ctx);

  // Check which half is the absolute pointer.
  // If -both- are pointer, pick the LHS.

  // For foreign identifiers that -are- pointers,
  // I think it has to be the case that if the address is required,
  // it should have to be &id, specifically.
  bool rhs_has_ptr = false;
  switch (rhs.kind) {
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    rhs_has_ptr = true;
    break;
  }
  case ExprKind::Foreign: {
    // Create a load instruction.
    rhs.val = ctx.builder().CreateLoad(type, rhs.val);
    rhs.kind = ExprKind::Word;
  }
  case ExprKind::Function:
    assert(
        false &&
        "TODO: Handle error when trying to supply fn address in array deref.");
  default:
    break;
  }

  // If the lhs has a foreign identifier -used- on the lhs,
  // it can be assumed to -be- a pointer only if the rhs isn't a pointer.
  bool lhs_has_ptr = false;
  switch (lhs.kind) {
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    lhs_has_ptr = true;
    break;
  }

  case ExprKind::Foreign: {
    // If the rhs a constant value, then assume a foreign identifier
    // is being used as a pointer here.
    // If it's -not-, then, it gets loaded as a scalar.
    lhs_has_ptr = !rhs_has_ptr;
    // If the lhs is decided to not be a pointer, it needs to be loaded.
    if (!lhs_has_ptr) {
      lhs.val = ctx.builder().CreateLoad(type, lhs.val);
      lhs.kind = ExprKind::Word;
    }
  }

  case ExprKind::Function:
    assert(
        false &&
        "TODO: Handle error when trying to supply fn address in array deref.");
  default:
    break;
  }

  // For storing the GEP
  Value *addr;

  // RHS and only rhs has ptr
  if (!lhs_has_ptr && rhs_has_ptr) {
    addr = ctx.builder().CreateInBoundsGEP(type, rhs.val, lhs.val);
  } // Otherwise: either lhs & rhs, lhs, or neither have ptr.
    // treat the lhs as the abs pointer.
    // (supplying two words is UB).
  else {
    // If the lhs is not a pointer, promote it to one with a bitcast.
    // NOTE: this behavior does need to be documented.
    // For cases where a pointer is stored in a word array, it's
    // not known whether the stored word is actually a pointer.
    // These need to be on the LHS of the expression.
    // i.e. cases like 1[arr[n]], when arr[n] dereferences to another pointer
    //      have to be written arr[n][1] to work out correctly.
    //      It's not possible without a type system, or bidirectional
    //      address-symbol mapping (which would be ludicrous) to be
    //      able to resolve that ambiguity.
    Value *ptr;
    if (!lhs_has_ptr) {
      auto ptr_type = ctx.builder().getPtrTy();
      ptr = ctx.builder().CreateIntToPtr(lhs.val, ptr_type);
    } else {
      ptr = lhs.val;
    }

    addr = ctx.builder().CreateInBoundsGEP(type, ptr, rhs.val);
  }

  return addr;
}

LLVMExprCodegen ASTWordDeref::codegen(Llctx &ctx) {
  // Get the dereferencing type for the GEP and the load.
  // TODO: this could probably be factored into a utility function,
  // since it's used pretty much everywhere.
  // Get the target's "word" size.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Get the LLVM repr for said word.
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);

  auto addr = address(ctx);

  // Create the load
  auto load = ctx.builder().CreateLoad(type, addr);

  // The load produces a "Word" as far as this array dereference is concerned.
  // See above NOTE.
  LLVMExprCodegen ret;
  ret.val = load;
  ret.kind = ExprKind::Word;
  return ret;
}
// TODO ASTStringDeref::codegen
LLVMExprCodegen ASTStringDeref::codegen(Llctx &ctx) {

  // Get the dereferencing type.
  auto type = Type::getInt8Ty(ctx.ctx());

  // Get the Word dereferncing type in-case one of the sides is foreign
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  auto word_type = Type::getIntNTy(ctx.ctx(), ptr_size);

  // Some of this can probably be factored out, since the behavior
  // is similar to the ASTWordDeref and the GEP only differs on type.

  // Evaluate both halves
  auto rhs = m_rhs->codegen(ctx);
  auto lhs = m_lhs->codegen(ctx);

  // Check which half is the absolute pointer.
  // If -both- are pointer, pick the LHS.

  // For foreign identifiers that -are- pointers,
  // I think it has to be the case that if the address is required,
  // it should have to be &id, specifically.
  bool rhs_has_ptr = false;
  switch (rhs.kind) {
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    rhs_has_ptr = true;
    break;
  }
  case ExprKind::Foreign: {
    // Create a load instruction.
    rhs.val = ctx.builder().CreateLoad(word_type, rhs.val);
    rhs.kind = ExprKind::Word;
  }

  case ExprKind::Function:
    assert(
        false &&
        "TODO: Handle error when trying to supply fn address in string deref.");
  default:
    break;
  }

  // If the lhs has a foreign identifier -used- on the lhs,
  // it can be assumed to -be- a pointer only if the rhs isn't a pointer.
  bool lhs_has_ptr = false;
  switch (lhs.kind) {
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    lhs_has_ptr = true;
    break;
  }

  case ExprKind::Foreign: {
    lhs_has_ptr = !rhs_has_ptr;
    // If the lhs is decided to not be a pointer, it needs to be loaded as a
    // word.
    if (!lhs_has_ptr) {
      lhs.val = ctx.builder().CreateLoad(word_type, lhs.val);
      lhs.kind = ExprKind::Word;
    }
  }

  case ExprKind::Function:
    assert(
        false &&
        "TODO: Handle error when trying to supply fn address in string deref.");
  default:
    break;
  }

  // For storing the GEP
  Value *addr;

  // This is actually a semantic violation of the language, but
  // semantic rules aren't enforced by the compiler (for the most part),
  // so this can usually result in proper code.
  if (!lhs_has_ptr && rhs_has_ptr) {
    addr = ctx.builder().CreateInBoundsGEP(type, rhs.val, lhs.val);
  } else {
    // Like the NOTE above: 1{arr[n]} is ambiguous if arr[n] resolves to a
    // string pointer. However: since the language explicitly states the lhs
    // must be the string pointer, 1{arr[n]} is strictly wrong and will result
    // in incorrect code.

    Value *ptr;
    // If the LHS is not explicitly a string ptr (it could be a word in an
    // array) promote it to one.
    if (!lhs_has_ptr) {
      auto ptr_type = ctx.builder().getPtrTy();
      ptr = ctx.builder().CreateIntToPtr(lhs.val, ptr_type);
    } else {
      ptr = lhs.val;
    }

    addr = ctx.builder().CreateInBoundsGEP(type, ptr, rhs.val);
  }

  // Create the load
  auto load = ctx.builder().CreateLoad(type, addr);

  // This dereference produces a byte.
  LLVMExprCodegen ret;
  ret.val = load;
  ret.kind = ExprKind::Byte;
  return ret;
}

// NOTE: the above byte/string dereference impls should have
// most of what's there factored out (i.e.) functions that return the computed
// address.
//
// --These need to do -some- level of expr checking:
//   --Word/String Deref -> (above note) -> create load -> create add -> create
//   store and such.
//   --VariableExpr -> symbol table lookup (factor out of VariableExpr), then
//     same as above.
//
//   --Otherwise: is undefined -> codegen() -> create load ... and so on.
//
//   NOTE: a fair amount of this could could be factored out into a function.
//   The only differing behavior between pre and Post is that Post requires to
//   return a subtraction.
//   -- For now, just kung-fu copy-paste the code.
LLVMExprCodegen ASTPreIncDec::codegen(Llctx &ctx) {
  // These are only valid on lvalues/names: ASTWordDeref, ASTVariableExpr,
  // (ASTStringDeref is a byte-name).

  // Check the semantics by interrogating the type.
  auto ast_type = m_variable->type();
  if (ast_type != ASTType::ASTWordDeref && ast_type != ASTType::ASTVariableExpr)
    assert(false && "TODO: implement error handling for lvalue invariant "
                    "violation in ASTPreIncDec.");

  LLVMExprCodegen ret;
  ret.kind = ExprKind::Word;

  // For loading/Constants.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);
  auto byte_type = Type::getInt8Ty(ctx.ctx());

  int diff = (m_inc_type == IncrementType::Increment) ? 1 : -1;

  if (ast_type == ASTType::ASTWordDeref) {
    auto pre_incr = ConstantInt::get(type, diff, true, false);
    ASTWordDeref &arr = *static_cast<ASTWordDeref *>(m_variable.get());
    // Get the address.
    auto addr = arr.address(ctx);
    // Create a load
    // & Create an add/sub (+- 1)
    ret.val =
        ctx.builder().CreateAdd(ctx.builder().CreateLoad(type, addr), pre_incr);

    // Create a store
    ctx.builder().CreateStore(ret.val, addr);
    // Return the add/sub
    return ret;
  }

  ASTVariableExpr &var = *static_cast<ASTVariableExpr *>(m_variable.get());
  // Figure out -what- it is first.
  auto lookup = lookup_addr(ctx, var.name());

  // If it's a Word/Byte/Foreign, the logic remains as per above.
  // If it's Pointer/StringPointer, bump the address (GEP)
  switch (lookup.second) {
  case ExprKind::Foreign:
  case ExprKind::Word: {
    auto pre_incr = ConstantInt::get(type, diff, true, false);
    ret.val = ctx.builder().CreateAdd(
        ctx.builder().CreateLoad(type, lookup.first), pre_incr);
    ctx.builder().CreateStore(ret.val, lookup.first);
    break;
  }

  case ExprKind::Byte: {
    auto pre_incr = ConstantInt::get(byte_type, diff, true, false);
    // Perform byte arithmetic.
    ret.val = ctx.builder().CreateAdd(
        ctx.builder().CreateLoad(byte_type, lookup.first), pre_incr);
    ctx.builder().CreateStore(ret.val, lookup.first);
    break;
  }

  // At the moment I'm a little stumped for how to solve this well.
  // Insofar as I know, arr++, ++arr, etc. are and were completely valid,
  //
  // and that arr++ would effectively already have the "pointer arithmetic"
  // baked in to the representation (i.e. Addresses point to words and not the
  // starting byte).
  //
  //
  // TODO: come back to this once a solution has been fully reasoned out.
  case ExprKind::Pointer: {
    assert(
        false &&
        "TODO: figure out how to actually handle arrays/strings in PreIncDec");
    // auto pre_incr = ConstantInt::get(type, diff, true, false);
    // ret.val = ctx.builder().CreateInBoundsGEP(type, lookup.first,
    // {pre_incr}); Update the symbol table, oh wait... crap.
  }
  // See above TODO. This probably should just be treated as illegal.
  // At this time I don't have enough information to conclusively implement how
  // this should result in invalid code, lol.
  //
  // Assuming the pointer semantics are such that "pointers" point to words
  // and only words, an expression like str++ would have most likely have
  // resulted in an invalid program.
  //
  // Since the allocation for this is like the above "Pointer" --likely to be
  // "Array" I think this should explicitly result in an error that prevents
  // codegen--since it's a lot more work to try and replicate the (likely) UB.
  case ExprKind::BytePointer: {
    assert(
        false &&
        "TODO: figure out how to actually handle arrays/strings in PreIncDec");
    // auto pre_incr = ConstantInt::get(type, diff, true, false);
    // ret.val =
    //     ctx.builder().CreateInBoundsGEP(byte_type, lookup.first, {pre_incr});
  }
  // This is rvalue and is thus invalid.
  case ExprKind::Function:
    assert(false &&
           "TODO: handle error for function identifer supplied to preinc/dec.");
  default:
    assert(false && "TODO: handle error for use-before-declare in PreIncDec.");
  }

  return ret;
}

// TODO: Once the above method gets factored out into a function,
// replace it and do the subtraction.
LLVMExprCodegen ASTPostIncDec::codegen(Llctx &ctx) {
  // These are only valid on lvalues/names: ASTWordDeref, ASTVariableExpr,
  // (ASTStringDeref is a byte-name).

  // Check the semantics by interrogating the type.
  auto ast_type = m_variable->type();
  if (ast_type != ASTType::ASTWordDeref && ast_type != ASTType::ASTVariableExpr)
    assert(false && "TODO: implement error handling for lvalue invariant "
                    "violation in ASTPreIncDec.");

  LLVMExprCodegen ret;
  ret.kind = ExprKind::Word;

  // For loading/Constants.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  auto type = Type::getIntNTy(ctx.ctx(), ptr_size);
  auto byte_type = Type::getInt8Ty(ctx.ctx());

  int diff = (m_inc_type == IncrementType::Increment) ? 1 : -1;

  if (ast_type == ASTType::ASTWordDeref) {
    auto pre_incr = ConstantInt::get(type, diff, true, false);
    ASTWordDeref &arr = *static_cast<ASTWordDeref *>(m_variable.get());
    // Get the address.
    auto addr = arr.address(ctx);
    // Create a load
    // & Create an add/sub (+- 1)
    ret.val =
        ctx.builder().CreateAdd(ctx.builder().CreateLoad(type, addr), pre_incr);

    // Create a store
    ctx.builder().CreateStore(ret.val, addr);
    // Return the add/sub
    return ret;
  }

  ASTVariableExpr &var = *static_cast<ASTVariableExpr *>(m_variable.get());
  // Figure out -what- it is first.
  auto lookup = lookup_addr(ctx, var.name());

  // If it's a Word/Byte/Foreign, the logic remains as per above.
  // If it's Pointer/StringPointer, bump the address (GEP)
  switch (lookup.second) {

  case ExprKind::Foreign:
  case ExprKind::Word: {
    auto pre_incr = ConstantInt::get(type, diff, true, false);
    ret.val = ctx.builder().CreateAdd(
        ctx.builder().CreateLoad(type, lookup.first), pre_incr);
    ctx.builder().CreateStore(ret.val, lookup.first);

    // Subtract the (signed) offset before returning.
    ret.val = ctx.builder().CreateSub(ret.val, pre_incr);
    break;
  }

  case ExprKind::Byte: {
    auto pre_incr = ConstantInt::get(byte_type, diff, true, false);
    // Perform byte arithmetic.
    ret.val = ctx.builder().CreateAdd(
        ctx.builder().CreateLoad(byte_type, lookup.first), pre_incr);
    ctx.builder().CreateStore(ret.val, lookup.first);

    // Subtract the (signed) offset before returning.
    ret.val = ctx.builder().CreateSub(ret.val, pre_incr);
    break;
  }

  // At the moment I'm a little stumped for how to solve this well.
  // Insofar as I know, arr++, ++arr, etc. are and were completely valid,
  //
  // and that arr++ would effectively already have the "pointer arithmetic"
  // baked in to the representation (i.e. Addresses point to words and not the
  // starting byte).
  //
  //
  // TODO: come back to this once a solution has been fully reasoned out.
  case ExprKind::Pointer: {
    assert(
        false &&
        "TODO: figure out how to actually handle arrays/strings in PreIncDec");
    // auto pre_incr = ConstantInt::get(type, diff, true, false);
    // ret.val = ctx.builder().CreateInBoundsGEP(type, lookup.first,
    // {pre_incr}); Update the symbol table, oh wait... crap.
  }
  // See above TODO. This probably should just be treated as illegal.
  // At this time I don't have enough information to conclusively implement how
  // this should result in invalid code, lol.
  //
  // Assuming the pointer semantics are such that "pointers" point to words
  // and only words, an expression like str++ would have most likely have
  // resulted in an invalid program.
  //
  // Since the allocation for this is like the above "Pointer" --likely to be
  // "Array" I think this should explicitly result in an error that prevents
  // codegen--since it's a lot more work to try and replicate the (likely) UB.
  case ExprKind::BytePointer: {
    assert(
        false &&
        "TODO: figure out how to actually handle arrays/strings in PreIncDec");
    // auto pre_incr = ConstantInt::get(type, diff, true, false);
    // ret.val =
    //     ctx.builder().CreateInBoundsGEP(byte_type, lookup.first, {pre_incr});
  }
  // This is rvalue and is thus invalid.
  case ExprKind::Function:
    assert(false &&
           "TODO: handle error for function identifer supplied to preinc/dec.");
  default:
    assert(false && "TODO: handle error for use-before-declare in PreIncDec.");
  }

  return ret;
}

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

Value *ASTGoto::codegen(Llctx &ctx) {
  auto block = ctx.get_goto_block(m_label);
  assert(block && "TODO: handle error for goto use-before-label.");
  // Create an unconditional branch (jump) to the goto block.
  ctx.builder().CreateBr(block);

  return nullptr;
}

Value *ASTLabel::codegen(Llctx &ctx) {
  // Create the start of another "basic block" with insertion point,
  // then place in the Llctx for lookup.
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(
      parent_fn &&
      "TODO: Figure out why the heck ASTLabel exists outside of a function.");
  auto bb = BasicBlock::Create(ctx.ctx(), m_name, parent_fn);
  // Create an unconditional branch to the block.
  ctx.builder().CreateBr(bb);
  ctx.builder().SetInsertPoint(bb);
  // Add the goto to the Llctx.
  ctx.add_goto_label(m_name, bb);

  return nullptr;
}

// I'm not quite sure yet whether all functions
// should return the equivalent of void*
//
// and then cast on assignment.
// OR, whether all function returns should instead return
// a scalar (i.e. Bitcast to size_t here), and then bitcast to what it needs
// to be, higher up in the tree.
Value *ASTReturn::codegen(Llctx &ctx) {
  Value *ret_val;
  auto type = get_word_type(ctx);

  // If it's an empty return, treat it as "undefined."
  if (!m_retval) {
    ret_val = UndefValue::get(type);
  } else {
    // Otherwise, evaluate the expression, find out what it is, and bitcast it.
    auto eval = m_retval->codegen(ctx);
    switch (eval.kind) {
    case ExprKind::Pointer:
    case ExprKind::BytePointer: {
      // Cast pointer to int.
      ret_val = ctx.builder().CreatePtrToInt(eval.val, type);
      break;
    }
    case ExprKind::Byte: {
      // Zero-sign-extended byte.
      // Bytes have to be "right-aligned" in a word, which here is being
      // interpreted to mean zero-extended, like as are done with shifts.
      ret_val = ctx.builder().CreateZExt(eval.val, type);
      break;
    }
    case ExprKind::Word: {
      ret_val = eval.val;
      break;
    }

    // Since it isn't clear whether a foreign identifier is an array pointer
    // or a plain scalar, the default is to just treat it as a "word" and load
    // it when it appears as rvalue.
    //
    // If instead the -address- is being returned, for a foreign identifier,
    // then it must be explicitly stated using &var;
    case ExprKind::Foreign: {
      ret_val = ctx.builder().CreateLoad(type, eval.val);
    }
    default:
      // ExprKind::Function/Unknown are genuine bugs and shouldn't appear here.
      assert(false && "TODO: Sus out bugs and then determine how to handle "
                      "invalid ExprKind in ASTReturn. ");
    }
  }

  return nullptr;
}

Value *ASTIf::codegen(Llctx &ctx) {
  auto type = get_word_type(ctx);
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(false && "An if statement can only appear within a function.");

  auto then = BasicBlock::Create(ctx.ctx(), "then", parent_fn);
  auto merge = BasicBlock::Create(ctx.ctx(), "merge", parent_fn);

  // TODO: factor this cond-eval -> cond * out into a function pls,
  // so it can be called by ASTWhile and ASTFor as necessary.

  // Create the "cond"/cmp test.
  auto cond_eval = m_cond->codegen(ctx);
  // This is a "check for nonzero" to get i1 (boolean)

  Value *cond;
  switch (cond_eval.kind) {
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    // Cast pointer to int.
    cond = ctx.builder().CreatePtrToInt(cond_eval.val, type);
    break;
  }
  case ExprKind::Byte: {
    // Zero-sign-extended byte.
    // Bytes have to be "right-aligned" in a word, which here is being
    // interpreted to mean zero-extended, like as are done with shifts.
    cond = ctx.builder().CreateZExt(cond_eval.val, type);
    break;
  }
  case ExprKind::Word: {
    cond = cond_eval.val;
    break;
  }

  // Since it isn't clear whether a foreign identifier is an array pointer
  // or a plain scalar, the default is to just treat it as a "word" and load
  // it when it appears as rvalue.
  //
  // If instead the -address- is being returned, for a foreign identifier,
  // then it must be explicitly stated using &var;
  case ExprKind::Foreign: {
    cond = ctx.builder().CreateLoad(type, cond_eval.val);
  }

  default:
    // ExprKind::Function/Unknown are genuine bugs and shouldn't appear here.
    assert(false && "TODO: Sus out bugs and then determine how to handle "
                    "invalid ExprKind in ASTIf. ");
  }

  // Create the test.
  cond = ctx.builder().CreateICmpNE(cond, ConstantInt::get(type, 0));

  // Handle "else"
  if (m_else) {
    auto else_bb = BasicBlock::Create(ctx.ctx(), "else", parent_fn);
    // Create the if-then-else branch
    ctx.builder().CreateCondBr(cond, then, else_bb);
    // Write the else code.
    ctx.builder().SetInsertPoint(else_bb);
    m_else->codegen(ctx);

    // If the else block doesn't result in a return,
    // create an unconditional branch to the "merge"
    // to continue the function.
    if (!else_bb->getTerminator())
      ctx.builder().CreateBr(merge);
  }
  // No else block, just create a branch to then/merge
  else {
    ctx.builder().CreateCondBr(cond, then, merge);
  }

  // Write the "then" code.
  ctx.builder().SetInsertPoint(then);
  m_then->codegen(ctx);

  // If there's no early return in the "then" block, branch to the "merge"
  // to continue computation.
  if (!then->getTerminator())
    ctx.builder().CreateBr(merge);

  // Set the builder to point to the "merge" block for the rest of the function.
  ctx.builder().SetInsertPoint(merge);
  return nullptr;
}
// TODO: remaining codegen.
// NOTE: loops need the LoopCtx stack implemented to handle
// returns/breaks.
Value *ASTFor::codegen(Llctx &ctx) { return nullptr; }
// -- ASTWhile should basically be like the if-then-else
//    Except the then ends with a duplicate cond that jumps
//    back into the "then" body.
//
Value *ASTWhile::codegen(Llctx &ctx) { return nullptr; }
// Similar idea as ASTWhile, except unconditional branch back into "then".
Value *ASTRepeat::codegen(Llctx &ctx) { return nullptr; }
Value *ASTLoopControl::codegen(Llctx &ctx) { return nullptr; }
Value *ASTWordSelect::codegen(Llctx &ctx) { return nullptr; }
Value *ASTWordCase::codegen(Llctx &ctx) { return nullptr; }
Value *ASTStringSelect::codegen(Llctx &ctx) { return nullptr; }
Value *ASTStringCase::codegen(Llctx &ctx) { return nullptr; }
Value *ASTDefaultCase::codegen(Llctx &ctx) { return nullptr; }
Value *ASTTwit::codegen(Llctx &ctx) { return nullptr; }
Value *ASTInterruptControl::codegen(Llctx &ctx) { return nullptr; }
Value *ASTStatementList::codegen(Llctx &ctx) {
  for (auto &stmt : m_statements) {
    stmt->codegen(ctx);
  }
  return nullptr;
}
// I'm not sure whether to emit a specific kind of "NOP" here or
// just skip codegen.
// The only "NOP"s in this language are empty statements.
Value *ASTNop::codegen(Llctx &ctx) { return nullptr; }
Value *ASTExpressionStatement::codegen(Llctx &ctx) {
  // NOTE: if changing statement Fn signatures to just be void (likely)
  // just emit the codegen and don't do anything with the val.
  return (m_expr->codegen(ctx)).val;
}
