#include "ast.hpp"
#include "name_mangling.hpp"
#include <cassert>
#include <iostream>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/IR/Constants.h>
#include <llvm/IR/Value.h>
#include <llvm/IR/Verifier.h>
#pragma GCC diagnostic pop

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

// ****TODO: review control flow nodes
// - and make sure they all have dead_bb to follow the CreateBr.
// - Similarly, review calls to CreateBr (terminators) to make sure that
//   insertion is happening in a new block.
//
// - If that's invariant, then the defensive "getTerminator()" trick
//   is unnecessary and can just be emitted (to be removed by llvm).
//

// NOTE: llvm-23 has deprecated getTerminator() returning null pointer.
// It now hard-asserts hasTerminator() and crashes..
// Use getTerminatorOrNull() if/when llvm 23 gets released/using llvm 23
//
// hasTerminator() is a method in llvm 23 to get a boolean instead of nullptr.
//
// ** if using llvm < 23 (e.g. 22), continue using getTerminator()
//    (and expect to crash on systems using llvm 23).

using namespace llvm;
using namespace eh_mangle;
using Llctx = LlvmCodegenCtx;

// ------------- UTILITY ------------------------------

// TODO: function to branch on Target architecture + OS to get the
// size of the libc "int" datatype.
// I don't want to bring in clang::TargetInfo if it's not all that necessary.
//
// Come back to this later after things are up and running.
Type *get_libc_int_type(Llctx &ctx) {
  // I'm not 100% sure about this just yet.
  // I -think- It should be possible to just query the operating system
  // and architecture.
  //
  // Use those to key into some sort of table/branch that only looks for
  // 16-bit integers.
  // --> It's a very rare case to encounter any libc integer that isn't
  //     32 bits.
  //
  // ** for now, just return i32.
  // -- most machines running this are going to have 32-bit integers.
  return Type::getInt32Ty(ctx.ctx());
}

// The binop_expr function gets arbitrarily large and very difficult to
// reason about (without types, anyway :< ).
//
// These 4 binop "shape" functions try and mitigate some of the complexity
// by pre-arranging all possible permutations into canonical "shapes"
LLVMExprCodegen binop_shape_1(Binop op, LLVMExprCodegen lhs,
                              LLVMExprCodegen rhs, Llctx &ctx,
                              bool swap = false);

LLVMExprCodegen binop_shape_2(Binop op, LLVMExprCodegen lhs,
                              LLVMExprCodegen rhs, Llctx &ctx,
                              bool swap = false);
LLVMExprCodegen binop_shape_3(Binop op, LLVMExprCodegen lhs,
                              LLVMExprCodegen rhs, Llctx &ctx,
                              bool swap = false);
LLVMExprCodegen binop_shape_4(Binop op, LLVMExprCodegen lhs,
                              LLVMExprCodegen rhs, Llctx &ctx,
                              bool swap = false);

// The name conflict resolution isn't really specified and I cannot find a
// lot which would clarify how to implement this.
//
// The function/external is defined to be "first use", and so this will
// eventually need something clever to produce that.
//
// For now, lookups are args -> auto -> (visible) extern -> functions
static std::pair<Value *, ExprKind> lookup_addr(Llctx &ctx,
                                                const std::string &name) {
  // Function arguments
  {
    auto var = ctx.get_fn_arg(name);
    if (var) {
      auto kind = ExprKind::Word;
      // If name is "__EhArg" it's actually a pointer.
      // This is currently the -only- case where that's true,
      // and until I give up on trying to retain named_autos as alloca,
      // this will remain as implemented.
      // This is a bit bubblegum-and-duct-tape, but for now it's fine.
      //
      // NOTE: This name is not concretely settled yet
      // --> a name-mangling scheme has not yet been implemented.
      if (is_arg(name))
        kind = ExprKind::Pointer;

      return {var, kind};
    }
  }

  // Autovars
  {
    auto var = ctx.get_auto(name);
    if (var)
      // This will segfault on nullptr kind.
      // This should -always- be expected to dereference, and if it doesn't,
      // I've got a bug to fix.
      return {var, *ctx.get_auto_kind(name)};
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
static Type *get_word_type(Llctx &ctx) {
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  return Type::getIntNTy(ctx.ctx(), ptr_size);
}

// TODO: refactor the Array/String dereferencing to use this helper function
static bool is_pointer(ExprKind k) {
  switch (k) {
  case ExprKind::Pointer:
  case ExprKind::BytePointer:
  case ExprKind::Foreign:
  case ExprKind::Function: {
    return true;
  }
  case ExprKind::Unknown:
    assert(false && "TODO: figure out what to do about unknown ExprKind in "
                    "pointer interrogation.");
  default:
    return false;
  }
}

static bool both_pointers(ExprKind k1, ExprKind k2) {
  return is_pointer(k1) && is_pointer(k2);
}

static Value *cast_to_word(Value *val, ExprKind kind, Llctx &ctx) {
  auto type = get_word_type(ctx);
  switch (kind) {
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    // Cast pointer to int.
    return ctx.builder().CreatePtrToInt(val, type);
    break;
  }
  case ExprKind::Byte: {
    // Zero-sign-extended byte.
    // Bytes have to be "right-aligned" in a word, which here is being
    // interpreted to mean zero-extended, like as are done with shifts.
    return ctx.builder().CreateZExt(val, type);
  }
  case ExprKind::Word: {
    return val;
  }

  // Since it isn't clear whether a foreign identifier is an array pointer
  // or a plain scalar, the default is to just treat it as a "word" and load
  // it when it appears as rvalue.
  //
  // If instead the -address- is being returned, for a foreign identifier,
  // then it must be explicitly stated using &var;
  case ExprKind::Foreign: {
    return ctx.builder().CreateLoad(type, val);
  }

  default:
    // ExprKind::Function/Unknown are genuine bugs and shouldn't appear here.
    assert(false && "TODO: Sus out bugs and then determine how to handle "
                    "invalid ExprKind in cast-to-word function.");
  }
}

static Value *cast_to_byte(Value *val, ExprKind kind, Llctx &ctx) {
  auto byte_type = Type::getInt8Ty(ctx.ctx());
  auto word_type = get_word_type(ctx);
  switch (kind) {
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    // Cast pointer to int.
    // This should just implicitly truncate.
    // It may not.
    // **NOTE: LOOK HERE FOR MALFORMED PROGRAMS THAT INVOLVE BYTE CASTING.
    auto word = ctx.builder().CreatePtrToInt(val, word_type);
    return ctx.builder().CreateTrunc(word, byte_type);
    break;
  }
  case ExprKind::Byte: {
    return val;
  }
  case ExprKind::Word: {
    return ctx.builder().CreateTrunc(val, byte_type);
  }

  // Since it isn't clear whether a foreign identifier is an array pointer
  // or a plain scalar, the default is to just treat it as a "word" and load
  // it when it appears as rvalue.
  //
  // If instead the -address- is being returned, for a foreign identifier,
  // then it must be explicitly stated using &var;
  case ExprKind::Foreign: {
    auto word = ctx.builder().CreateLoad(word_type, val);
    return ctx.builder().CreateTrunc(word, byte_type);
  }

  default:
    // ExprKind::Function/Unknown are genuine bugs and shouldn't appear here.
    assert(false && "TODO: Sus out bugs and then determine how to handle "
                    "invalid ExprKind in cast-to-byte function.");
  }
}

static Value *cast_to_ptr(Value *val, ExprKind kind, Llctx &ctx) {
  auto ptr_type = PointerType::get(ctx.ctx(), 0);
  auto word_type = get_word_type(ctx);
  switch (kind) {
  // TODO: remember to swap pointer and treat like a word when Array/Pointer
  // are separated.
  case ExprKind::Pointer:
  case ExprKind::BytePointer:
  case ExprKind::Function:
  case ExprKind::Foreign: {
    return val;
    break;
  }

  // Zext a byte to a word and then just call int-to-pointer.
  // The fallthrough here is deliberate, bytes only need to be Zexted,
  // then the logic is the same.
  case ExprKind::Byte: {
    // Zero-sign-extended byte.
    // Bytes have to be "right-aligned" in a word, which here is being
    // interpreted to mean zero-extended, like as are done with shifts.
    val = ctx.builder().CreateZExt(val, word_type);
  }
  case ExprKind::Word: {
    return ctx.builder().CreateIntToPtr(val, ptr_type);
  }

  default:
    assert(false && "TODO: Sus out bugs and then determine how to handle "
                    "invalid ExprKind in cast-to-ptr function.");
  }
}

// Function arguments in Eh are going to be done a-la-argc/argv.
// std pair -> argc, argv --** this hasn't been implemented yet.
static std::pair<Value *, Value *>
prep_fn_argv(const std::vector<Value *> &args, Llctx &ctx) {
  auto fn = ctx.builder().GetInsertBlock()->getParent();
  assert(fn &&
         "Function calls (and argument prep) need to happen in a function.");
  auto word_type = get_word_type(ctx);
  auto argc = ConstantInt::get(word_type, args.size());
  // Create an alloca for argv
  auto tmp = IRBuilder<>(&(fn->getEntryBlock()), fn->getEntryBlock().begin());

  // Create the temp alloca
  // --I don't think it matters much whether it's named and what it's named.
  // --This one gets hoisted to the top of the function's block
  auto argv = tmp.CreateAlloca(
      word_type, ConstantInt::get(word_type, args.size()), "argv");

  for (size_t i = 0; i < args.size(); ++i) {
    Value *slot = ctx.builder().CreateInBoundsGEP(
        word_type, argv, {ConstantInt::get(word_type, i)},
        "arg" + Twine(i) + ".addr");
    // Use the local builder cursor to start emitting the store instructions to
    // load argv.
    ctx.builder().CreateStore(args[i], slot);
  }
  return {argc, argv};
}

// Sorting is overkill for this: just loop through and find the first element.
// TODO: look at emitting the error message during parsing.
// -- if done in parsing, this can break early.
// -- That may be overstepping the language semantics though--so maybe just emit
//    a warning and let the optimizer scrub out the dead code.
//
// By the grammar, it's not possible for the ASTStringCase/ASTWordCase to be
// heterogeneous.
static void
move_default_case_last(std::vector<std::unique_ptr<ASTStatement>> &cases) {
  int k = -1;

  size_t d_count = 0;
  for (int i = 0; i < static_cast<int>(cases.size()); ++i) {
    if (cases[i]->type() == ASTType::ASTDefaultCase) {
      // If k is unset, set it to the first recognized instance.
      if (k == -1)
        k = i;
      // Update the default-case count
      ++d_count;
      // Skip to the next iteration.
      continue;
    }

    auto is_case = (cases[i]->type() == ASTType::ASTStringCase ||
                    cases[i]->type() == ASTType::ASTWordCase);
    // Otherwise check and cast that it's ASTType::ASTStringCase
    assert(is_case && "Non AST*Case in select-case vector.");

    // This could -probably- tidied up a little.
    // I am reluctant to introduce a dense hierarchy of objects, but
    // this is something which could benefit from a shared method
    // to expose ("has_default");
    if (cases[i]->type() == ASTType::ASTStringCase) {
      // Get a reference to the node
      auto &s_case = *static_cast<ASTStringCase *>(cases[i].get());
      // Check if it holds a default case.
      if (s_case.holds_default()) {
        if (k == -1)
          k = i;
        // Update the default-case count.
        ++d_count;
      }
    } else {
      auto &w_case = *static_cast<ASTWordCase *>(cases[i].get());
      if (w_case.holds_default()) {
        if (k == -1)
          k = i;
        ++d_count;
      }
    }
  }

  if (k == -1) {
    return;
  }

  // It's not an "error" but it is going to result in buggy code.
  // Emit a warning, since hints are helpful.
  if (d_count > 1) {
    assert(false &&
           "TODO: emit a warning for multiple default cases in select.");
  }

  // Take the case at index k (leave null ptr).
  auto def_c = std::move(cases[k]);
  // Remove it and let the vector move its elements.
  // Lol, if there's a template-copy error message, it may be that C++ tried to
  // erase using copy semantics.
  cases.erase(cases.begin() + k);
  // Move the element to the very back of the vector
  cases.push_back(std::move(def_c));
}

// I'm not sure whether to let them remain as pointers,
// The casting may get stanky.
// ** The lvalue invariants have yet to be implemented during parsing,
// for now, just assert and let the compiler fail.

// NOTE: when pointer-tracking/pointer-promotion is implemented (+ IfContext),
// Update accordingly when encountering VariableExprs.
static LLVMExprCodegen binop_assignment(ASTExpr &lhs, ASTExpr &rhs,
                                        Llctx &ctx) {
  // Assert lhs is addr.
  // This assertion is annoying, but until the invariant is enforced in parsing,
  // keep this here to avoid any weirdness/UB.
  assert((lhs.type() == ASTType::ASTVariableExpr ||
          lhs.type() == ASTType::ASTWordDeref ||
          lhs.type() == ASTType::ASTStringDeref) &&
         "Lvalue violation in assignment.");
  // Get the address of the lhs.
  Value *l_addr;
  ExprKind l_kind;
  if (lhs.type() == ASTType::ASTWordDeref) {
    l_kind = ExprKind::Word;
    auto &node = static_cast<ASTWordDeref &>(lhs);
    l_addr = node.address(ctx);
  } else if (lhs.type() == ASTType::ASTStringDeref) {
    l_kind = ExprKind::Byte;
    auto &node = static_cast<ASTStringDeref &>(lhs);
    l_addr = node.address(ctx);
  } else {
    // Otherwise, we have to perform a symbol lookup.
    auto &node = static_cast<ASTVariableExpr &>(lhs);
    auto pair = lookup_addr(ctx, node.name());
    // At some point these are expected to be transformed into proper
    // warning-to-exit functions.
    assert(pair.second != ExprKind::Unknown &&
           "Use-before-declare in binop_assignment.");
    assert(pair.second != ExprKind::Function &&
           "Assign to function in binop_assignment.");
    // NOTE: for now, pointer hasn't been separated from Arrays.
    // When that is true, change the assertion.
    // BytePointer and (Array) Pointer are static alloca, and can't be
    // re-assigned. This -is- a deviation from what I assume the semantics were
    // when it came to Arrays and strings.

    // I assume Eh (like B) let you re-assign stack-variable addresses without
    // fussing. When ExprKind::Pointer is separated from Arrays, pointer
    // variables and pointer promotion will be allowed.
    assert(pair.second != ExprKind::Pointer &&
           "Assign to array pointer in binop_assignment.");
    assert(pair.second != ExprKind::BytePointer &&
           "Assign to string pointer in binop_assignment.");

    // Foreign is assumed to be of type "word".
    l_kind = (pair.second == ExprKind::Foreign) ? ExprKind::Word : pair.second;
    l_addr = pair.first;
  }

  // Store the rhs in the address.
  // The ret is the rhs -> after casting/zext/etc..
  LLVMExprCodegen ret;
  // Since the rhs has to be cast to whatever the lhs is (of these two),
  // the ret.kind -is- the l_kind;
  ret.kind = l_kind;
  // Handle Byte/Word.
  // The rhs will have to be coerced into whatever the lhs is.
  switch (l_kind) {
  case ExprKind::Word: {
    auto r_eval = rhs.codegen(ctx);
    auto val = cast_to_word(r_eval.val, r_eval.kind, ctx);
    ctx.builder().CreateStore(val, l_addr);
    ret.val = val;
    break;
  }
  case ExprKind::Byte: {
    auto r_eval = rhs.codegen(ctx);
    auto val = cast_to_byte(r_eval.val, r_eval.kind, ctx);
    ctx.builder().CreateStore(val, l_addr);
    ret.val = val;
    break;
  }
  default:
    assert(false && "Missing assertion in LHS address/Kind deduction.");
  }

  return ret;
}

static LLVMExprCodegen binop_aug_assign(Binop op, ASTExpr &lhs, ASTExpr &rhs,
                                        Llctx &ctx) {
  auto word_type = get_word_type(ctx);
  // ASTStringDeref is already enforced during parsing.
  // The other two are not, (yet)
  assert((lhs.type() == ASTType::ASTVariableExpr ||
          lhs.type() == ASTType::ASTWordDeref) &&
         "Lvalue violation in aug_assignment.");
  // The ret is the stored value.
  // So: get addr lhs, load it, perform the operation with rhs
  // Store it with new value, ret = new value.

  // Get the address of the lhs.
  Value *l_addr;
  ExprKind l_kind;
  if (lhs.type() == ASTType::ASTWordDeref) {
    l_kind = ExprKind::Word;
    auto &node = static_cast<ASTWordDeref &>(lhs);
    l_addr = node.address(ctx);
  } else {
    // Otherwise, we have to perform a symbol lookup.
    auto &node = static_cast<ASTVariableExpr &>(lhs);
    auto pair = lookup_addr(ctx, node.name());
    // The only two valid kinds are Foreign and Word.
    // It can't be a pointer.
    assert(
        (pair.second == ExprKind::Word || pair.second == ExprKind::Foreign) &&
        "Invalid lvalue for aug-assignment.");

    // Foreign is assumed to be of type "word".
    l_kind = (pair.second == ExprKind::Foreign) ? ExprKind::Word : pair.second;
    l_addr = pair.first;
  }

  LLVMExprCodegen ret;
  // LKind has to be ExprKind::Word (see above assertions).
  ret.kind = l_kind;
  // Handle the rhs -> for now, there is no pointer-promotion yet.
  // If that does end up being implemented, the rhs-evaluation and casting will
  // become more complicated -(pointer += pointer => add, vs pointer += scalar
  // => GEP), etc.
  //
  // For now: this can just bitcast to word.
  auto r_eval = rhs.codegen(ctx);
  auto r_val = cast_to_word(r_eval.val, r_eval.kind, ctx);

  // Load the lhs
  Value *val = ctx.builder().CreateLoad(word_type, l_addr);
  // Create the operation.
  switch (op) {
  case Binop::PlusEq: {
    val = ctx.builder().CreateAdd(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }

  case Binop::MinusEq: {
    val = ctx.builder().CreateSub(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }
  case Binop::TimesEq: {
    val = ctx.builder().CreateMul(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }
  // Signed division**
  case Binop::DivEq: {
    val = ctx.builder().CreateSDiv(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }

  case Binop::ModEq: {
    val = ctx.builder().CreateSRem(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }

  // All shifts are logical -> only the right needs that specified.
  case Binop::RshiftEq: {
    val = ctx.builder().CreateLShr(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }

  // There's no sign-extension in Lshifts.
  // So it doesn't matter.
  case Binop::LshiftEq: {
    val = ctx.builder().CreateShl(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }

  case Binop::AndEq: {
    val = ctx.builder().CreateAnd(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }

  case Binop::XorEq: {
    val = ctx.builder().CreateXor(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }

  case Binop::OrEq: {
    val = ctx.builder().CreateOr(val, r_val);
    ctx.builder().CreateStore(val, l_addr);
    break;
  }
  default:
    assert(false && "Invalid aug_assignment operand");
  }

  ret.val = val;
  return ret;
}

// LLVMExprCodegen is just a pointer and an enum -> take in by value
static LLVMExprCodegen expr_relational(Binop op, Type *lhs_type,
                                       LLVMExprCodegen lhs, LLVMExprCodegen rhs,
                                       Llctx &ctx) {
  auto ptr_type = PointerType::get(ctx.ctx(), 0);
  auto word_type = get_word_type(ctx);
  auto byte_type = Type::getInt8Ty(ctx.ctx());

  if (lhs_type == ptr_type) {
    rhs.val = cast_to_ptr(rhs.val, rhs.kind, ctx);
  } else if (lhs_type == byte_type) {
    rhs.val = cast_to_byte(rhs.val, rhs.kind, ctx);
  } else {
    rhs.val = cast_to_word(rhs.val, rhs.kind, ctx);
  }

  LLVMExprCodegen ret;
  switch (op) {
  case Binop::Eq: {
    ret.val = ctx.builder().CreateICmpEQ(lhs.val, rhs.val);
    break;
  }
  case Binop::Neq: {
    ret.val = ctx.builder().CreateICmpNE(lhs.val, rhs.val);
    break;
  }

  case Binop::Gt: {
    ret.val = ctx.builder().CreateICmpSGT(lhs.val, rhs.val);
    break;
  }

  case Binop::GtEq: {
    ret.val = ctx.builder().CreateICmpSGE(lhs.val, rhs.val);
    break;
  }

  case Binop::Lt: {
    ret.val = ctx.builder().CreateICmpSLT(lhs.val, rhs.val);
    break;
  }

  case Binop::LtEq: {
    ret.val = ctx.builder().CreateICmpSLE(lhs.val, rhs.val);
    break;
  }

  default:
    assert(false && "Invalid Binop sent to relational handler.");
  }

  // This returns i1, so it needs to be zexted back --> since it's logical
  // it's returned as word-type.
  ret.val = ctx.builder().CreateZExt(ret.val, word_type);
  ret.kind = ExprKind::Word;
  return ret;
}

// This -doesn't- do negation automatically.
// It just returns the lhs as the ptr, the rhs as the idx.
static std::pair<Value *, Value *>
handle_ptr_arithmetic(LLVMExprCodegen lhs, LLVMExprCodegen rhs, Llctx &ctx) {
  auto lhs_ptr = is_pointer(lhs.kind);
  auto rhs_ptr = is_pointer(rhs.kind);

  // If they're both false or both true,
  // return a pair of nullptrs -> it's a regular arithmetic expression.
  if (!(lhs_ptr ^ rhs_ptr))
    return {nullptr, nullptr};

  // The fallthrough here is deliberate, bytes only need to be Zexted,
  // then the logic is the same.
  if (lhs_ptr) {
    switch (rhs.kind) {
    case ExprKind::Byte: {
      rhs.val = ctx.builder().CreateZExt(rhs.val, get_word_type(ctx));
    }
    case ExprKind::Word: {
      return {lhs.val, rhs.val};
    }
    default:
      assert(false && "Invalid exprkind sent for pointer-arithmetic.");
    }
  }

  // Otherwise, rhs has the pointer.
  switch (lhs.kind) {
  case ExprKind::Byte: {
    lhs.val = ctx.builder().CreateZExt(lhs.val, get_word_type(ctx));
  }
  case ExprKind::Word: {
    return {rhs.val, lhs.val};
  }
  default:
    assert(false && "Invalid exprkind sent for pointer-arithmetic.");
  }

  assert(false && "Unreachable in pointer_arithmetic fn");
}

// This function assumes that the arithmetic is purely arithmetic,
// and not pointer/word plus/minus (i.e. requiring pointer arithmetic).

// TODO: once pointer-promotion rules are decided, handle the kind properly.
static LLVMExprCodegen expr_arithmetic(Binop op, Type *lhs_type,
                                       LLVMExprCodegen lhs, LLVMExprCodegen rhs,
                                       Llctx &ctx) {
  auto ptr_type = PointerType::get(ctx.ctx(), 0);
  auto byte_type = Type::getInt8Ty(ctx.ctx());

  if (lhs_type == ptr_type) {
    rhs.val = cast_to_ptr(rhs.val, rhs.kind, ctx);
  } else if (lhs_type == byte_type) {
    rhs.val = cast_to_byte(rhs.val, rhs.kind, ctx);
  } else {
    rhs.val = cast_to_word(rhs.val, rhs.kind, ctx);
  }

  LLVMExprCodegen ret;
  ret.kind = lhs.kind;
  switch (op) {
  case Binop::Plus: {
    ret.val = ctx.builder().CreateAdd(lhs.val, rhs.val);
    break;
  }

  case Binop::Minus: {
    ret.val = ctx.builder().CreateSub(lhs.val, rhs.val);
    break;
  }

  case Binop::Mul: {
    ret.val = ctx.builder().CreateMul(lhs.val, rhs.val);
    break;
  }

  case Binop::Div: {
    ret.val = ctx.builder().CreateSDiv(lhs.val, rhs.val);
    break;
  }
  case Binop::Mod: {
    ret.val = ctx.builder().CreateSRem(lhs.val, rhs.val);
    break;
  }

  case Binop::Lshift: {
    ret.val = ctx.builder().CreateShl(lhs.val, rhs.val);
    break;
  }

  case Binop::Rshift: {
    ret.val = ctx.builder().CreateLShr(lhs.val, rhs.val);
    break;
  }

  case Binop::Bitand: {
    ret.val = ctx.builder().CreateAnd(lhs.val, rhs.val);
    break;
  }

  case Binop::Bitor: {
    ret.val = ctx.builder().CreateOr(lhs.val, rhs.val);
    break;
  }

  case Binop::Xor: {
    ret.val = ctx.builder().CreateXor(lhs.val, rhs.val);
    break;
  }
  default:
    assert(false && "Invalid binop operator sent to expr_arithmetic.");
  }
  return ret;
}

// TODO: test code before nuking other binop_expr/"shape" functions.
static LLVMExprCodegen binop_expr_2(Binop op, ASTExpr &lhs, ASTExpr &rhs,
                                    Llctx &ctx) {
  // This is required for short-circuiting.
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "A ternary can only be inside a function.");

  auto word_type = get_word_type(ctx);
  auto ptr_type = PointerType::get(ctx.ctx(), 0);
  auto byte_type = Type::getInt8Ty(ctx.ctx());
  // For lazy evaluation & logical exprs.
  auto bool_type = Type::getInt1Ty(ctx.ctx());

  auto l_eval = lhs.codegen(ctx);

  assert(l_eval.kind != ExprKind::Unknown &&
         "use-before-declare l_eval in binop.");

  // Handle foreign: -treat as word-
  if (l_eval.kind == ExprKind::Foreign) {
    l_eval.kind = ExprKind::Word;
    l_eval.val = ctx.builder().CreateLoad(word_type, l_eval.val);
  }

  Type *lhs_type;
  if (is_pointer(l_eval.kind)) {
    lhs_type = ptr_type;
  } else if (l_eval.kind == ExprKind::Byte) {
    lhs_type = byte_type;
  } else {
    assert(l_eval.kind == ExprKind::Word && "Invalid Exprkind in binop_expr");
    lhs_type = word_type;
  }

  LLVMExprCodegen ret;
  // TODO; consider burying all these into functions in another file.
  switch (op) {
  //-------------------------- LOGICAL------------------------------
  //  ** TODO: consider factoring this out into a handler function.
  //     The logic doesn't differ that much to merit them being two
  //     kung-fu-copy-pastes.
  case Binop::Lor: {
    auto l_zero = Constant::getNullValue(lhs_type);
    auto bool_true = ConstantInt::get(bool_type, 1);
    auto else_bb = BasicBlock::Create(ctx.ctx(), "lor_else", parent_fn);
    auto merge = BasicBlock::Create(ctx.ctx(), "lor_merge", parent_fn);
    auto lhs_expr = ctx.builder().GetInsertBlock();

    l_eval.val =
        ctx.builder().CreateICmpNE(l_eval.val, l_zero, "lor-lhs-to-bool");

    // Prep a short-circuit if lhs is already 1.
    auto sh_circ =
        ctx.builder().CreateICmpEQ(l_eval.val, bool_true, "lor-short-circuit");
    // If lhs is bool 1, then just jump to merge.
    ctx.builder().CreateCondBr(sh_circ, merge, else_bb);
    // Handle else
    ctx.builder().SetInsertPoint(else_bb);
    // Codegen RHS.
    auto r_eval = rhs.codegen(ctx);
    assert(r_eval.kind != ExprKind::Unknown &&
           "Use-before-declare rhs in Lor binop.");

    Type *rhs_type;
    if (is_pointer(r_eval.kind)) {
      rhs_type = ptr_type;
    } else if (r_eval.kind == ExprKind::Byte) {
      rhs_type = byte_type;
    } else {
      assert(r_eval.kind == ExprKind::Word &&
             "Invalid exprkind rhs in Lor binop.");
      rhs_type = word_type;
    }

    auto r_zero = Constant::getNullValue(rhs_type);
    r_eval.val =
        ctx.builder().CreateICmpNE(r_eval.val, r_zero, "lor-rhs-to-bool");
    r_eval.val = ctx.builder().CreateOr(l_eval.val, r_eval.val, "lor-OR");
    // Branch always from else to merge.
    ctx.builder().CreateBr(merge);

    // Write the merge.
    ctx.builder().SetInsertPoint(merge);
    auto phi = ctx.builder().CreatePHI(bool_type, 2, "lor-sc");

    phi->addIncoming(l_eval.val, lhs_expr);
    phi->addIncoming(r_eval.val, else_bb);

    // Zext it to the word size and return.
    ret.val = ctx.builder().CreateZExt(phi, word_type);
    ret.kind = ExprKind::Word;
    return ret;
  }
  case Binop::Land: {
    auto l_zero = Constant::getNullValue(lhs_type);
    auto bool_false = ConstantInt::getNullValue(bool_type);
    auto else_bb = BasicBlock::Create(ctx.ctx(), "land_else", parent_fn);
    auto merge = BasicBlock::Create(ctx.ctx(), "land_merge", parent_fn);
    auto lhs_expr = ctx.builder().GetInsertBlock();

    l_eval.val =
        ctx.builder().CreateICmpNE(l_eval.val, l_zero, "land-lhs-to-bool");

    // Prep a short-circuit if lhs is already 0.
    auto sh_circ = ctx.builder().CreateICmpEQ(l_eval.val, bool_false,
                                              "land-short-circuit");
    // If lhs is bool 0, then just jump to merge.
    ctx.builder().CreateCondBr(sh_circ, merge, else_bb);
    // Handle else
    ctx.builder().SetInsertPoint(else_bb);
    // Codegen RHS.
    auto r_eval = rhs.codegen(ctx);
    assert(r_eval.kind != ExprKind::Unknown &&
           "Use-before-declare rhs in Land binop.");

    Type *rhs_type;
    if (is_pointer(r_eval.kind)) {
      rhs_type = ptr_type;
    } else if (r_eval.kind == ExprKind::Byte) {
      rhs_type = byte_type;
    } else {
      assert(r_eval.kind == ExprKind::Word &&
             "Invalid exprkind rhs in Land binop.");
      rhs_type = word_type;
    }

    auto r_zero = Constant::getNullValue(rhs_type);
    r_eval.val =
        ctx.builder().CreateICmpNE(r_eval.val, r_zero, "land-rhs-to-bool");
    r_eval.val = ctx.builder().CreateAnd(l_eval.val, r_eval.val, "land-AND");
    // Branch always from else to merge.
    ctx.builder().CreateBr(merge);

    // Write the merge.
    ctx.builder().SetInsertPoint(merge);
    auto phi = ctx.builder().CreatePHI(bool_type, 2, "lor-sc");

    phi->addIncoming(l_eval.val, lhs_expr);
    phi->addIncoming(r_eval.val, else_bb);

    // Zext it to the word size and return.
    ret.val = ctx.builder().CreateZExt(phi, word_type);
    ret.kind = ExprKind::Word;
    return ret;
  }

  //----------------RELATIONAL
  case Binop::Eq:
  case Binop::Neq:
  case Binop::Gt:
  case Binop::GtEq:
  case Binop::Lt:
  case Binop::LtEq: {
    // The rhs has to be evaluated and both sides need to be the same type.
    auto r_eval = rhs.codegen(ctx);
    return expr_relational(op, lhs_type, l_eval, r_eval, ctx);
  }

  //----------------ARITHMETIC.
  // These ones need to do some wonky bits for plus/minus, but the rest are very
  // similar to expr_relational.
  case Binop::Plus: {
    auto r_eval = rhs.codegen(ctx);
    // Handle potential pointer arithmetic.
    auto ptr_expr = handle_ptr_arithmetic(l_eval, r_eval, ctx);

    // both exprs have to be null if this is true.
    // If they're both null -> return regular expr_arithmetic.
    if (!ptr_expr.first) {
      return expr_arithmetic(op, lhs_type, l_eval, r_eval, ctx);
    }

    // The lhs of the pair is the base pointer.
    Type *gep_stride;
    LLVMExprCodegen ptr;
    if (ptr_expr.first == l_eval.val) {
      ptr = l_eval;
    } else {
      ptr = r_eval;
    }

    // Get the stride for the GEP computation.
    gep_stride = (ptr.kind == ExprKind::BytePointer) ? byte_type : word_type;
    // Create GEP.
    ret.kind = ptr.kind;
    ret.val = ctx.builder().CreateInBoundsGEP(gep_stride, ptr_expr.first,
                                              ptr_expr.second);
    return ret;
  }
  case Binop::Minus: {
    auto r_eval = rhs.codegen(ctx);
    // Handle potential pointer arithmetic.
    auto ptr_expr = handle_ptr_arithmetic(l_eval, r_eval, ctx);

    // both exprs have to be null if this is true.
    // If they're both null -> return regular expr_arithmetic.
    if (!ptr_expr.first) {
      return expr_arithmetic(op, lhs_type, l_eval, r_eval, ctx);
    }

    // The lhs of the pair is the base pointer.
    Type *gep_stride;
    LLVMExprCodegen ptr;
    bool negate_res = false;
    if (ptr_expr.first == l_eval.val) {
      ptr = l_eval;
    } else {
      ptr = r_eval;
      negate_res = true;
    }

    // Get the stride for the GEP computation.
    gep_stride = (ptr.kind == ExprKind::BytePointer) ? byte_type : word_type;

    // Negate the index of the rhs.
    ptr_expr.second = ctx.builder().CreateNeg(ptr_expr.second);

    // Create GEP.
    ret.kind = ptr.kind;
    ret.val = ctx.builder().CreateInBoundsGEP(gep_stride, ptr_expr.first,
                                              ptr_expr.second);

    // If we have to negate the result:
    // e.g. expr = idx - ptr;
    // --> idx - ptr = - (ptr - idx)
    // --> the above GEP computes ptr - idx.
    //
    // *** This is heavily discouraged, but it's part of the language.
    if (negate_res) {
      ret.val = ctx.builder().CreateNeg(ret.val);
    }

    return ret;
  }
  case Binop::Mul:
  case Binop::Div:
  case Binop::Mod:
  case Binop::Lshift:
  case Binop::Rshift:
  case Binop::Bitand:
  case Binop::Bitor:
  case Binop::Xor: {
    auto r_eval = rhs.codegen(ctx);
    return expr_arithmetic(op, lhs_type, l_eval, r_eval, ctx);
  }

  default:
    assert(false && "Assignment operator sent to binop_expr.");
  }
}

// This needs rethinking
// --> if the op is going to short-circuit,
// --> the rhs cannot be evaluated until later.
static LLVMExprCodegen binop_expr(Binop op, ASTExpr &lhs, ASTExpr &rhs,
                                  Llctx &ctx) {
  auto word_type = get_word_type(ctx);
  // Eval LHS,
  // Eval RHS,
  // Handle Lhs.kind != rhs.kind (ptr vs byte vs word).
  // (pointer should -probably- clobber.)
  // ->> pointer op pointer => perform op.
  // ->> byte op byte => perform op.
  // ---
  // ** assert these 3 shapes if there needs to be a swap.
  // ->> word op byte (or vice versa) => zext byte and perform op.
  // ->> word op pointer (or vice versa) => +- => GEP, otherwise IntToPtr &
  // perform op.
  //     -> byte pointer arithmetic needs to be byte arithmetic.
  // ->> byte op pointer => zext byte, follow word op pointer.

  // Easiest would be to swap lhs/rhs to avoid a combinatorial explosion,
  // since this happens to do arithmetic/logic/relational operators.
  //
  // See each shape function for impl.

  auto l_eval = lhs.codegen(ctx);

  auto r_eval = rhs.codegen(ctx);
  assert(l_eval.kind != ExprKind::Unknown &&
         "use-before-declare l_eval in binop.");

  assert(r_eval.kind != ExprKind::Unknown &&
         "use-before-declare r_eval in binop.");

  // Handle foreign: -treat as word-
  if (l_eval.kind == ExprKind::Foreign) {
    l_eval.kind = ExprKind::Word;
    l_eval.val = ctx.builder().CreateLoad(word_type, l_eval.val);
  }

  if (r_eval.kind == ExprKind::Foreign) {
    r_eval.kind = ExprKind::Word;
    r_eval.val = ctx.builder().CreateLoad(word_type, r_eval.val);
  }

  if (l_eval.kind != r_eval.kind && !both_pointers(l_eval.kind, r_eval.kind)) {
    LLVMExprCodegen tmp;
    bool swap = false;

    // If the lhs is ptr
    if (is_pointer(l_eval.kind)) {
      tmp = l_eval;
      l_eval = r_eval;
      r_eval = tmp;

      // At least 1 swap took place.
      swap = true;
    }
    // If there's a pointer, it's on rhs.
    // If the rhs is a word, swap it to the lhs.
    if (r_eval.kind == ExprKind::Word) {
      tmp = r_eval;
      r_eval = l_eval;
      l_eval = tmp;
      assert(
          !swap &&
          "Multiple swaps in binop_expr shaping when rhs expected to be ptr.");
    }

    bool a1 = l_eval.kind == ExprKind::Word && r_eval.kind == ExprKind::Byte;
    bool a2 = l_eval.kind == ExprKind::Word && is_pointer(r_eval.kind);
    bool a3 = l_eval.kind == ExprKind::Byte && is_pointer(r_eval.kind);
    assert((a1 || a2 || a3) && "Expr swap shapes don't hold after swapping.");
    assert((a1 ^ a2 ^ a3) && "Shapes aren't mutually exclusive as assumed.");
    if (a1)
      return binop_shape_2(op, l_eval, r_eval, ctx, swap);
    if (a2)
      return binop_shape_3(op, l_eval, r_eval, ctx, swap);
    if (a3)
      return binop_shape_4(op, l_eval, r_eval, ctx, swap);

    assert(false && "Unreachable: one of 4 binop shapes has to be true.");
  } else {
    return binop_shape_1(op, l_eval, r_eval, ctx);
  }
}

// For the most part this is "correct"
// and the CFG for the RHS short circuit behavior in
// L-and is correct
// -> it's just an unfortunate annoyance that the RHS mustn't be evaluated
//    until -right- at the binop.
//
// --> this should probably become -the- binop function and instead call out to
//     the other "shape" functions to handle the pointer-byte pointer-word,
//     byte-word "shapes"
LLVMExprCodegen binop_shape_1(Binop op, LLVMExprCodegen lhs,
                              LLVMExprCodegen rhs, Llctx &ctx, bool swap) {

  // This is required for short-circuiting.
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "A ternary can only be inside a function.");

  auto word_type = get_word_type(ctx);
  // This type may not actually get used.
  Type *type;
  bool is_ptr = false;
  if (is_pointer(lhs.kind)) {
    is_ptr = true;
    type = PointerType::get(ctx.ctx(), 0);
  } else if (lhs.kind == ExprKind::Byte) {
    type = Type::getInt8Ty(ctx.ctx());
  } else {
    // This -has- to be true, or I've got another bug.
    assert(lhs.kind == ExprKind::Word &&
           "Invalid ExprKind fallthrough into shape_1.");
    type = get_word_type(ctx);
  }

  // No casting should be required, the type is known,
  // and both halves are already evaluated, so their .val member
  // should be expected to be it's IR for the binop.

  // Create a gigantic branch table to return the correct evaluation.
  LLVMExprCodegen ret;
  ret.kind = (is_pointer(lhs.kind)) ? ExprKind::Pointer : lhs.kind;

  // If there was a swap, swap back to recover the expr semantics.
  if (swap) {
    LLVMExprCodegen tmp;
    tmp = lhs;
    lhs = rhs;
    rhs = tmp;
  }

  // Assign ret.val in the switch block.
  switch (op) {
  case Binop::Lor: {
    // lhs -> lhs.val, neq zero
    // rhs -> rhs.val, neq zero
    // return  lhs bit-or RHS
    // -> I -think- this is correct.
    auto zero = Constant::getNullValue(type);
    lhs.val = ctx.builder().CreateICmpNE(lhs.val, zero, "to-bool");
    rhs.val = ctx.builder().CreateICmpNE(rhs.val, zero, "to-bool");

    // This is i1, so it needs to be Extended back.
    ret.val = ctx.builder().CreateOr(lhs.val, rhs.val);
    ret.val = ctx.builder().CreateZExt(ret.val, word_type);
    if (is_ptr) {
      // --This should be opaque pointer type.
      ret.val = ctx.builder().CreateIntToPtr(ret.val, type);
    }
    break;
  }
  case Binop::Land: {
    // lhs -> lhs.val, neq zero
    // rhs -> rhs.val, neq zero
    // return  lhs bit-AND RHS
    auto zero = Constant::getNullValue(type);
    auto else_bb = BasicBlock::Create(ctx.ctx(), "else_bb", parent_fn);
    auto merge = BasicBlock::Create(ctx.ctx(), "merge", parent_fn);

    // LHS evaluation happens in current block.
    auto left_expr = ctx.builder().GetInsertBlock();
    // This is the LHS of the phi node.
    // It should already be the type it needs to be
    lhs.val = ctx.builder().CreateICmpNE(lhs.val, zero, "to-bool");

    // This needs to short circuit --> if the lhs is 0,
    // this skips the rhs evaluation.
    auto bool_zer = Constant::getNullValue(Type::getInt1Ty(ctx.ctx()));
    auto sh_circ =
        ctx.builder().CreateICmpEQ(lhs.val, bool_zer, "lhs-short-circuit");

    // Compare based on sh_circ.
    ctx.builder().CreateCondBr(sh_circ, merge, else_bb);
    // Swap to writing in the else block.
    ctx.builder().SetInsertPoint(else_bb);
    rhs.val = ctx.builder().CreateICmpNE(rhs.val, zero, "to-bool");
    // Create the RHS of a PHI node.
    auto binop_ret = ctx.builder().CreateAnd(lhs.val, rhs.val);
    // Unconditionally branch to merge.
    ctx.builder().CreateBr(merge);

    // Start writing the merge block for the phi node.
    ctx.builder().SetInsertPoint(merge);
    // Set up a PHI node.
    // -> to make it easier have it come in as i1
    auto b_type = Type::getInt1Ty(ctx.ctx());
    auto phi = ctx.builder().CreatePHI(b_type, 2, "L-and-sc");

    // These come in as -boolean-
    phi->addIncoming(lhs.val, left_expr);
    phi->addIncoming(binop_ret, else_bb);

    // Set return to be the phi node.
    // ZExt it back to the word size.
    ret.val = ctx.builder().CreateZExt(phi, word_type);
    if (is_ptr) {
      ret.val = ctx.builder().CreateIntToPtr(ret.val, type);
    }

    break;
  }

  case Binop::Eq: {
    // This returns i1, so this needs to be sign extended
    // and potentially bitcast.
    ret.val = ctx.builder().CreateICmpEQ(lhs.val, rhs.val);
    ret.val = ctx.builder().CreateZExt(ret.val, word_type);
    if (is_ptr) {
      // -- This is expected to be opaque ptr type.
      ret.val = ctx.builder().CreateIntToPtr(ret.val, type);
    }
    break;
  }

  case Binop::Neq: {
    // This returns i1, so this needs to be sign extended
    // and potentially bitcast.
    ret.val = ctx.builder().CreateICmpNE(lhs.val, rhs.val);
    ret.val = ctx.builder().CreateZExt(ret.val, word_type);
    if (is_ptr) {
      // -- This is expected to be opaque ptr type.
      ret.val = ctx.builder().CreateIntToPtr(ret.val, type);
    }
    break;
  }

  case Binop::Gt: {
    // This returns i1, so this needs to be sign extended
    // and potentially bitcast.
    ret.val = ctx.builder().CreateICmpSGT(lhs.val, rhs.val);
    ret.val = ctx.builder().CreateZExt(ret.val, word_type);
    if (is_ptr) {
      // -- This is expected to be opaque ptr type.
      ret.val = ctx.builder().CreateIntToPtr(ret.val, type);
    }
    break;
  }

  case Binop::GtEq: {
    // This returns i1, so this needs to be sign extended
    // and potentially bitcast.
    ret.val = ctx.builder().CreateICmpSGE(lhs.val, rhs.val);
    ret.val = ctx.builder().CreateZExt(ret.val, word_type);
    if (is_ptr) {
      // -- This is expected to be opaque ptr type.
      ret.val = ctx.builder().CreateIntToPtr(ret.val, type);
    }
    break;
  }

  case Binop::Lt: {
    // This returns i1, so this needs to be sign extended
    // and potentially bitcast.
    ret.val = ctx.builder().CreateICmpSLT(lhs.val, rhs.val);
    ret.val = ctx.builder().CreateZExt(ret.val, word_type);
    if (is_ptr) {
      // -- This is expected to be opaque ptr type.
      ret.val = ctx.builder().CreateIntToPtr(ret.val, type);
    }
    break;
  }

  case Binop::LtEq: {
    // This returns i1, so this needs to be sign extended
    // and potentially bitcast.
    ret.val = ctx.builder().CreateICmpSLE(lhs.val, rhs.val);
    ret.val = ctx.builder().CreateZExt(ret.val, word_type);
    if (is_ptr) {
      // -- This is expected to be opaque ptr type.
      ret.val = ctx.builder().CreateIntToPtr(ret.val, type);
    }
    break;
  }

  case Binop::Plus: {
    ret.val = ctx.builder().CreateAdd(lhs.val, rhs.val);
    break;
  }

  case Binop::Minus: {
    ret.val = ctx.builder().CreateSub(lhs.val, rhs.val);
    break;
  }

  case Binop::Mul: {
    ret.val = ctx.builder().CreateMul(lhs.val, rhs.val);
    break;
  }

  case Binop::Div: {
    ret.val = ctx.builder().CreateSDiv(lhs.val, rhs.val);
    break;
  }
  case Binop::Mod: {
    ret.val = ctx.builder().CreateSRem(lhs.val, rhs.val);
    break;
  }

  case Binop::Lshift: {
    ret.val = ctx.builder().CreateShl(lhs.val, rhs.val);
    break;
  }

  case Binop::Rshift: {
    ret.val = ctx.builder().CreateLShr(lhs.val, rhs.val);
    break;
  }

  case Binop::Bitand: {
    ret.val = ctx.builder().CreateAnd(lhs.val, rhs.val);
    break;
  }

  case Binop::Bitor: {
    ret.val = ctx.builder().CreateOr(lhs.val, rhs.val);
    break;
  }

  case Binop::Xor: {
    ret.val = ctx.builder().CreateXor(lhs.val, rhs.val);
    break;
  }
  default:
    assert(false && "Assignment binop operator sent to binop_shape_1");
  }

  return ret;
}

// Shape 2: word op byte
// --> Zext byte and call binop_shape_1.
LLVMExprCodegen binop_shape_2(Binop op, LLVMExprCodegen lhs,
                              LLVMExprCodegen rhs, Llctx &ctx, bool swap) {

  // This is more of a sanity debugging assert.
  // This -should- not be possible.
  assert(rhs.kind == ExprKind::Byte && "Non-byte rhs sent to binop_shape_2");
  assert(lhs.kind == ExprKind::Word && "Non-Word lhs sent to binop_shape_2");

  // Zext the rhs into word.
  rhs.kind = ExprKind::Word;
  rhs.val = ctx.builder().CreateZExt(rhs.val, get_word_type(ctx));
  // Call shape 1; the rest of the logic is the same.
  return binop_shape_1(op, lhs, rhs, ctx, swap);
}

// Shape 3: word op pointer
// --> For +/-, this should return GEP, and "promote" the expression to
// pointer.
// ** NOTE: return here to fix things once pointers/arrays are separated.
//
// --> For the remaining operations:
//     I'm not sure if pointer should clobber here, because the expression
//     doesn't really make a whole lot of sense:
//     - what does: 20 * &arr  mean?
//     - what does: &arr <= 20 or 20 >= &arr mean?
//     - It seems the most logical to treat as word and propagate the
//     problem
//       upward.
LLVMExprCodegen binop_shape_3(Binop op, LLVMExprCodegen lhs,
                              LLVMExprCodegen rhs, Llctx &ctx, bool swap) {

  // This is more of a sanity debugging assert.
  // This -should- not be possible.
  assert(is_pointer(rhs.kind) && "Non-pointer rhs sent to binop_shape_3");
  assert(lhs.kind == ExprKind::Word && "Non-Word lhs sent to binop_shape_3");

  LLVMExprCodegen ret;
  // Handle +/- -> GEP
  Type *gep_stride = (rhs.kind == ExprKind::BytePointer)
                         ? Type::getInt8Ty(ctx.ctx())
                         : get_word_type(ctx);

  // Handle pointer-arithmetic case.
  if (op == Binop::Plus) {
    ret.kind = ExprKind::Pointer;
    ret.val = ctx.builder().CreateInBoundsGEP(gep_stride, rhs.val, lhs.val);
    return ret;
  } else if (op == Binop::Minus) {
    ret.kind = ExprKind::Pointer;
    // Negate lhs for the subtraction.
    lhs.val = ctx.builder().CreateNeg(lhs.val);
    ret.val = ctx.builder().CreateInBoundsGEP(gep_stride, rhs.val, lhs.val);
    return ret;
  }

  // The rest of the operands are the same as shape 1 if the remaining
  // expr binops are to be treated as "word"

  // Call PtrToInt on rhs.
  rhs.val = ctx.builder().CreatePtrToInt(rhs.val, get_word_type(ctx));
  // Propagate to shape 1
  // --> if the swap needs to happen, it'll get swapped in shape 1
  return binop_shape_1(op, lhs, rhs, ctx, swap);
}

// Shape 4: byte op pointer
// --> zext byte and call binop_shape_3
LLVMExprCodegen binop_shape_4(Binop op, LLVMExprCodegen lhs,
                              LLVMExprCodegen rhs, Llctx &ctx, bool swap) {
  // This is more of a sanity debugging assert.
  // This -should- not be possible.
  assert(is_pointer(rhs.kind) && "Non-pointer rhs sent to binop_shape_4");
  assert(lhs.kind == ExprKind::Byte && "Non-Byte lhs sent to binop_shape_4");

  // Zext the lhs into word.
  lhs.kind = ExprKind::Word;
  lhs.val = ctx.builder().CreateZExt(lhs.val, get_word_type(ctx));
  // Call shape 3: the rest of the logic is the same.
  return binop_shape_3(op, lhs, rhs, ctx, swap);
}

// ------------- MAIN ---------------------------------
bool generate_main_entry_point(Llctx &ctx) {
  // Get the function pointer for main.

  auto eh_main = ctx.get_function(main_name());

  // If this fires, there's an issue with the name mangling.
  // --This function only gets called if there's a main function detected.
  assert(eh_main && "No main function found in Llctx.");

  ctx.start_new_function();

  auto word_type = get_word_type(ctx);
  auto ptr_type = PointerType::get(ctx.ctx(), 0);
  auto libc_int_type = get_libc_int_type(ctx);

  auto f_type =
      FunctionType::get(libc_int_type, {libc_int_type, ptr_type}, false);

  // This has to match libc's "main" (as far as I know).
  auto fn =
      Function::Create(f_type, Function::ExternalLinkage, "main", ctx.mod());

  // Create a basic block.
  auto bb = BasicBlock::Create(ctx.ctx(), "main", fn);
  ctx.builder().SetInsertPoint(bb);

  // Generate argc/argv and register as arguments.
  // Argc
  auto fn_args = fn->args();

  auto argc = fn_args.begin();
  argc->setName("argc");
  auto argc_alloca = ctx.builder().CreateAlloca(libc_int_type, nullptr, "argc");
  ctx.builder().CreateStore(argc, argc_alloca);
  // Argv
  auto argv = (fn_args.begin() + 1);
  argv->setName("argv");

  // -> prep Nargs, Arg
  // -> Nargs is argc - 1 (argc is always at least 1)
  // -> Args is gep (argv, +1);

  // No need to load again -> just ZExt argc.
  Value *narg = argc;
  narg = ctx.builder().CreateZExt(narg, word_type, "libc_int_to_word");
  // Decrement by one.
  narg = ctx.builder().CreateSub(narg, ConstantInt::get(word_type, 1),
                                 "adjust_argc");
  // Create Arg, is argv + 1.
  // --Just use opaque pointer type (is char*)
  Value *arg = ctx.builder().CreateInBoundsGEP(
      ptr_type, argv, {ConstantInt::get(word_type, 1)}, "adjust_argv");

  // Create the function call.
  auto eh_f_type = FunctionType::get(word_type, {word_type, ptr_type}, false);
  // Call the Ehmain function.
  // --These -always- return a word.
  Value *ret =
      ctx.builder().CreateCall(eh_f_type, eh_main, {narg, arg}, "eh_main");

  // Bitcast ret to libc_int_type and return it.
  ret = ctx.builder().CreateTrunc(ret, libc_int_type);
  ctx.builder().CreateRet(ret);

  // Run the verifier over it to make sure the IR is correct.
  // verifyFunction returns 0 on success, 1 on an error.
  auto ok = !verifyFunction(*fn);

  if (!ok) {
    std::cerr << "Failed to compile main entry-point function" << std::endl;
  }

  return ok;
}

//--------------GLOBAL---------------------------------

// TODO: add a sentinel flag to flip in Llctx to notify whether there's a
// "main" function. There's a function in the name manging namespace:
// is_main( string )
// -> call is_main(m_name) and flip accordingly
// -> per the semantics of the language, only the -first- declaration should
// be
//    used.
// -> I've yet to fully enforce/track that, but, I think this should
// probably
//    skip compiling a second main and throw a warning.
Value *ASTFnDefn::codegen(Llctx &ctx) {
  // Clear the context to start creating a new fn.
  ctx.start_new_function();

  // One caveat:
  // -- If this function's name is an Eh "main" and there's already an
  //    Eh "main", warn and skip codegen.
  //
  // --> per the specification, it's allowed to have multiple definitions
  //     of the same identifier, but only the first occurrence is
  //     codegen'd.
  if (is_main(m_name) && ctx.has_main()) {
    // TODO: swap this to proper error reporting
    // -> easier to do with additional location data.
    std::cerr << "Multiple definitions of \"main()\"."
              << "Subsequent defintions get ignored." << std::endl;
    return nullptr;
  }

  auto word_type = get_word_type(ctx);
  auto ptr_type = PointerType::get(ctx.ctx(), 0);
  auto f_type = FunctionType::get(word_type, {word_type, ptr_type}, false);

  // Create the function prototype
  auto fn =
      Function::Create(f_type, Function::ExternalLinkage, m_name, ctx.mod());

  // NOTE: fn -> addAttribute(Attribute::MustProgress); can be used
  // to get the optimizer to scrub infinite loops/gotos.
  // --This isn't -really- part of the language; it's a C thing, so I'm
  // hesitant
  //   to slap that on, but it could be a decision to be exposed if a
  //   "modernize" toggle is implemented.
  //
  // TODO:
  // *** If Os/Oz are set (add this info to the llctx),
  //     this needs to addAttribute(...), see LlvmIrDriver optimize.

  // Create the starting block
  auto bb = BasicBlock::Create(ctx.ctx(), "entry", fn);
  ctx.builder().SetInsertPoint(bb);

  // Name Nargs/Args -> these are to be mangled during lexing.
  // std::vector<std::string> arg_names = {"__EhNargs", "__EhArg"};

  // Create an alloca for Nargs and Arg
  // --> since we're already -at- the entry block, the temp builder isn't
  // necessary (I don't think?).
  // Just create the args.
  auto fn_args = fn->args();

  // Narg
  auto narg = fn_args.begin();
  narg->setName(nargs_name());
  // Create the alloca
  auto narg_alloca =
      ctx.builder().CreateAlloca(word_type, nullptr, nargs_name());
  ctx.builder().CreateStore(narg, narg_alloca);
  // Add "__EhNargs" to the symbol table as a named alloca
  // -> it's syntactically a stdlib call, but in-practice it's much easier
  // to
  //    treat as a pseudofunction that just loads the word.
  ctx.add_fn_arg(nargs_name(), narg_alloca);

  auto eh_arg = (fn_args.begin() + 1);
  eh_arg->setName(arg_name());
  // So, this is a pain in the bum <3
  // --The local allocas don't quite let this be as simple as planned.
  // Add to the fn_args and just catch the name on lookup.
  ctx.add_fn_arg(arg_name(), eh_arg);

  // For the remaining parameters, store their GEP
  // -i.e. store the pointer-arithmetic computation so that
  //  the resulting address points to a word that can be loaded.
  //
  //  --> at runtime, this will result in UB if a caller doesn't supply the
  //  correct number of args.
  for (size_t i = 0; i < m_args.size(); ++i) {
    // I'm not actually sure if the name is -particularly- necessary, but it
    // may be handy for debugging.
    auto slot = ctx.builder().CreateInBoundsGEP(
        word_type, eh_arg, {ConstantInt::get(word_type, i)},
        m_args[i] + ".addr");
    // Create a binding in the fn_args map.
    ctx.add_fn_arg(m_args[i], slot);
  }

  // Codegen the body of the function.
  m_block->codegen(ctx);
  // Get the location of the cursor to check if it has a return value.
  auto end_block = ctx.builder().GetInsertBlock();
  if (!end_block->getTerminator()) {
    // Create an implicit return
    auto ret_val = UndefValue::get(word_type);
    ctx.builder().CreateRet(ret_val);
  }

  // Validate the function
  // ** verifyFunction returns true if it breaks llvm rules.
  //    Otherwise, it returns false.
  auto ok = !verifyFunction(*fn);
  if (!ok) {
    // This needs to de-mangle the name before printing to stderr
    // print out an error warning.
    std::cerr << "Failed to compile function: " << m_name << std::endl;
    // I'm not sure whether this should be a hard assert.
    // Or whether it should just try and codegen as much as possible.
  }

  // Add the function to the named functions map
  // --> I -assume- this will be faster for lookup.
  ctx.add_function(m_name, fn);

  // Update the ctx if this module's name is an Eh "main"
  if (is_main(m_name)) {
    ctx.alert_has_main();
  }

  return nullptr;
}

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
  // std::cout << "Processing AST Global Array" << std::endl;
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
    // ASTExprList is expected to be lowered to an anonymous array and
    // return "Pointer" as its expr kind. All Pointer types need to be
    // constexpr cast to integer.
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
// --TODO: Refactor parser.y and ASTGlobalString to take std::string for
// initial
//         string instead of ASTStringConst,
//         Then reduce the branch to just the size tiebreak and string
//         resize.
Value *ASTGlobalString::codegen(Llctx &ctx) {
  // std::cout << "Processing AST Global String" << std::endl;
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
  // std::cout << "Processing AST Global Identifier" << std::endl;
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

// ** maybe propagate unknowns back up to where it's more relevant.
// -- It's only a bit sticky with function calls, so maybe don't.
// -- Not sure.
LLVMExprCodegen ASTVariableExpr::codegen(Llctx &ctx) {
  // std::cout << "Processing AST VariableExpr" << std::endl;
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
    // The actual unknown identifier would be helpful.
    std::cerr << "Unknown name: " << m_name << std::endl;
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
  // std::cout << "Processing AST ExprList" << std::endl;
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
    // -- Since ASTExprList can be arbitrarily nested, ASTExprList can
    // appear recursively.
    //
    // ASTGlobalIdentifier's codegen just performs a symbol lookup
    // and returns ExprKind Pointer.
    // --The values for all globals decay to "pointer."
    //
    // ASTExprList is expected to be lowered to an anonymous array and
    // return "Pointer" as its expr kind. All Pointer types need to be
    // constexpr cast to integer.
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

// The complexity is buried in the above binop functions.
LLVMExprCodegen ASTBinop::codegen(Llctx &ctx) {
  // std::cout << "Processing AST Binop" << std::endl;
  auto binop_cat = binop_category(m_op);
  switch (binop_cat) {
  case BinopCategory::Assign:
    return binop_assignment(*m_lhs.get(), *m_rhs.get(), ctx);
  case BinopCategory::AugAssign:
    return binop_aug_assign(m_op, *m_lhs.get(), *m_rhs.get(), ctx);
  case BinopCategory::Expr:
    // TODO: swap this back to binop_expr once testing done and other
    // binop-functions removed.
    return binop_expr_2(m_op, *m_lhs.get(), *m_rhs.get(), ctx);
  default:
    assert(false && "Unreachable case in binop codegen.");
  }
}
LLVMExprCodegen ASTUnaryop::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTUnary" << std::endl;
  // Valid unary operations are:
  // - Unop::Addr***
  // - Unop::Neg -> negate
  // - Unop::LNot -> logical not
  // - Unop::BitNot -> one's complement
  //
  // Anything else is invalid
  // ***Address needs to interrogate for valid lvalues:
  //   ASTVariableExpr, ASTStringDeref, ASTWordDeref.
  // --Anything else is invalid and should throw an error.
  // --ASTVariableExpr is just a cast & lookup
  // --AST*Deref is just a cast & address()
  //
  // The other Unary ops are straightforward codegen.
  LLVMExprCodegen ret;

  // ** NOTE: with how frequently this gets called,
  // it should be a private member getter so that the pointer types
  // can all be pre-computed at the construction of a new llc_ctx
  auto word_type = get_word_type(ctx);
  auto ptr_type = PointerType::get(ctx.ctx(), 0);
  switch (m_op) {
  case Unop::Addr: {
    ret.kind = ExprKind::Pointer;
    auto type = m_expr->type();
    if (type == ASTType::ASTVariableExpr) {
      auto &node = *static_cast<ASTVariableExpr *>(m_expr.get());
      // Perform the lookup.
      auto addr = lookup_addr(ctx, node.name());
      // TODO: proper error handling.
      assert(addr.first && "Use before declare in ASTUnaryOp");
      ret.val = addr.first;
    } else if (type == ASTType::ASTWordDeref) {
      auto &node = *static_cast<ASTWordDeref *>(m_expr.get());

      // NOTE: this is best-effort currently and falls back to lhs is ptr
      // if it can't figure out -which- is the pointer.
      // --This may become more robust once the array/pointer issue is
      // reasoned out. But if someone supplies &(scalar[scalar]) or similar,
      // (and the rhs is a stored pointer) then it's going to compute the
      // wrong address. *If &(scalar[scalar]) on two real scalars, that is
      // UB and is an error.
      //
      // For now, do not be a heathen, please.
      ret.val = node.address(ctx);
    } else if (type == ASTType::ASTStringDeref) {
      auto &node = *static_cast<ASTStringDeref *>(m_expr.get());
      // Again, this is best-effort, but there are more rules in place.
      // The LHS must be the absolute pointer and thus
      // scalar{ptr} is UB and will be a runtime error.
      ret.val = node.address(ctx);
    } else {
      assert(false && "Cannot take address of rvalue.");
    }
    break;
  }
  case Unop::Neg: {
    auto expr = m_expr->codegen(ctx);
    // Since it's not explicitly defined, this could just bitcast to word
    // and be done with it.
    // --the caller has to then bitcast back to what it needs to be if the
    // value is incorrect
    // --> this doesn't really save much time, so might as well just do it
    // here.
    ret.kind = expr.kind;
    switch (expr.kind) {
    // This will just operate on the type itself.
    case ExprKind::Byte:
    case ExprKind::Word: {
      ret.val = ctx.builder().CreateNeg(expr.val);
      break;
    }
    case ExprKind::Unknown: {
      assert(false && "Use before declare in unop.");
    }
    // The rest are pointers.
    default: {
      // Cast to a pointer.
      auto val = ctx.builder().CreatePtrToInt(expr.val, word_type);
      // Negate
      val = ctx.builder().CreateNeg(val);
      // Then cast back.
      ret.val = ctx.builder().CreateIntToPtr(val, ptr_type);
    }
    }
    break;
  }
  case Unop::Lnot: {
    // This return type has to be "word", since logical not is either 0 or 1
    ret.kind = ExprKind::Word;
    auto expr = m_expr->codegen(ctx);
    auto val = cast_to_word(expr.val, expr.kind, ctx);
    // ICmp it with 0 to create logical not.
    // This is i1, so it needs to be zexted back.
    ret.val = ctx.builder().CreateICmpEQ(val, ConstantInt::get(word_type, 0));
    ret.val = ctx.builder().CreateZExt(ret.val, word_type);
    break;
  }
  case Unop::Bitnot: {
    // This one can be whatever the original type was, but needs pointer
    // casting.
    auto expr = m_expr->codegen(ctx);
    ret.kind = expr.kind;
    switch (expr.kind) {
    // This will just operate on the type itself.
    case ExprKind::Byte:
    case ExprKind::Word: {
      ret.val = ctx.builder().CreateNot(expr.val);
      break;
    }
    case ExprKind::Unknown: {
      assert(false && "Use before declare in unop.");
    }
    // The rest are pointers.
    default: {
      // Cast to a pointer.
      auto val = ctx.builder().CreatePtrToInt(expr.val, word_type);
      // Negate
      val = ctx.builder().CreateNot(val);
      // Then cast back.
      ret.val = ctx.builder().CreateIntToPtr(val, ptr_type);
    }
    }
    break;
  }
  default:
    assert(false && "Invalid unop in ASTUnop codegen.");
  }

  return ret;
}

// NOTE: as mentioned above the InBounds contract is not enforced by llvm.
// An incorrect program indexing out of bounds is UB, and optimization
// passes will make this difficult to differentiate between an
// implementation error and a genuine program error.
// --i.e. test on correct programs first to make sure the implementation is
// correct.
//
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
    break;
  }
  case ExprKind::Function:
  case ExprKind::Unknown:
    assert(false && "TODO: Handle error when trying to supply fn/unknown "
                    "address in array deref.");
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
    break;
  }

  case ExprKind::Function:
  case ExprKind::Unknown:
    assert(false && "TODO: Handle error when trying to supply fn/unknown "
                    "address in array deref.");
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
    // i.e. cases like 1[arr[n]], when arr[n] dereferences to another
    // pointer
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
  // std::cout << "Processing ASTWordDeref" << std::endl;
  auto type = get_word_type(ctx);
  auto addr = address(ctx);

  // Create the load
  auto load = ctx.builder().CreateLoad(type, addr);

  // The load produces a "Word" as far as this array dereference is
  // concerned. See above NOTE.
  LLVMExprCodegen ret;
  ret.val = load;
  ret.kind = ExprKind::Word;
  return ret;
}

Value *ASTStringDeref::address(Llctx &ctx) {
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
    break;
  }

  case ExprKind::Function:
  case ExprKind::Unknown:
    assert(false && "TODO: Handle error when trying to supply fn/unknown "
                    "address in string deref.");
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
    break;
  }

  case ExprKind::Function:
  case ExprKind::Unknown:
    assert(false && "TODO: Handle error when trying to supply fn/unknown "
                    "address in string deref.");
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
    // must be the string pointer, 1{arr[n]} is strictly wrong and will
    // result in incorrect code.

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

  return addr;
}

LLVMExprCodegen ASTStringDeref::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTStringDeref" << std::endl;
  auto type = Type::getInt8Ty(ctx.ctx());
  Value *addr = address(ctx);

  // Create the load
  auto load = ctx.builder().CreateLoad(type, addr);

  // This dereference produces a byte.
  LLVMExprCodegen ret;
  ret.val = load;
  ret.kind = ExprKind::Byte;
  return ret;
}

// NOTE: the above byte/string dereference impls should have
// most of what's there factored out (i.e.) functions that return the
// computed address.
//
// --These need to do -some- level of expr checking:
//   --Word/String Deref -> (above note) -> create load -> create add ->
//   create store and such.
//   --VariableExpr -> symbol table lookup (factor out of VariableExpr),
//   then
//     same as above.
//
//   --Otherwise: is undefined -> codegen() -> create load ... and so on.
//
//   NOTE: a fair amount of this could could be factored out into a
//   function. The only differing behavior between pre and Post is that Post
//   requires to return a subtraction.
//   -- For now, just kung-fu copy-paste the code.
//
// TODO: once a solution has been reasoned out for ExprKind::Pointer vs
// array, come back to this and factor out the bulk of the top level code +
// the switch case into a utility function. Most of the code between Pre and
// PostIncDec is identical.
LLVMExprCodegen ASTPreIncDec::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTPreIncDec" << std::endl;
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
  // baked in to the representation (i.e. Addresses point to words and not
  // the starting byte).
  //
  //
  // TODO: come back to this once a solution has been fully reasoned out.
  case ExprKind::Pointer: {
    assert(false && "TODO: figure out how to actually handle "
                    "arrays/strings in PreIncDec");
    // auto pre_incr = ConstantInt::get(type, diff, true, false);
    // ret.val = ctx.builder().CreateInBoundsGEP(type, lookup.first,
    // {pre_incr}); Update the symbol table, oh wait... crap.
  }
  // See above TODO. This probably should just be treated as illegal.
  // At this time I don't have enough information to conclusively implement
  // how this should result in invalid code, lol.
  //
  // Assuming the pointer semantics are such that "pointers" point to words
  // and only words, an expression like str++ would have most likely have
  // resulted in an invalid program.
  //
  // Since the allocation for this is like the above "Pointer" --likely to
  // be "Array" I think this should explicitly result in an error that
  // prevents codegen--since it's a lot more work to try and replicate the
  // (likely) UB.
  case ExprKind::BytePointer: {
    assert(false && "TODO: figure out how to actually handle "
                    "arrays/strings in PreIncDec");
    // auto pre_incr = ConstantInt::get(type, diff, true, false);
    // ret.val =
    //     ctx.builder().CreateInBoundsGEP(byte_type, lookup.first,
    //     {pre_incr});
  }
  // This is rvalue and is thus invalid.
  case ExprKind::Function:
    assert(false &&
           "TODO: handle error for function identifer supplied to PreIncDec.");
  default:
    assert(false && "TODO: handle error for use-before-declare in PreIncDec.");
  }

  return ret;
}

// TODO: Once the above method gets factored out into a utility function,
// replace it so that this becomes a function call and then do the
// subtraction.
LLVMExprCodegen ASTPostIncDec::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTPostIncDec" << std::endl;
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
  // baked in to the representation (i.e. Addresses point to words and not
  // the starting byte).
  //
  //
  // TODO: come back to this once a solution has been fully reasoned out.
  case ExprKind::Pointer: {
    assert(false && "TODO: figure out how to actually handle "
                    "arrays/strings in PostIncDec");
    // auto pre_incr = ConstantInt::get(type, diff, true, false);
    // ret.val = ctx.builder().CreateInBoundsGEP(type, lookup.first,
    // {pre_incr}); Update the symbol table, oh wait... crap.
  }
  // See above TODO. This probably should just be treated as illegal.
  // At this time I don't have enough information to conclusively implement
  // how this should result in invalid code, lol.
  //
  // Assuming the pointer semantics are such that "pointers" point to words
  // and only words, an expression like str++ would have most likely have
  // resulted in an invalid program.
  //
  // Since the allocation for this is like the above "Pointer" --likely to
  // be "Array" I think this should explicitly result in an error that
  // prevents codegen--since it's a lot more work to try and replicate the
  // (likely) UB.
  case ExprKind::BytePointer: {
    assert(false && "TODO: figure out how to actually handle "
                    "arrays/strings in PostIncDec");
    // auto pre_incr = ConstantInt::get(type, diff, true, false);
    // ret.val =
    //     ctx.builder().CreateInBoundsGEP(byte_type, lookup.first,
    //     {pre_incr});
  }
  // This is rvalue and is thus invalid.
  case ExprKind::Function:
    assert(false && "TODO: handle error for function identifer supplied to "
                    "PostIncDec.");
  default:
    assert(false && "TODO: handle error for use-before-declare in PostIncDec.");
  }

  return ret;
}

LLVMExprCodegen ASTFnCall::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTFnCall" << std::endl;
  auto word_type = get_word_type(ctx);
  auto ptr_type = PointerType::get(ctx.ctx(), 0);
  // Functions are all implicitly variadic, but the stack frame is handled
  // by this runtime.
  auto f_type = FunctionType::get(word_type, {word_type, ptr_type}, false);

  // Get the callee.
  // By the parsing invariants (lvalue checking), this is guaranteed to be
  // ASTVariableExpr or ASTWordDeref.
  // -> whatever it evaluates to, (lookup/loading), it can be assumed to be
  //    a callable.
  // -> Provided the implementation is correct for a correct piece of code,
  //    then it follows that the user has most likely made an error calling
  //    a non callable.

  // WHOOPS.
  LLVMExprCodegen callee;
  if (m_lvalue->type() == ASTType::ASTVariableExpr) {
    auto &node = *static_cast<ASTVariableExpr *>(m_lvalue.get());
    auto addr_p = lookup_addr(ctx, node.name());
    if (addr_p.second == ExprKind::Unknown) {
      callee.kind = addr_p.second;
    } else {
      // Otherwise, try for a function/array address.
      callee = m_lvalue->codegen(ctx);
    }
  } else {

    callee = m_lvalue->codegen(ctx);
  }
  if (callee.kind == ExprKind::Unknown) {
    // The only way for this to be Unknown is by lookup, so
    // that means the expr has to be of type ASTVariableExpr.
    auto &node = *static_cast<ASTVariableExpr *>(m_lvalue.get());
    auto name = node.name();
    // Create a linkable function insert.
    // If there is no linked function with the given identifier, that's a
    // link-time error
    // --> all functions called in Eh programs are assumed to be eh
    // functions.
    // --> I think c_functions are actually best de-mangled in lexing, so
    //     this will not do any work.
    // --> eh functions will have their names mangled in lexing.
    auto f_callee = ctx.mod().getOrInsertFunction(name, f_type);
    callee.kind = ExprKind::Function;
    callee.val = f_callee.getCallee();
  }

  if (callee.kind == ExprKind::Byte) {
    assert(false &&
           "TODO: fix parsing bug, byte should never be lvalue in fncall.");
  }

  // Do a little bit of massaging if it's a word.
  if (callee.kind == ExprKind::Word) {
    callee.val = ctx.builder().CreateIntToPtr(callee.val, ptr_type);
  }

  // NOTE: This needs some further research, but I'm not sure whether
  // Function* do get recognized in the indirect method call below.
  // TODO: look up llvm source code for isa<Function*> or similar to see
  // whether that happens. If not, then explicitly branch on
  // ExprKind::Function to make a direct call.
  // --> if this is not the case, reorder the function shape to do args
  // first,
  //     then prepare the function call & branch on ExprKind::Function vs
  //     pointer (indirect).

  std::vector<Value *> args;
  args.reserve(m_args.size());

  for (auto &arg : m_args) {
    auto expr = arg->codegen(ctx);
    args.push_back(cast_to_word(expr.val, expr.kind, ctx));
  }

  // Create argc/argv (nargs/args for this local function).
  auto argv_p = prep_fn_argv(args, ctx);
  auto argc = argv_p.first;
  auto argv = argv_p.second;

  // Create the return.
  // All functions return "word."
  LLVMExprCodegen ret;
  ret.kind = ExprKind::Word;
  ret.val =
      ctx.builder().CreateCall(f_type, callee.val, {argc, argv}, "calltmp");

  return ret;
}
LLVMExprCodegen ASTNumber::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTNumber" << std::endl;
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
  // std::cout << "Processing ASTByte" << std::endl;
  // NOTE: this requires llvm version > 22.
  // -- for now just use getInt8Ty
  auto type = Type::getInt8Ty(ctx.ctx());

  auto val = ConstantInt::get(type, m_byte, true, false);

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
  // std::cout << "Processing ASTStringConst" << std::endl;
  // This creates a constant string array to be
  // emplaced in the global ".data" section
  auto data = ConstantDataArray::getString(ctx.ctx(), m_value, true);
  auto str_type = data->getType();
  // NOTE: not sure about ".lit" -> might be better to leave blank so its
  // internal name is the string literal.
  //
  // ** this has to be on the heap--apparently llvm will deallocate it
  // whence it's attached to a module.
  auto anon_arr = new GlobalVariable(
      ctx.mod(),                   // Reference to the given module
      str_type,                    // The internal string type for this target,
      true,                        // isConstant => read only
      GlobalValue::PrivateLinkage, // PrivateLinkage => only visible in
                                   // module. ExternalLinkage => visible
                                   // outside module
      data,                        // The actual interned string ptr.
      "" // The name-> right now is just left to default.
  );

  // "The address is not semantically significant. Just the constant is."
  anon_arr->setUnnamedAddr(
      GlobalValue::UnnamedAddr::Global); // This lets the optimizer
                                         // deduplicate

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
// ** Reason about this after looking a little closer at llvm & inline asm.
// ** Most likely, the tree node should be refactored to instead hold
//    concrete strings for most of everything.
// ** (i.e. remove ASTTwitOp and handle everything in ASTTwit.)
// TODO: ASTTwitOp::codegen
LLVMExprCodegen ASTTwitOp::codegen(Llctx &ctx) {
  assert(false && "TODO: Finish ASTTwitOp");
}

LLVMExprCodegen ASTTernary::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTTernary" << std::endl;
  auto type = get_word_type(ctx);
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "A ternary can only be inside a function.");
  auto then = BasicBlock::Create(ctx.ctx(), "then", parent_fn);
  auto else_bb = BasicBlock::Create(ctx.ctx(), "else", parent_fn);
  auto merge = BasicBlock::Create(ctx.ctx(), "else", parent_fn);

  auto cond_eval = m_test->codegen(ctx);
  // This is a "check for nonzero" to get i1 (boolean)
  Value *cmp = cast_to_word(cond_eval.val, cond_eval.kind, ctx);

  // Create the test.
  cmp = ctx.builder().CreateICmpNE(cmp, ConstantInt::get(type, 0));
  // Create the conditional branch.
  // --> if the test succeeds, we go to then, else else_bb
  ctx.builder().CreateCondBr(cmp, then, else_bb);

  // Switch to the else block, evaluate the expression and cache in a
  // variable for PN
  ctx.builder().SetInsertPoint(else_bb);
  auto else_val = m_else->codegen(ctx);
  else_bb = ctx.builder().GetInsertBlock();
  // Create an unconditional branch to "merge"
  ctx.builder().CreateBr(merge);

  // Do the same for "then"
  ctx.builder().SetInsertPoint(then);
  auto then_val = m_then->codegen(ctx);
  then = ctx.builder().GetInsertBlock();
  ctx.builder().CreateBr(merge);

  // Swap to write in the merge block
  ctx.builder().SetInsertPoint(merge);

  // Despite everything being "word",
  // some bitcasting needs to be done if the lhs/rhs don't agree.
  auto kind = then_val.kind;
  if (then_val.kind != else_val.kind &&
      !both_pointers(then_val.kind, else_val.kind)) {

    then_val.val = cast_to_word(then_val.val, then_val.kind, ctx);
    else_val.val = cast_to_word(else_val.val, else_val.kind, ctx);
    kind = ExprKind::Word;
  }

  // Since then/else have to agree, grab the type of one of them for the
  // return.
  auto return_type = then_val.val->getType();

  // Set up a PHI node
  auto phi = ctx.builder().CreatePHI(return_type, 2, "if_tmp");

  phi->addIncoming(then_val.val, then);
  phi->addIncoming(else_val.val, else_bb);

  LLVMExprCodegen ret;
  ret.val = phi;
  ret.kind = kind;
  return ret;
}
// -------------STATEMENTS-------------------------------
//
// NOTE: statements might make more sense to be void.
//    -- If these all end up returning nullptr (lol),
//    -- then switch the function signature.
Value *ASTAuto::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTAuto" << std::endl;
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

Value *ASTExtern::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTExtern" << std::endl;
  // NOTE: REMEMBER TO DOCUMENT THIS DECISION.
  // While it's -techincally- a use-before-declare bug if someone extern's a
  // global external before it's declared, it's more of a pain to implement
  // that.

  // Instead, this will just assume its foreign--since all global variables
  // are pointer anyway.

  // Foreign identifiers in rvalue contexts get implicitly loaded as a
  // scalar, Since it's assumed to be the intention. Only local and -known-
  // externs pointers will decay to their address in rvalue context. i.e.
  // use &id to get the address of a foreign/undeclared identifier.
  auto word_type = get_word_type(ctx);
  for (auto name : m_names) {
    // Check the extern map
    auto try_extern = ctx.get_extern(name);
    if (try_extern) {
      // For now, using assertions for impl errors--
      // A known extern also has known kind.
      assert(ctx.get_extern_kind(name) &&
             "No extern kind to accompany known global extern.");
      // Register its visibility.
      ctx.add_visible_extern(name, ExternIdKind::Local);
    } else {
      // Register a foreign identifier of type word.
      // It'll -be- a pointer and is expected to decay/cast to what it needs
      // to be to be able to use it. The bit-width is going to be the same
      // no matter what, so it's expected to be fine.
      auto foreign = ctx.mod().getOrInsertGlobal(name, word_type);
      ctx.add_foreign(name, foreign);
    }
  }

  return nullptr;
}
Value *ASTScalarVariable::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTScalarVariable" << std::endl;
  // Create an alloca for a "word" at the beginning of the function block.
  // get the parent (function).
  auto fn = ctx.builder().GetInsertBlock()->getParent();
  // Declarations are separate from initialization, so just create the
  // entry-block alloca.

  // It would be lovely to just cop CreateEntryBlockAlloca from
  // Kaleidoscope, but the alloca need to be handled differently for each.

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
  // std::cout << "Processing ASTArrayVariable" << std::endl;
  // Create an alloca for an array of words  at the beginning of the
  // function block. get the parent (function).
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
  // std::cout << "Processing ASTStringVariable" << std::endl;
  // To my knowledge, llvm uses i8* for its strings, so this
  // will effectively be an i8 array.

  auto fn = ctx.builder().GetInsertBlock()->getParent();
  auto tmp = IRBuilder<>(&(fn->getEntryBlock()), fn->getEntryBlock().begin());
  auto type = Type::getInt8Ty(ctx.ctx());
  auto arr_type = ArrayType::get(type, m_size + 1);
  auto alloca = tmp.CreateAlloca(arr_type, nullptr, m_name);
  // I'm not sure whether automatic strings have to be null-initialized or
  // not.
  // TODO: come back to this after further research --> it's most likely
  // supposed to be left completely uninitialized to place responsibility
  // on the programmer.
  // If not, and it should be null-initialized, uncomment these few lines
  // --- I believe per the spec it's supposed to be zero'd out
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // // Get the LLVM repr for said word.
  auto size_type = Type::getIntNTy(ctx.ctx(), ptr_size);
  auto size = ConstantInt::get(size_type, m_size + 1);
  tmp.CreateMemSet(alloca, ConstantInt::get(type, 0), size, MaybeAlign(1));

  ctx.add_auto(m_name, alloca, ExprKind::BytePointer);
  // This doesn't actually -need- to, nor probably should it get returned.
  // But until this is properly reasoned out, just return the alloca.
  return alloca;
}

Value *ASTGoto::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTGoto" << std::endl;
  auto block = ctx.get_goto_block(m_label);
  assert(block && "TODO: handle error for goto use-before-label.");
  // Create an unconditional branch (jump) to the goto block.
  ctx.builder().CreateBr(block);

  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "TODO: Figure out why the heck ASTGoto exists "
                      "outside of a function.");

  auto dead_bb =
      BasicBlock::Create(ctx.ctx(), "unreachable_after_goto", parent_fn);
  // Insert into an arbitrary "dead" basic block.
  ctx.builder().SetInsertPoint(dead_bb);
  return nullptr;
}

Value *ASTLabel::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTLabel" << std::endl;
  // Create the start of another "basic block" with insertion point,
  // then place in the Llctx for lookup.
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "TODO: Figure out why the heck ASTLabel exists "
                      "outside of a function.");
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
  // std::cout << "Processing ASTReturn" << std::endl;
  Value *ret_val;
  auto type = get_word_type(ctx);
  // TODO: remove the print statments from this pls.

  // If it's an empty return, treat it as "undefined."
  if (!m_retval) {
    ret_val = UndefValue::get(type);
  } else {
    // Otherwise, evaluate the expression, find out what it is, and bitcast
    // it.
    auto eval = m_retval->codegen(ctx);
    ret_val = cast_to_word(eval.val, eval.kind, ctx);
  }

  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "ASTReturn exists outside of a function.");

  // Create a return statement.
  ctx.builder().CreateRet(ret_val);
  // Fill in an empty "unreachable block"
  auto dead_bb =
      BasicBlock::Create(ctx.ctx(), "unreachable_after_return", parent_fn);
  // Insert into an arbitrary "dead" basic block.
  ctx.builder().SetInsertPoint(dead_bb);

  return nullptr;
}

Value *ASTIf::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTIf" << std::endl;
  auto type = get_word_type(ctx);
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "An if statement can only appear within a function.");

  auto then = BasicBlock::Create(ctx.ctx(), "then", parent_fn);
  auto merge = BasicBlock::Create(ctx.ctx(), "merge", parent_fn);

  // Create the "cond"/cmp test.
  auto cond_eval = m_cond->codegen(ctx);
  // This is a "check for nonzero" to get i1 (boolean)

  Value *cond = cast_to_word(cond_eval.val, cond_eval.kind, ctx);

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

    // Keep the else ptr up to date, in case we're in
    // a different block.
    else_bb = ctx.builder().GetInsertBlock();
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
  // --This should actually be an invariant, but keep it here for now
  //   and remove it once it's shown the invariant holds.
  then = ctx.builder().GetInsertBlock();
  if (!then->getTerminator())
    ctx.builder().CreateBr(merge);

  // Set the builder to point to the "merge" block for the rest of the
  // function.
  ctx.builder().SetInsertPoint(merge);
  return nullptr;
}

Value *ASTFor::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTFor" << std::endl;
  auto type = get_word_type(ctx);
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "An if statement can only appear within a function.");

  auto cond = BasicBlock::Create(ctx.ctx(), "loop_cond", parent_fn);
  // Loop body block
  auto then = BasicBlock::Create(ctx.ctx(), "body", parent_fn);
  // Loop Increment
  auto incr = BasicBlock::Create(ctx.ctx(), "increment", parent_fn);
  // Loop after block.
  auto merge = BasicBlock::Create(ctx.ctx(), "merge", parent_fn);
  // Push a loop context to the llctx.
  // (next = increment, break = merge)
  ctx.push_loop_context({incr, merge});
  // Emit the pre-loop expr (if it's there).
  if (m_start)
    m_start->codegen(ctx);

  // Unconditionally branch into cond
  ctx.builder().CreateBr(cond);

  // Set the inertion pt for cond block
  ctx.builder().SetInsertPoint(cond);
  // Emit expr-test into the cond block.
  // Create the "cond"/cmp test.
  auto cond_eval = m_test->codegen(ctx);
  // This is a "check for nonzero" to get i1 (boolean)
  Value *cmp = cast_to_word(cond_eval.val, cond_eval.kind, ctx);

  // Create the test.
  cmp = ctx.builder().CreateICmpNE(cmp, ConstantInt::get(type, 0));
  // Create the branch
  ctx.builder().CreateCondBr(cmp, then, merge);

  // Emit the body.
  ctx.builder().SetInsertPoint(then);
  m_body->codegen(ctx);
  // Pop the context after emitting the body.
  ctx.pop_loop_context();
  // Unconditionally branch into the increment step if we don't have a
  // terminator.
  // Since statements can have arbitrary control flow, we need to
  // keep things up to date and check for another terminator first.
  then = ctx.builder().GetInsertBlock();
  if (!then->getTerminator())
    ctx.builder().CreateBr(incr);

  // Emit the increment step.
  ctx.builder().SetInsertPoint(incr);
  if (m_step)
    m_step->codegen(ctx);
  // Unconditionally branch back to cond for the next loop iteration.
  // it's not possible for expressions to change the control flow.
  ctx.builder().CreateBr(cond);
  // Et voila.

  // Set the insertion to merge to continue emitting.
  ctx.builder().SetInsertPoint(merge);
  return nullptr;
}
// -- ASTWhile should basically be like the if-then-else
//    Except the then ends with a duplicate cond that jumps
//    back into the "then" body.
//
Value *ASTWhile::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTWhile" << std::endl;
  auto type = get_word_type(ctx);
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "An if statement can only appear within a function.");

  // ** since next/break necessitate this, there needs to be a cond block.
  // ** i.e. This can't be rotated to save on branching
  //    -> llvm's loop rotate can deal with this in an optimization pass.
  // Cond block -> jump back to this unconditionally after loop body..
  auto cond = BasicBlock::Create(ctx.ctx(), "loop_cond", parent_fn);
  // Loop body block
  auto then = BasicBlock::Create(ctx.ctx(), "body", parent_fn);
  // Loop end block.
  auto merge = BasicBlock::Create(ctx.ctx(), "merge", parent_fn);

  // Push a new Loop Context (cond = next, merge = break) to the llctx
  ctx.push_loop_context({cond, merge});
  // Branch unconditionally from this block into cond
  ctx.builder().CreateBr(cond);

  // Set the inertion pt for cond block
  ctx.builder().SetInsertPoint(cond);
  // Emit the icmp.
  auto cond_eval = m_cond->codegen(ctx);

  // This is a "check for nonzero" to get i1 (boolean)
  Value *cmp = cast_to_word(cond_eval.val, cond_eval.kind, ctx);
  // Create the test.
  cmp = ctx.builder().CreateICmpNE(cmp, ConstantInt::get(type, 0));
  // Create the branch
  ctx.builder().CreateCondBr(cmp, then, merge);

  // Move to the "then" block
  ctx.builder().SetInsertPoint(then);
  // Emit the body of the loop.
  m_body->codegen(ctx);
  // Pop the loop context.
  ctx.pop_loop_context();

  // Emit a branch back to the cond if we don't already have a terminator.
  then = ctx.builder().GetInsertBlock();
  if (!then->getTerminator())
    ctx.builder().CreateBr(cond);

  // Set the builder to point to the merge block for the rest of the parent
  // statements.
  ctx.builder().SetInsertPoint(merge);
  return nullptr;
}

// Similar idea as ASTWhile, except unconditional branch back into "then".
Value *ASTRepeat::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTRepeat" << std::endl;
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "A repeat block can only be in a function.");

  auto then = BasicBlock::Create(ctx.ctx(), "repeat", parent_fn);
  auto merge = BasicBlock::Create(ctx.ctx(), "merge", parent_fn);
  // Push a new loop context:
  // (then = next, merge = break)
  ctx.push_loop_context({then, merge});
  // Create unconditional branch to the then block for the repeat loop
  ctx.builder().CreateBr(then);
  ctx.builder().SetInsertPoint(then);
  // Emit the loop body.
  m_body->codegen(ctx);
  // Pop the loop context
  ctx.pop_loop_context();

  // Create uncondional branch back to then
  // In wherever BB we end up, emit a jump back to the top of "then"
  // If we don't already have a terminator, unconditionally jump back to
  // "then"
  if (!ctx.builder().GetInsertBlock()->getTerminator())
    ctx.builder().CreateBr(then);

  // Set the insertion point to the merge block to continue emitting code.
  // (i.e. the loop must be manually broken/jumped out of/returned from)
  ctx.builder().SetInsertPoint(merge);

  return nullptr;
}
Value *ASTLoopControl::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTLoopControl" << std::endl;
  // --- next/break aren't supposed to be used in loop contexts,
  // --- but it's not necessarily an error, I suppose?
  auto loop_ctx = ctx.loop_top();

  assert(loop_ctx &&
         "TODO: sus out impl bugs first, then determine how to implement "
         "error "
         "reporting for invalid break/next outside of loop contexts.");

  auto bb =
      (m_control == LoopControl::Break) ? loop_ctx->b_break : loop_ctx->b_next;
  // Create an unconditional branch to said block.
  ctx.builder().CreateBr(bb);
  // Create a dead block to capture IR that still emits following the
  // break/next.
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "A next/break always has to exist inside a function.");
  auto dead_bb =
      BasicBlock::Create(ctx.ctx(), "unreachable_after_loop_ctrl", parent_fn);

  ctx.builder().SetInsertPoint(dead_bb);
  return nullptr;
}

// NOTE: break-select semantics  aren't part of this language, so don't push
// a loop context.
Value *ASTWordSelect::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTWordSelect" << std::endl;
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "No parent function in ASTWordCase.");
  // Create a merge block for -after-
  // --> if the default case gets run, it needs to jump to the merge right
  // after.
  auto merge = BasicBlock::Create(ctx.ctx(), "sselect_merge", parent_fn);

  auto select = m_select->codegen(ctx);
  if (select.kind == ExprKind::Unknown) {
    assert(false && "TODO: handle use-before-declare in ASTWordSelect.");
  }

  // If it's a byte, zext it to a word.
  if (select.kind == ExprKind::Byte) {
    // TODO: warning message emission.
    // Zext the value to a word.
    select.val = ctx.builder().CreateZExt(select.val, get_word_type(ctx));
    select.kind = ExprKind::Word;
  }

  // If it's not already a word, it's a pointer, so cast to a word.
  if (select.kind != ExprKind::Word) {
    select.val = ctx.builder().CreatePtrToInt(select.val, get_word_type(ctx));
    select.kind = ExprKind::Word;
  }

  // Push a select context for evaluation
  ctx.push_select_context({select.val, merge});

  // Like with string case, default needs to be shoved to the back.
  move_default_case_last(m_cases);

  // Emit code for each of the cases
  // -> each of these will jump to merge if they don't terminate.
  int i = 0;
  for (auto &w_case : m_cases) {
    ctx.update_select_context_current_case(i++);
    w_case->codegen(ctx);
    // It is -expected- that each set of (possibly fallthrough) cases
    // ends up either in "default" -> branch always to merge.
    // or in the next basic block for creating a comparison branch.
  }

  ctx.pop_select_context();

  // -- This invariant is expected to hold; if it doesn't, then this is a
  // good place to look for malformed IR. If the cases contain a default,
  // then it will have been written into that branches to merge--and a
  // dead_block that is unreachable. If the cases do not contain a default,
  // then they'll need a branch-always to merge.
  //
  // Either way, the branch can be written in and the optimizer will just
  // elide the dead code from the default case dead_block in a pass.
  if (!ctx.builder().GetInsertBlock()->getTerminator())
    ctx.builder().CreateBr(merge);
  ctx.builder().SetInsertPoint(merge);
  return nullptr;
}
Value *ASTWordCase::codegen(Llctx &ctx) {
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "No parent function in ASTWordCase.");
  auto select_ctx = ctx.select_top();
  assert(select_ctx && "No select context in ASTWordCase.");

  auto s_ctx = *select_ctx;
  assert(s_ctx.b_merge && "No merge in ASTWordCase.");
  assert(s_ctx.select && "No select in ASTWordCase.");
  assert(s_ctx.case_no != -1 && "Case number not set in ASTWordCase.");

  // Create a vector of BB's for fallthrough cases + (default case or "next
  // block")
  auto w_cmps = std::vector<BasicBlock *>{};
  assert(!m_cmps.empty() && "Empty set of word comparisons in word case.");
  w_cmps.reserve(m_cmps.size());

  for (size_t i = 0; i < m_cmps.size(); ++i) {
    w_cmps.push_back(BasicBlock::Create(
        ctx.ctx(),
        "w_cmp_" + std::to_string(s_ctx.case_no) + "_" + std::to_string(i),
        parent_fn));
  }

  // Create an additional BasicBlock for the next stmt.
  auto then = BasicBlock::Create(ctx.ctx(), "then", parent_fn);
  for (size_t i = 0; i < m_cmps.size(); ++i) {
    // --> unpack lhs & rhs, codegen them.
    // 1. val = rhs - select
    // 2. val >= lhs.
    auto &w_pair = m_cmps[i];
    auto lhs = w_pair.first->codegen(ctx);
    // If lhs/rhs are already word, the operation is idempotent & just
    // returns the same ptr.
    lhs.val = cast_to_word(lhs.val, lhs.kind, ctx);
    auto rhs = w_pair.second->codegen(ctx);
    rhs.val = cast_to_word(rhs.val, rhs.kind, ctx);

    // Create the test value.
    // This is easiest to just do a logical and of:
    // select <= rhs.val
    // select >= lhs.val
    // And them together as boolean and let it be the comp.
    Value *min = ctx.builder().CreateICmpSGE(s_ctx.select, lhs.val, "in-min");
    Value *max = ctx.builder().CreateICmpSLE(s_ctx.select, rhs.val, "in-max");

    Value *test = ctx.builder().CreateAnd(min, max, "word_test");

    ctx.builder().CreateCondBr(test, then, w_cmps[i]);
    ctx.builder().SetInsertPoint(w_cmps[i]);
  }

  if (m_holds_default) {
    // Branch always into the -then- block.
    ctx.builder().CreateBr(then);
  }

  // Emit the "then" code.
  ctx.builder().SetInsertPoint(then);
  m_block->codegen(ctx);
  then = ctx.builder().GetInsertBlock();
  // Emit an unconditional branch to merge -->
  // see ASTStringCase for full comment explanation.
  // This invariant is expected to hold, but until proven,
  // this is guarded against.
  if (!then->getTerminator())
    ctx.builder().CreateBr(s_ctx.b_merge);

  // If we've got the default case, there needs to be a dummy block.
  if (m_holds_default) {
    auto dead_bb =
        BasicBlock::Create(ctx.ctx(), "unreachable_after_default", parent_fn);
    ctx.builder().SetInsertPoint(dead_bb);
    return nullptr;
  }

  // Otherwise, set the cursor back to the last w_cmp block.
  ctx.builder().SetInsertPoint(w_cmps.back());

  return nullptr;
}

// NOTE: this will have to call into the stdlib or libc.
//  .Equal(s1, s2) is expected to be typeset as part of the stdlib
//  -- if neither s1 nor s2 are null-terminated, then the function -will-
//     crash, since it's OOB, but that responsibility falls on the
//     programmer.
Value *ASTStringSelect::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTStringSelect" << std::endl;
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  auto merge = BasicBlock::Create(ctx.ctx(), "sselect_merge", parent_fn);

  assert(parent_fn && "No parent function in ASTStringSelect.");

  auto select = m_select->codegen(ctx);
  // If it's unknown, that's an error that needs to be dealt with.
  if (select.kind == ExprKind::Unknown) {
    assert(false && "TODO: handle use-before-declare in ASTStringSelect.");
  }

  // If the exprkind is a byte, that's an error, but don't correct it per
  // language rules. Instead, cast it to a word for chaos <3--but emit a
  // warning to make debugging easier.

  if (select.kind == ExprKind::Byte) {
    // TODO: warning message emission.
    // Zext the value to a word.
    select.val = ctx.builder().CreateZExt(select.val, get_word_type(ctx));
    select.kind = ExprKind::Word;
  }

  // If it's a word, assume it to be a pointer and cast it.
  auto ptr_type = PointerType::get(ctx.ctx(), 0);
  if (select.kind == ExprKind::Word) {
    select.val = ctx.builder().CreateIntToPtr(select.val, ptr_type);
    select.kind = ExprKind::BytePointer;
  }

  // Push the select ctx to the stack
  // --> If there is no terminator after the statement
  //     emission, there needs to be a branch-always to merge.
  ctx.push_select_context({select.val, merge});

  // NOTE: per the semantics as written (see section 10, p 26), it doesn't
  // necessitate that the default case has to be written last in the block
  // --but its codegen has to be done last.
  // --If there's more than one default case... well.. WHOOPS (print an
  // error msg).

  move_default_case_last(m_cases);

  // Emit code for each of the cases
  // -> each of these will jump to merge if they don't terminate.
  int i = 0;
  for (auto &s_case : m_cases) {
    // Update the current select context's case no.
    ctx.update_select_context_current_case(i++);
    // Codegen the case.
    s_case->codegen(ctx);
    // It is -expected- that each set of (possibly fallthrough) cases
    // ends up either in "default" -> branch always to merge.
    // or in the next basic block for creating a comparison branch.
    // --There should always be a branch into the next comparison branch
  }
  // Pop the select context
  ctx.pop_select_context();
  // If the cases contain a default, then it will have been written into
  // that branches to merge--and a dead_block that is unreachable. If the
  // cases do not contain a default, then they'll need a branch-always to
  // merge.
  //
  // Either way, the branch can be written in and the optimizer will just
  // elide the dead code from the default case dead_block in a pass.
  // -> this -should- be invariant, but I'm not yet confident that's always
  //    true.
  if (!ctx.builder().GetInsertBlock()->getTerminator())
    ctx.builder().CreateBr(merge);

  // Set the cursor to the merge block to continue writing code.
  ctx.builder().SetInsertPoint(merge);
  // Et voila.
  return nullptr;
}

Value *ASTStringCase::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTStringCase" << std::endl;
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "No parent function in ASTStringCase.");
  auto select_ctx = ctx.select_top();

  // NOTE: once bugs are sussed out, this can probably just dereference.
  assert(select_ctx && "No select context in ASTStringCase.");

  auto s_ctx = *select_ctx;
  assert(s_ctx.b_merge && "No merge in ASTStringCase.");
  assert(s_ctx.select && "No select in ASTStringCase.");
  assert(s_ctx.case_no != -1 && "Select case no not updated in ASTStringCase.");

  // Create a vector of BB's for fallthrough cases + (default case or "next
  // block")
  auto s_cmps = std::vector<BasicBlock *>{};

  // Reserve m_cmps number of basic blocks.
  // Since we -start- already in a new block,
  // that means we're in the previous last member of s_cmps from the
  // previous method call
  // --(or just entering in)
  // The while loop ends on the correct insertion point for the default/out
  // case.
  //
  // If there is a default case, it's a branch-always block into the then
  // block If there -isn't a default case, it's a branch-always back into
  // merge.
  //
  // There should always be at least one cmp, since there must also always
  // be at least one case by the grammar.
  // Even if this holds the default case, it must also have a comparison.
  assert(!m_cmps.empty() && "Empty set of string comparisons in select case.");

  s_cmps.reserve(m_cmps.size());
  // Initialize all of the s_cmps blocks (it's easier that way)
  for (size_t i = 0; i < m_cmps.size(); ++i) {
    // -> this sets up both the CASE no + the fallthrough cases no as the
    // label
    s_cmps.push_back(BasicBlock::Create(
        ctx.ctx(),
        "s_cmp_" + std::to_string(s_ctx.case_no) + "_" + std::to_string(i),
        parent_fn));
  }

  // Create an additional BasicBlock for the statement.
  auto then = BasicBlock::Create(ctx.ctx(), "then", parent_fn);

  // NOTE: this method enters -in- to the next cmp block.
  // so the CondBranch has to branch then/s_cmps[i]
  // The loop will terminate
  //
  // At the very least, this -will- always have at least one cmp
  // since there must always be at least one case.
  for (size_t i = 0; i < m_cmps.size(); ++i) {
    // Emit the comparison --> as a function call to ".Equal".
    // Get the value: this should -always- be a String Constant by the
    // grammar.
    auto cmp = m_cmps[i]->codegen(ctx);
    assert(cmp.kind == ExprKind::BytePointer &&
           "Non string case in ASTStringCase.");

    // Create a function call to ".Equal"
    // Prep .Nargs() .Arg(n)
    auto argv_p = prep_fn_argv({s_ctx.select, cmp.val}, ctx);
    auto word_type = get_word_type(ctx);
    auto ptr_type = PointerType::get(ctx.ctx(), 0);
    auto f_type = FunctionType::get(word_type, {word_type, ptr_type}, false);

    // TODO: come back and change this function to whatever it gets mangled
    // to. Dot-prefixed functions are likely going to create a lot of
    // problems. For now, an underscore-dot is probably fine.
    auto callee = ctx.mod().getOrInsertFunction(equal_name(), f_type);

    auto ret = ctx.builder().CreateCall(callee, {argv_p.first, argv_p.second});
    auto test = ctx.builder().CreateICmpEQ(ret, ConstantInt::get(word_type, 1));
    // Create the conditional branch:
    // true -> then
    // false -> next cmp
    ctx.builder().CreateCondBr(test, then, s_cmps[i]);
    ctx.builder().SetInsertPoint(s_cmps[i]);
  }

  // Since we have a "last" block we might branch into
  // it's either the default case, or it's just an "exit this case."
  if (m_holds_default) {
    // Branch always into the "then block"
    ctx.builder().CreateBr(then);
  }

  // Emit the "then" code.
  ctx.builder().SetInsertPoint(then);
  m_block->codegen(ctx);
  then = ctx.builder().GetInsertBlock();
  // Emit an unconditional branch to merge -->
  // case -statements- (not cases) dont have implicit fallthrough.
  // Again, this -should- be invariant, but it may not be.
  // Until that's demonstrated, keep the terminator check.
  if (!then->getTerminator())
    ctx.builder().CreateBr(s_ctx.b_merge);

  if (m_holds_default) {
    // Create a dummy block to continue writing into, if we've written the
    // default block.
    auto dead_bb =
        BasicBlock::Create(ctx.ctx(), "unreachable_after_default", parent_fn);
    ctx.builder().SetInsertPoint(dead_bb);
    return nullptr;
  }
  // Otherwise, we don't have a default.
  // Set the cursor to start inserting at the next case comparison.
  ctx.builder().SetInsertPoint(s_cmps.back());

  return nullptr;
}
Value *ASTDefaultCase::codegen(Llctx &ctx) {
  // Get the select context.
  auto select_ctx = ctx.select_top();
  assert(select_ctx && "Default Case outside select statemet.");

  // Load the context.
  auto s_ctx = *select_ctx;
  assert(s_ctx.b_merge && "No merge block in select context default case.");

  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "Default case outside of a function.");

  auto bb = BasicBlock::Create(ctx.ctx(), "default_case", parent_fn);
  // Create an unconditional branch to the block.
  ctx.builder().CreateBr(bb);
  // Set the insertion point to the bb and emit the code.
  ctx.builder().SetInsertPoint(bb);
  m_block->codegen(ctx);
  // If there's no terminator after codegen, branch always to merge.
  if (!ctx.builder().GetInsertBlock()->getTerminator())
    ctx.builder().CreateBr(s_ctx.b_merge);

  // Create a dead_bb to avoid additional terminator problem.
  auto dead_bb =
      BasicBlock::Create(ctx.ctx(), "unreachable_after_default", parent_fn);
  ctx.builder().SetInsertPoint(dead_bb);
  return nullptr;
}

// TODO: ASTTwit::codegen
Value *ASTTwit::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTTwit" << std::endl;
  assert(false && "TODO: handle ASTTwit");
  return nullptr;
}

// This needs to just directly call into a void library function
// (written in C, still TODO).
// The going implementation is just going to signal disable/enable.
Value *ASTInterruptControl::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTInterruptControl" << std::endl;
  // Get the "void" type
  auto type = Type::getVoidTy(ctx.ctx());
  FunctionCallee callee;
  // Branch on the type of interrupt control.
  if (m_delta == InterruptDelta::Enable) {
    // NAMING_CONVENTION_TODO: Come back to this once name
    // mangling/conventions are established.
    callee = ctx.mod().getOrInsertFunction(enable_name(), type);
  } else {
    callee = ctx.mod().getOrInsertFunction(disable_name(), type);
  }
  // There are no arguments to send to this function
  // (for simplicity).
  // THIS MAY CHANGE -- Remember to come back to this later.
  ctx.builder().CreateCall(callee);
  return nullptr;
}
Value *ASTStatementList::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTStatementList" << std::endl;
  for (auto &stmt : m_statements) {
    stmt->codegen(ctx);
  }
  return nullptr;
}
// I'm not sure whether to emit a specific kind of "NOP" here or
// just skip codegen.
// The only "NOP"s in this language are empty statements.
// If that changes, set this to emit something like 0 xor 0
Value *ASTNop::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTNop" << std::endl;
  return nullptr;
}
Value *ASTExpressionStatement::codegen(Llctx &ctx) {
  // std::cout << "Processing ASTExpressionStatement" << std::endl;
  // NOTE: if changing statement Fn signatures to just be void (likely)
  // just emit the codegen and don't do anything with the val.
  return (m_expr->codegen(ctx)).val;
}
