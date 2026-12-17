#include "ast/ast.hpp"
#include "codegen/name_mangling.hpp"
#include "common/ns_aliases.hpp" // For llvm ll alias
#include <cassert>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/IR/Constants.h>
#include <llvm/IR/InlineAsm.h>
#include <llvm/IR/Value.h>
#include <llvm/IR/Verifier.h>
#pragma GCC diagnostic pop

// Debug metadata is emitted for:
// - Statement lines (breakpoint location)
// - Global variables
// - Function decls
// - Autovar decls
// - Extern decls
// NOTE: ASTGlobal*::codegen, and ASTExprList cannot emit location
// because they're global-scope and it's not possible to set a trap
// on their location to stop the program.
// ** A call to ctx.debug_emit_location() is guarded against this problem,
//    but there's no need to call it to begin with.
//
// ** Similarly for ASTStatementList:
//  - any collection of statements that exist within a function
//    are going to emit their location anyway, so there's no
//    need to call emit_location at the root of a statement block.

// TODO: review control flow nodes
// - and make sure they all have dead_bb to follow the CreateBr.
// - Similarly, review calls to CreateBr (terminators) to make sure that
//   insertion is happening in a new block.
//
// WHY: llvm-23 has deprecated getTerminator() returning null pointer.
// It now hard-asserts hasTerminator() and crashes..
// Use getTerminatorOrNull() if/when llvm 23 gets released/using llvm 23
//
// hasTerminator() is a method in llvm 23 to get a boolean instead of
// nullptr.
//
// ** if using llvm < 23 (e.g. 22), continue using getTerminator()
//    (and expect to crash on systems using llvm 23).
//
// ** If the BB termination invariant is indeed upheld by the codegen
//    implementation, thenjust remove
//    hasTerminator/getTerminator/getTerminatorOrNull.
//
// ** It is expected that llvm will scrub all dead_bb's
//
// ** TODO: Try removing the terminator and test the invariant
//    in a separate commit--they should all have the appropriate dead-block.
// ** Example programs all have control flow that can be used to fuzz-test
// the invariant.

// Afaik, this is the only place where the namespace is brought in; the
// parser only borrows the qualified helper functions
using namespace eh_mangle;
using Llctx = LlvmCodegenCtx;

// This is mainly just to speed up typing factory methods
// -Changing the method signatures will just make things too confusing.
using ExprResult = Result<LLVMExprCodegen, errors::EhErrorLocated>;
using StatResult = Result<void, errors::EhErrorLocated>;
using AddrResult = Result<ll::Value *, errors::EhErrorLocated>;

// ------------- UTILITY ------------------------------

// TODO: swap out old getTerminator/getTerminatorOrNull with this function on
// the BB -> llvm 23 hard-asserts on getTerminator and strips it in release, so
// it's not sufficient as a check for well-formed BB's
// -> this function should cover the problem, but needs to be tested first.
// -> for now, the restriction to llvm [17,22] in the Makefile is fine.
//
// This is for future-me for when I migrate the implementation to be
// compatible with Llvm 17+
static inline bool has_terminator(const ll::BasicBlock *bb) {
  return !bb->empty() && bb->back().isTerminator();
}

// FORWARD DECLARATIONS FOR BINOPs
static Result<LLVMExprCodegen, errors::EhErrorLocated>
binop_expr(Binop op, ASTExpr &lhs, ASTExpr &rhs, Llctx &ctx);

static Result<LLVMExprCodegen, errors::EhErrorLocated>
binop_aug_assign(Binop op, ASTExpr &lhs, ASTExpr &rhs, Llctx &ctx);

static Result<LLVMExprCodegen, errors::EhErrorLocated>
binop_assignment(ASTExpr &lhs, ASTExpr &rhs, Llctx &ctx);

static LLVMExprCodegen expr_arithmetic(Binop op, ll::Type *lhs_type,
                                       LLVMExprCodegen lhs, LLVMExprCodegen rhs,
                                       Llctx &ctx);
static std::pair<ll::Value *, ll::Value *>
handle_ptr_arithmetic(LLVMExprCodegen lhs, LLVMExprCodegen rhs, Llctx &ctx);

// This might spit out unused if -Wunused-* is on
// -> If that's the case and there's always an additional message, get rid of
// the function.
static errors::EhErrorLocated make_error(size_t line, size_t col,
                                         errors::CompilerError type) {
  auto err = errors::EhError(type);
  return errors::EhErrorLocated(std::move(err), line, col);
}

static errors::EhErrorLocated make_error(size_t line, size_t col,
                                         errors::CompilerError type,
                                         std::string msg) {
  auto err = errors::EhError(type, msg);
  return errors::EhErrorLocated(std::move(err), line, col);
}

// This always has to be the base pointer as the starting value.
static void create_shadow_pointer(Llctx &ctx, const std::string &id,
                                  LLVMValue *start_val, ExprKind ptr_kind) {

  auto tmp = ctx.entry_builder();
  auto alloca = tmp.CreateAlloca(ctx.ptr_type(), nullptr, id);

  // Emit a store instruction to set the variable.
  auto store = tmp.CreateStore(start_val, alloca);

  // Update the location of the last known insertion.
  ctx.set_last_entry_inst(store);

  auto inner_name = alloca->getName().str();
  // Add the id to the shadow record.
  ctx.add_shadow(id, inner_name, ptr_kind);

  // Create a local mapping to make looking up easier.
  ctx.add_auto(inner_name, inner_name, inner_name, alloca, ptr_kind, 0, 0);
}

// TODO: function to branch on Target architecture + OS to get the
// size of the libc "int" datatype.
// I don't want to bring in clang::TargetInfo if it's not all that necessary.
//
// Come back to this later after things are up and running.
ll::Type *get_libc_int_type(Llctx &ctx) {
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
  return ll::Type::getInt32Ty(ctx.ctx());
}

// The name conflict resolution isn't really specified and I cannot find a
// lot which would clarify how to implement this.
//
// The function/external is defined to be "first use", and so this will
// eventually need something clever to produce that behavior with
// respect to function vs extern.
// ** expect functions vs functions and variables vs variables
//    to be handled with smarter implementation.
//
//
// For now, lookups are args -> auto -> (visible) extern -> functions
//
// ** It is -assumed- that most code will be written in a style that
//    resembles the strict declaration rules (that I am not going to bother
//    enforcing).
//
// ** The lookup order reflects this assumption, so I suppose that is
//    soft enforcing of the language rule.
//
static std::pair<ll::Value *, ExprKind> lookup_addr(Llctx &ctx,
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
      if (name == arg_name())
        kind = ExprKind::Pointer;

      return {var, kind};
    }
  }

  // Shadowed pointers.
  // -> these are expected to also have a kind.
  {
    if (ctx.is_shadowed(name)) {
      // If this segfaults, something is wrong.
      auto sh_name = *ctx.get_shadow_name(name);
      auto var = ctx.get_auto(sh_name);
      // Var has to be non-null, otherwise there's an implementation problem.
      assert(var && "Null shadow pointer.");
      return {var, *ctx.get_auto_kind(sh_name)};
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
        // These asserts are invariants.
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
  // --In most cases, this most likely indicates use-before-declare
  return {nullptr, ExprKind::Unknown};
}

// The ASTString/Word Deref functions need to do a bit of additional massaging
// with foreign types, so they need to handle this stuff differently.
// TODO: this -may- need some additional care;
// it doesn't currently return more information than a boolean;
// -> shadowed pointers and promoted pointers are both pointer variables,
//    but they require an initial load to get the actual address.
static bool is_pointer(ExprKind k) {
  switch (k) {
  case ExprKind::Pointer:
  case ExprKind::BytePointer:
  case ExprKind::Foreign:
  case ExprKind::Function:
  case ExprKind::Promoted: {
    return true;
  }
  case ExprKind::Unknown:
    assert(false && "ExprKind::Unknown sent to is_pointer.");
  default:
    return false;
  }
}

// This may end up going fully unused
// -> if that's the case, then remove this.
static bool both_pointers(ExprKind k1, ExprKind k2) {
  return is_pointer(k1) && is_pointer(k2);
}

static ll::Value *cast_to_word(ll::Value *val, ExprKind kind, Llctx &ctx) {
  auto type = ctx.word_type();
  switch (kind) {
  // All pointers can be cast to integer.
  case ExprKind::Pointer:
  case ExprKind::Function:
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
  // Promoted pointers are the same word alloca;
  // Promotion is an internal implementation
  // detail to trigger implicit pointer arithmetic.
  case ExprKind::Promoted:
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
    // ExprKind::Unknown is a genuine bug and shouldn't appear here.
    assert(false && "ExprKind::Unknown in cast-to-word function.");
  }
}

static ll::Value *cast_to_byte(ll::Value *val, ExprKind kind, Llctx &ctx) {
  auto byte_type = ctx.byte_type();
  auto word_type = ctx.word_type();
  switch (kind) {
  case ExprKind::Pointer:
  case ExprKind::Function:
  case ExprKind::BytePointer: {
    auto word = ctx.builder().CreatePtrToInt(val, word_type);
    return ctx.builder().CreateTrunc(word, byte_type);
    break;
  }
  case ExprKind::Byte: {
    return val;
  }
  case ExprKind::Promoted:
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

  // ExprKind::Unknown is a genuine bug and shouldn't appear here.
  default:
    assert(false && "ExprKind::Unknown in cast-to-byte function.");
  }
}

static ll::Value *cast_to_ptr(ll::Value *val, ExprKind kind, Llctx &ctx) {
  auto ptr_type = ctx.ptr_type();
  auto word_type = ctx.word_type();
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
  case ExprKind::Promoted:
  case ExprKind::Word: {
    return ctx.builder().CreateIntToPtr(val, ptr_type);
  }

  // ExprKind::Unknown should never be sent to this function
  default:
    assert(false && "ExprKind::Unknown in cast-to-ptr function.");
  }
}

// Function arguments in Eh are going to be done a-la-argc/argv.
// std pair -> argc, argv --** this hasn't been implemented yet.
static std::pair<ll::Value *, ll::Value *>
prep_fn_argv(const std::vector<ll::Value *> &args, Llctx &ctx) {
  auto fn = ctx.builder().GetInsertBlock()->getParent();
  assert(fn && "Argument prep: Function call exists outside of a function.");
  auto word_type = ctx.word_type();
  auto argc = ll::ConstantInt::get(word_type, args.size());
  // These get inserted at the very top of the function
  // and shouldn't ever be shadowed (not that they can by the grammar.)
  //
  // Create an alloca for argv
  auto tmp =
      ll::IRBuilder<>(&(fn->getEntryBlock()), fn->getEntryBlock().begin());

  // Create the temp alloca
  // --I don't think it matters much whether it's named and what it's named.
  // --This one gets hoisted to the top of the function's block
  auto argv = tmp.CreateAlloca(
      word_type, ll::ConstantInt::get(word_type, args.size()), "argv");

  for (size_t i = 0; i < args.size(); ++i) {
    ll::Value *slot = ctx.builder().CreateInBoundsGEP(
        word_type, argv, {ll::ConstantInt::get(word_type, i)},
        "arg" + ll::Twine(i) + ".addr");
    // Use the local builder cursor to start emitting the store instructions to
    // load argv.
    ctx.builder().CreateStore(args[i], slot);
  }
  return {argc, argv};
}

// Sorting is overkill for this: just loop through and find the first element.
// By the grammar, it's not possible for the ASTStringCase/ASTWordCase to be
// heterogeneous.
//
// *** TODO: this needs to actually place -all- default cases at the end if
// there are more than one.
//
// Assuming "first-use" is how this was intended to be resolved (most likely)
// then it should be that the first default case be the one that is the
// "always" branch.
//
// The manual only mentions what to do in the case of a default case being
// present, not what to do if there is more than one default case.
//
// The grammar itself permits multiple default cases, so it is unclear
// but assumed to follow the same rules applied to functions/externs in a
// module.
//
static void
move_default_case_last(std::vector<std::unique_ptr<ASTStatement>> &cases,
                       Llctx &ctx) {
  std::vector<size_t> default_idxs{};
  for (size_t i = 0; i < cases.size(); ++i) {
    if (cases[i]->type() == ASTType::ASTDefaultCase) {
      // Push the idx.
      default_idxs.push_back(i);
      // Skip to the next iteration.
      continue;
    }

    auto is_case = (cases[i]->type() == ASTType::ASTStringCase ||
                    cases[i]->type() == ASTType::ASTWordCase);
    // Otherwise check and cast that it's ASTType::ASTStringCase
    // *This is also invariant, by the grammar.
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
        default_idxs.push_back(i);
        // Update the default-case count.
      }
    } else {
      auto &w_case = *static_cast<ASTWordCase *>(cases[i].get());
      if (w_case.holds_default()) {
        default_idxs.push_back(i);
      }
    }
  }

  if (default_idxs.empty()) {
    return;
  }

  if (default_idxs.size() > 1) {
    auto &first_dup = cases[default_idxs[1]];
    ctx.emit_warning(first_dup->line(), first_dup->col(),
                     "Multiple default cases in select statement. Only the "
                     "first will be executed as the default.");
  }

  // Loop in reverse over the default_idx and perform the swap.
  for (auto it = default_idxs.crbegin(); it != default_idxs.crend(); ++it) {
    auto idx = *it;
    // Take the case at index k (leave null ptr).
    auto def_c = std::move(cases[idx]);
    // Remove it and let the vector move its elements.
    // Lol, if there's a template-copy error message, it may be that C++ tried
    // to erase using copy semantics.
    cases.erase(cases.begin() + idx);
    // Move the element to the very back of the vector
    cases.push_back(std::move(def_c));
  }
}

static Result<LLVMExprCodegen, errors::EhErrorLocated>
binop_assignment(ASTExpr &lhs, ASTExpr &rhs, Llctx &ctx) {

  // TODO: there's a TODO in parser.y to enforce this in parsing.
  // When that's done, remove this redundancy.
  auto l_type = lhs.type();
  auto is_lvalue = l_type == ASTType::ASTVariableExpr ||
                   l_type == ASTType::ASTWordDeref ||
                   l_type == ASTType::ASTStringDeref;

  // This is an error: stop codegen and pass up the tree.
  if (!is_lvalue) {
    auto err =
        make_error(lhs.line(), lhs.col(), errors::CompilerError::IllegalLvalue,
                   "Cannot assign to invalid lvalue reference.");

    // This might be more efficient to just copy.
    // -> TODO: check the assembly to see whether this can be RVO.
    // -> Warnings don't seem to be picking it up.
    return ExprResult::Err(std::move(err));
  }

  // Get the address of the lhs.
  ll::Value *l_addr;
  ExprKind l_kind;

  // -> this gets copy-constructed if there's a symbol table lookup
  //    involved.
  //
  // ** It's moved up here, because it's required for
  // pointer-promotion/demotion.
  std::string id{};
  if (lhs.type() == ASTType::ASTWordDeref) {
    l_kind = ExprKind::Word;
    auto &node = static_cast<ASTWordDeref &>(lhs);
    auto try_addr = node.address(ctx);
    if (try_addr.is_err())
      return ExprResult::Err(std::move(try_addr).err());

    l_addr = std::move(try_addr).unwrap();
  } else if (lhs.type() == ASTType::ASTStringDeref) {
    l_kind = ExprKind::Byte;
    auto &node = static_cast<ASTStringDeref &>(lhs);
    auto try_addr = node.address(ctx);
    if (try_addr.is_err())
      return ExprResult::Err(std::move(try_addr).err());

    l_addr = std::move(try_addr).unwrap();
  } else {
    // Otherwise, we have to perform a symbol lookup.
    auto &node = static_cast<ASTVariableExpr &>(lhs);
    id = node.name();
    eh_mangle::mangle_name(id);

    // This is expected to handle shadowing.
    auto lookup = lookup_addr(ctx, id);
    // At some point these are expected to be transformed into proper
    // warning-to-exit functions.
    if (lookup.second == ExprKind::Unknown) {
      auto msg =
          std::string{"Invalid use of unknown identifier: "} + node.name();
      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));
      return ExprResult::Err(std::move(err));
    }

    if (lookup.second == ExprKind::Function) {
      auto msg =
          std::string{"Cannot assign to function identifier: "} + node.name();
      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::IllegalAssignment, std::move(msg));

      return ExprResult::Err(std::move(err));
    }

    // NOTE: I assume Eh (like B) let you re-assign stack-variable addresses
    // without fussing.
    // To support the ability to make very poor decisions, this
    // will just clobber the stack pointer via the symbol table.
    // -> for externs, this means a local copy will be recorded
    //    and will shadow the global address.

    if (lookup.second == ExprKind::Pointer) {
      auto r_try_eval = rhs.codegen(ctx);
      if (r_try_eval.is_err())
        return r_try_eval;
      auto r_eval = std::move(r_try_eval).unwrap();
      auto rhs = cast_to_ptr(r_eval.val, r_eval.kind, ctx);

      ll::Value *ptr;
      if (!ctx.is_shadowed(id)) {
        create_shadow_pointer(ctx, id, lookup.first, ExprKind::Pointer);
        // Get the address of the new shadow pointer.
        auto new_addr = lookup_addr(ctx, id);
        assert(new_addr.first && "Missing base shadow pointer.");
        assert(is_pointer(new_addr.second) &&
               "ExprKind not recorded in shadow pointer creation.");
        ptr = new_addr.first;
      } else {
        // Store in the shadow pointer -> which is expected
        // to be returned by lookup_addr.
        ptr = lookup.first;
      }

      ctx.builder().CreateStore(rhs, ptr);

      // Return the value of the rhs.
      LLVMExprCodegen ret;
      ret.kind = ExprKind::Pointer;
      ret.val = rhs;
      return ExprResult::Ok(ret);
    }

    if (lookup.second == ExprKind::BytePointer) {
      auto r_try_eval = rhs.codegen(ctx);
      if (r_try_eval.is_err())
        return r_try_eval;
      auto r_eval = std::move(r_try_eval).unwrap();
      auto rhs = cast_to_ptr(r_eval.val, r_eval.kind, ctx);

      ll::Value *ptr;
      if (!ctx.is_shadowed(id)) {
        // If there's no shadow pointer created yet, create one with the new
        // value -> this will create a store of the base pointer.
        create_shadow_pointer(ctx, id, lookup.first, ExprKind::BytePointer);
        // Get the address of the new shadow pointer.
        auto new_addr = lookup_addr(ctx, id);
        assert(new_addr.first && "Missing base shadow pointer.");
        assert(is_pointer(new_addr.second) &&
               "ExprKind not recorded in shadow pointer creation.");
        ptr = new_addr.first;
      } else {
        ptr = lookup.first;
      }
      // Store in the shadow pointer -> which is expected
      // to be returned by lookup_addr.
      ctx.builder().CreateStore(rhs, ptr);

      // Return the value of the rhs.
      LLVMExprCodegen ret;
      ret.kind = ExprKind::BytePointer;
      ret.val = rhs;
      return ExprResult::Ok(ret);
    }

    // Foreign is assumed to be of type "word".
    l_kind =
        (lookup.second == ExprKind::Foreign) ? ExprKind::Word : lookup.second;
    l_addr = lookup.first;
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
    // The underlying memory for "Promoted" ExprKind is the same as Word.
  case ExprKind::Promoted:
  case ExprKind::Word: {
    auto r_try_eval = rhs.codegen(ctx);
    if (r_try_eval.is_err())
      return r_try_eval;

    auto r_eval = std::move(r_try_eval).unwrap();

    auto val = cast_to_word(r_eval.val, r_eval.kind, ctx);

    // Promotions/Demotions
    // TODO: rejig this, demote_to_word is failing unnecessarily,
    // demotion should either be idempotent, or the heuristic for
    // promoting/demoting pointers should be better -> if a word is already a
    // word, then why would it need to be demoted...
    auto needs_promotion = l_kind == ExprKind::Word &&
                           lhs.type() == ASTType::ASTVariableExpr &&
                           !ctx.in_branch_context() && is_pointer(r_eval.kind);
    auto needs_demotion = l_kind == ExprKind::Promoted &&
                          lhs.type() == ASTType::ASTVariableExpr &&
                          !ctx.in_branch_context() && !is_pointer(r_eval.kind);

    // IF the RHS is a cast, honor it, since it's explicit.
    if (rhs.type() == ASTType::ASTCast) {
      auto &node = static_cast<ASTCast &>(rhs);
      // Check what kind of cast it is.
      auto cast_type = node.cast_type();
      needs_promotion |= cast_type == CastType::Pointer;
      needs_demotion |= cast_type != CastType::Pointer;
    }

    assert(((needs_promotion ^ needs_demotion) ||
            (!needs_promotion && !needs_demotion)) &&
           "Pointer promotion and demotion are not mutually exclusive.");

    ctx.builder().CreateStore(val, l_addr);
    ret.val = val;

    if (needs_promotion) {
      assert(!id.empty() && "No variable name when word is being promoted.");
      if (!ctx.promote_to_pointer(id))
        assert(false && "Unreachable: LHS missing variable should be caught "
                        "after address lookup.");

      ret.kind = ExprKind::Promoted;
    }

    if (needs_demotion) {
      assert(!id.empty() && "No variable name when word is being demoted.");
      if (!ctx.demote_to_word(id)) {
        assert(false && "Unreachable: LHS missing variable should be caught "
                        "after address lookup.");
      }
      ret.kind = ExprKind::Word;
    }

    break;
  }

  case ExprKind::Byte: {
    auto r_try_eval = rhs.codegen(ctx);
    if (r_try_eval.is_err())
      return r_try_eval;

    auto r_eval = std::move(r_try_eval).unwrap();

    // To avoid supplying too much information to the byte casting function,
    // check the kind here and emit a warning about truncation.
    // This isn't illegal, but it's generally a bad idea.
    if (r_eval.kind != ExprKind::Byte) {
      ctx.emit_warning(rhs.line(), rhs.col(),
                       "Truncation to byte; potential loss of information.");
    }
    auto val = cast_to_byte(r_eval.val, r_eval.kind, ctx);
    ctx.builder().CreateStore(val, l_addr);
    ret.val = val;
    break;
  }
  // Pointers.
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    auto r_try_eval = rhs.codegen(ctx);
    if (r_try_eval.is_err())
      return r_try_eval;

    auto r_eval = std::move(r_try_eval).unwrap();
    auto val = cast_to_byte(r_eval.val, r_eval.kind, ctx);
    ctx.builder().CreateStore(val, l_addr);
    ret.val = val;
    break;
  }

  // This is a "I did something wrong, not a possible code path."
  default:
    assert(false && "Missing assertion in LHS address/Kind deduction.");
  }

  return ExprResult::Ok(ret);
}

static Result<LLVMExprCodegen, errors::EhErrorLocated>
binop_aug_assign(Binop op, ASTExpr &lhs, ASTExpr &rhs, Llctx &ctx) {
  auto word_type = ctx.word_type();
  auto l_type = lhs.type();
  // These could probably be enforced in parsing
  // There's a TODO marked there; when that's implemented remove this
  // redundancy.
  auto is_lvalue =
      l_type == ASTType::ASTVariableExpr || l_type == ASTType::ASTWordDeref;
  if (!is_lvalue) {
    auto err =
        make_error(lhs.line(), lhs.col(), errors::CompilerError::IllegalLvalue,
                   "Cannot assign to invalid lvalue reference.");

    return ExprResult::Err(std::move(err));
  }

  // The ret is the stored value.
  // So: get addr lhs, load it, perform the operation with rhs
  // Store it with new value, ret = new value.

  // Get the address of the lhs.
  ll::Value *l_addr;
  ExprKind l_kind;
  // For possible pointer promotion, the (mangled) id needs to be passed in.
  // If it's a word-dereference, the string will be empty.
  std::string id{};
  if (lhs.type() == ASTType::ASTWordDeref) {
    l_kind = ExprKind::Word;
    auto &node = static_cast<ASTWordDeref &>(lhs);
    auto try_addr = node.address(ctx);
    if (try_addr.is_err())
      return ExprResult::Err(std::move(try_addr).err());

    l_addr = std::move(try_addr).unwrap();
  } else {
    // Otherwise, we have to perform a symbol lookup.
    auto &node = static_cast<ASTVariableExpr &>(lhs);
    // Mangle the name to get the correct lookup.
    id = node.name();
    eh_mangle::mangle_name(id);
    auto lookup = lookup_addr(ctx, id);

    // Invalid lvalue ExprKinds:
    //  - Function
    //  - Byte
    //  - Unknown (use-before-declare error)
    switch (lookup.second) {
    case ExprKind::Word:
    case ExprKind::Foreign:
    case ExprKind::Promoted:
      break;
    case ExprKind::Pointer:
    case ExprKind::BytePointer: {
      if (!ctx.is_shadowed(id)) {
        // Create the shadow pointer.
        create_shadow_pointer(ctx, id, lookup.first, lookup.second);
        // Perform the lookup again to get the shadow pointer.
        lookup = lookup_addr(ctx, id);
        assert(lookup.first && "Missing base shadow pointer.");
        assert(is_pointer(lookup.second) &&
               "ExprKind not recorded in shadow pointer creation.");
      }
      break;
    }
    case ExprKind::Unknown: {
      auto msg =
          std::string{"Invalid use of unknown identifier: "} + node.name();
      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));
      return ExprResult::Err(std::move(err));
    }
    default: {
      auto msg = std::string("Cannot assign to invalid lvalue reference: ") +
                 node.name();

      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::IllegalLvalue, std::move(msg));

      return ExprResult::Err(std::move(err));
    }
    }

    l_kind = lookup.second;
    l_addr = lookup.first;
  }

  LLVMExprCodegen ret;
  ret.kind = l_kind;

  bool lhs_ptr = is_pointer(l_kind);

  auto r_try_eval = rhs.codegen(ctx);
  if (r_try_eval.is_err())
    return r_try_eval;

  auto r_eval = std::move(r_try_eval).unwrap();

  // Load the lhs into ret.
  ret.val = ctx.builder().CreateLoad(word_type, l_addr);

  // This is only technically relevant for implicit pointer arithmetic.
  // but it's needed for both pluseq and minuseq.
  ll::Type *lhs_type;
  if (lhs_ptr && l_kind != ExprKind::Promoted) {
    lhs_type = ctx.ptr_type();
    // It's not possible for the LHS to be anything other than
    // a pointer(variable) or a word.
  } else {
    assert((l_kind == ExprKind::Word || l_kind == ExprKind::Promoted) &&
           "Invalid Exprkind in binop_aug_assign.");
    lhs_type = word_type;
  }

  // For caching in-case the expression returns a
  // different type -> for possible pointer promotion.
  ExprKind eval_kind = ExprKind::Unknown;
  switch (op) {
  case Binop::PlusEq: {
    auto ptr_expr = handle_ptr_arithmetic(ret, r_eval, ctx);

    if (!ptr_expr.first) {
      ret = expr_arithmetic(Binop::Plus, lhs_type, ret, r_eval, ctx);
      // Cache the eval kind in-case of pointer promotion.
      eval_kind = ret.kind;
      if (ret.kind != l_kind) {
        if (l_kind == ExprKind::Word || l_kind == ExprKind::Promoted)
          ret.val = cast_to_word(ret.val, ret.kind, ctx);
        else
          ret.val = cast_to_ptr(ret.val, ret.kind, ctx);
        ret.kind = l_kind;
      }

    } else {
      // Compute the address.
      // TODO: this may become redundant, but for now, there are
      // problems with implicit pointer tracking (and GEP in binops).
      // For now, just cast_to_ptr and let it be returned if it's already ptr.
      ptr_expr.first = cast_to_ptr(ptr_expr.first, l_kind, ctx);
      ret.val = ctx.builder().CreateInBoundsGEP(word_type, ptr_expr.first,
                                                {ptr_expr.second});

      // If the pointer wasn't on the LHS, it was on the RHS.
      eval_kind = (lhs_ptr) ? l_kind : r_eval.kind;

      ret.kind = l_kind;
      if (lhs_type == word_type) {
        ret.val = ctx.builder().CreatePtrToInt(ret.val, word_type);
      }
    }

    ctx.builder().CreateStore(ret.val, l_addr);

    break;
  }

  case Binop::MinusEq: {
    auto ptr_expr = handle_ptr_arithmetic(ret, r_eval, ctx);

    if (!ptr_expr.first) {
      ret = expr_arithmetic(Binop::Minus, lhs_type, ret, r_eval, ctx);

      eval_kind = ret.kind;
      if (ret.kind != l_kind) {
        if (l_kind == ExprKind::Word || l_kind == ExprKind::Promoted)
          ret.val = cast_to_word(ret.val, ret.kind, ctx);
        else
          ret.val = cast_to_ptr(ret.val, ret.kind, ctx);
        ret.kind = l_kind;
      }
    } else {

      // idx - ptr (i.e, ptr isn't lhs)
      if (ptr_expr.first != ret.val) {
        ptr_expr.first = ctx.builder().CreateNeg(ptr_expr.first);
      }

      // Compute the address.
      // TODO: see above comment -> this may get removed.
      //  --There's stale state with the pointer tracking.
      // For now, just cast_to_ptr and let it be returned if it's already ptr.
      ptr_expr.first = cast_to_ptr(ptr_expr.first, l_kind, ctx);
      ret.val = ctx.builder().CreateInBoundsGEP(word_type, ptr_expr.first,
                                                {ptr_expr.second});

      // If the pointer wasn't on the LHS, it was on the RHS.
      eval_kind = (lhs_ptr) ? l_kind : r_eval.kind;

      ret.kind = l_kind;
      if (lhs_type == word_type) {
        ret.val = ctx.builder().CreatePtrToInt(ret.val, word_type);
      }
    }

    ctx.builder().CreateStore(ret.val, l_addr);
    break;
  }

  case Binop::TimesEq:
  case Binop::DivEq:
  case Binop::ModEq:
  case Binop::RshiftEq:
  case Binop::LshiftEq:
  case Binop::AndEq:
  case Binop::XorEq:
  case Binop::OrEq: {
    auto try_bop = to_non_assign(op);
    // This should -never- ever be anything but an expression operator.
    // -> unwrap it and if there's a failure, something's wrong with the
    // function impl.
    auto bop = std::move(try_bop).unwrap();
    ret = expr_arithmetic(bop, lhs_type, ret, r_eval, ctx);
    eval_kind = ret.kind;

    if (ret.kind != l_kind) {
      if (l_kind == ExprKind::Word || l_kind == ExprKind::Promoted)
        ret.val = cast_to_word(ret.val, ret.kind, ctx);
      else
        ret.val = cast_to_ptr(ret.val, ret.kind, ctx);
      ret.kind = l_kind;
    }

    ctx.builder().CreateStore(ret.val, l_addr);
    break;
  }
  default:
    assert(false && "Invalid aug_assignment operand");
  }
  assert(eval_kind != ExprKind::Unknown &&
         "Not all switch paths set the eval_kind.");

  // If the LHS is a word and the RHS is a pointer,
  // even if the expression doesn't make a whole lot of sense,
  // I think it's safe to assume that the intent is to coerce
  // the lhs into a pointer.
  //
  // It doesn't follow to demote on an aug-assignment of a non-pointer.
  if (l_kind == ExprKind::Word && is_pointer(eval_kind)) {
    // Promote
    if (lhs.type() == ASTType::ASTVariableExpr && !ctx.in_branch_context()) {
      // This has to have the mangled name set for the above expression to
      // hold.
      assert(!id.empty() && "No variable name when word is being promoted.");

      if (!ctx.promote_to_pointer(id))
        assert(false && "Unreachable: LHS missing variable should be caught "
                        "after address lookup.");
    }
  }

  return ExprResult::Ok(ret);
}

// All the relational operations have to return "word" anyway,
// so the comparison is just done as words and zexted back to isize.
static LLVMExprCodegen expr_relational(Binop op, LLVMExprCodegen lhs,
                                       LLVMExprCodegen rhs, Llctx &ctx) {

  lhs.val = cast_to_word(lhs.val, lhs.kind, ctx);
  rhs.val = cast_to_word(rhs.val, rhs.kind, ctx);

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
  ret.val = ctx.builder().CreateZExt(ret.val, ctx.word_type());
  ret.kind = ExprKind::Word;
  return ret;
}

// This -doesn't- do negation automatically.
// It just returns the lhs as the ptr, the rhs as the idx.
static std::pair<ll::Value *, ll::Value *>
handle_ptr_arithmetic(LLVMExprCodegen lhs, LLVMExprCodegen rhs, Llctx &ctx) {
  // These should both properly follow "promoted pointers."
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
      rhs.val = ctx.builder().CreateZExt(rhs.val, ctx.word_type());
    }
    case ExprKind::Word: {
      return {lhs.val, rhs.val};
    }
    default:
      // This should already be caught higher up.
      // i.e. this should technically be unreachable.
      assert(false && "Invalid exprkind sent for pointer-arithmetic.");
    }
  }

  // Otherwise, rhs has the pointer.
  switch (lhs.kind) {
  case ExprKind::Byte: {
    lhs.val = ctx.builder().CreateZExt(lhs.val, ctx.word_type());
  }
  case ExprKind::Word: {
    return {rhs.val, lhs.val};
  }
  default:
    // This should also already be caught higher up.
    // Treat this case as "unreachable."
    assert(false && "Invalid exprkind sent for pointer-arithmetic.");
  }

  // Similarly, this should always be unreachable.
  assert(false && "Unreachable in pointer_arithmetic fn");
}

// This function assumes that the arithmetic is purely arithmetic,
// and not pointer/word plus/minus (i.e. requiring pointer arithmetic).
static LLVMExprCodegen expr_arithmetic(Binop op, ll::Type *lhs_type,
                                       LLVMExprCodegen lhs, LLVMExprCodegen rhs,
                                       Llctx &ctx) {
  auto ptr_type = ctx.ptr_type();
  auto byte_type = ctx.byte_type();
  LLVMExprCodegen ret;
  ret.kind = lhs.kind;

  // I'm not super confident whether this really saves a lot of
  // time with fewer comparisons,
  // since byte-lhs forces additional comparison.
  // (it's not really much to fuss over anyway, but still).

  // Pointers and words are the same size, and this is just plain arithmetic.
  // However, I think it's more sound to consider "pointer" to dominate
  // and let the caller decide what to do after the expression has been
  // evaluated.
  if (lhs_type == ptr_type) {
    rhs.val = cast_to_ptr(rhs.val, rhs.kind, ctx);
    // ExprKind::kind is technically a little difficult to deduce here,
    // since BytePointer | Pointer | Function | ... are all just "ptr"
    // -> just take whatever the LHS is for now.
  } else if (lhs_type == byte_type) {
    if (is_pointer(rhs.kind) && rhs.kind != ExprKind::Promoted) {
      lhs.val = cast_to_ptr(lhs.val, lhs.kind, ctx);
    } else {
      lhs.val = cast_to_word(lhs.val, lhs.kind, ctx);
    }
    ret.kind = rhs.kind;
  } else {
    // Since this involves a cast to pointer, the rhs.kind
    // has to be updated to the RHS exprkind (non-pointer)
    if (is_pointer(rhs.kind) && rhs.kind != ExprKind::Promoted) {
      lhs.val = cast_to_ptr(lhs.val, lhs.kind, ctx);
      ret.kind = rhs.kind;
    } else {
      // This will just return rhs if rhs is already word.
      rhs.val = cast_to_word(rhs.val, rhs.kind, ctx);

      // It doesn't really matter if this is "Word" or "Promoted"
      // here, since ExprKind is more for handling the memory representation.
      ret.kind = lhs.kind;
    }
  }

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

static Result<LLVMExprCodegen, errors::EhErrorLocated>
binop_expr(Binop op, ASTExpr &lhs, ASTExpr &rhs, Llctx &ctx) {
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  assert(parent_fn && "Binop (expr) exists outside of function.");

  auto word_type = ctx.word_type();
  auto ptr_type = ctx.ptr_type();
  auto byte_type = ctx.byte_type();

  // For lazy evaluation & logical exprs.
  auto bool_type = ll::Type::getInt1Ty(ctx.ctx());

  auto l_try_eval = lhs.codegen(ctx);

  // If we have an error on the lhs, propagate it.
  if (l_try_eval.is_err())
    return l_try_eval;

  //   Otherwise, we unwrap the value and proceed to rhs.
  auto l_eval = std::move(l_try_eval).unwrap();

  // This indicates an unknown identifier, which is only possible
  // if the lhs is ASTVariableExpr.
  if (l_eval.kind == ExprKind::Unknown) {

    auto &node = static_cast<ASTVariableExpr &>(lhs);
    auto msg = std::string("Invalid use of unknown identifier: ") + node.name();

    auto err =
        make_error(node.line(), node.col(),
                   errors::CompilerError::MissingIdentifier, std::move(msg));

    return ExprResult::Err(std::move(err));
  }

  // Handle foreign: -treat as word-
  if (l_eval.kind == ExprKind::Foreign) {
    l_eval.kind = ExprKind::Word;
    l_eval.val = ctx.builder().CreateLoad(word_type, l_eval.val);
  }

  ll::Type *lhs_type;
  if (is_pointer(l_eval.kind)) {
    lhs_type = ptr_type;
  } else if (l_eval.kind == ExprKind::Byte) {
    lhs_type = byte_type;
  } else {
    // This assertion is technically invariant; the other kinds of ExprKinds
    // must be caught before finally resolving to "Word."
    assert(l_eval.kind == ExprKind::Word && "Invalid Exprkind in binop_expr");
    lhs_type = word_type;
  }

  LLVMExprCodegen ret;
  switch (op) {
  //-------------------------- LOGICAL------------------------------
  //  ** TODO: consider factoring this out into a handler function.
  //     The logic doesn't differ that much to merit them being two
  //     kung-fu-copy-pastes for both Lor and Land.
  case Binop::Lor: {
    auto l_zero = ll::Constant::getNullValue(lhs_type);
    auto bool_true = ll::ConstantInt::get(bool_type, 1);
    auto else_bb = ll::BasicBlock::Create(ctx.ctx(), "lor_else", parent_fn);
    auto merge = ll::BasicBlock::Create(ctx.ctx(), "lor_merge", parent_fn);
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
    auto r_try_eval = rhs.codegen(ctx);
    if (r_try_eval.is_err())
      return r_try_eval;
    auto r_eval = std::move(r_try_eval).unwrap();

    if (r_eval.kind == ExprKind::Unknown) {
      auto &node = static_cast<ASTVariableExpr &>(rhs);
      auto msg =
          std::string("Invalid use of unknown identifier: ") + node.name();

      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));

      return ExprResult::Err(std::move(err));
    }

    ll::Type *rhs_type;
    if (is_pointer(r_eval.kind)) {
      rhs_type = ptr_type;
    } else if (r_eval.kind == ExprKind::Byte) {
      rhs_type = byte_type;
    } else {
      // This is an invariant, like the lhs (see above).
      assert(r_eval.kind == ExprKind::Word &&
             "Invalid exprkind rhs in Lor binop.");
      rhs_type = word_type;
    }

    auto r_zero = ll::Constant::getNullValue(rhs_type);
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
    return ExprResult::Ok(ret);
  }
  case Binop::Land: {
    auto l_zero = ll::Constant::getNullValue(lhs_type);
    auto bool_false = ll::ConstantInt::getNullValue(bool_type);
    auto else_bb = ll::BasicBlock::Create(ctx.ctx(), "land_else", parent_fn);
    auto merge = ll::BasicBlock::Create(ctx.ctx(), "land_merge", parent_fn);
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
    auto r_try_eval = rhs.codegen(ctx);
    if (r_try_eval.is_err())
      return r_try_eval;

    auto r_eval = std::move(r_try_eval).unwrap();

    if (r_eval.kind == ExprKind::Unknown) {
      auto &node = static_cast<ASTVariableExpr &>(rhs);
      auto msg =
          std::string("Invalid use of unknown identifier: ") + node.name();

      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));

      return ExprResult::Err(std::move(err));
    }

    ll::Type *rhs_type;
    if (is_pointer(r_eval.kind)) {
      rhs_type = ptr_type;
    } else if (r_eval.kind == ExprKind::Byte) {
      rhs_type = byte_type;
    } else {
      // This is an invariant.
      assert(r_eval.kind == ExprKind::Word &&
             "Invalid exprkind rhs in Land binop.");
      rhs_type = word_type;
    }

    auto r_zero = ll::Constant::getNullValue(rhs_type);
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
    return ExprResult::Ok(ret);
  }

  //----------------RELATIONAL
  case Binop::Eq:
  case Binop::Neq:
  case Binop::Gt:
  case Binop::GtEq:
  case Binop::Lt:
  case Binop::LtEq: {
    // The rhs has to be evaluated and both sides need to be the same type.
    auto r_try_eval = rhs.codegen(ctx);
    if (r_try_eval.is_err())
      return r_try_eval;

    auto r_eval = std::move(r_try_eval).unwrap();

    // Catch the rhs if it's a use-before-declare.
    if (r_eval.kind == ExprKind::Unknown) {
      auto &node = static_cast<ASTVariableExpr &>(rhs);
      auto msg =
          std::string("Invalid use of unknown identifier: ") + node.name();

      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));

      return ExprResult::Err(std::move(err));
    }
    // If we have 2 unwrapped LHS/RHS, things should be assumed to be correct.
    return ExprResult::Ok(expr_relational(op, l_eval, r_eval, ctx));
  }

  //----------------ARITHMETIC.
  // These ones need to do some wonky bits for plus/minus, but the rest are very
  // similar to expr_relational.
  // ** The function returns -may- need to be moved, but I think
  //    gcc/clang should be doing copy elision here.
  case Binop::Plus: {
    auto r_try_eval = rhs.codegen(ctx);
    if (r_try_eval.is_err())
      return r_try_eval;

    auto r_eval = std::move(r_try_eval).unwrap();

    if (r_eval.kind == ExprKind::Unknown) {
      auto &node = static_cast<ASTVariableExpr &>(rhs);
      auto msg =
          std::string("Invalid use of unknown identifier: ") + node.name();

      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));

      return ExprResult::Err(std::move(err));
    }

    // Handle potential pointer arithmetic.
    auto ptr_expr = handle_ptr_arithmetic(l_eval, r_eval, ctx);

    // both exprs have to be null if this is true.
    // If they're both null -> return regular expr_arithmetic.
    if (!ptr_expr.first) {
      return ExprResult::Ok(expr_arithmetic(op, lhs_type, l_eval, r_eval, ctx));
    }

    // The lhs of the pair is the base pointer.
    // And the ret.kind has to -be- that pointer kind.
    if (ptr_expr.first == l_eval.val) {
      ret.kind = l_eval.kind;
    } else {
      ret.kind = r_eval.kind;
    }

    // Create GEP.
    // --> Per the semantics of the language, all pointer arithmetic moves the
    // address by a word.
    // --> i.e. you can't have a byte-stride.
    // TODO: see above comment -> this may get removed.
    //  --There's stale state with the pointer tracking.
    // For now, just cast_to_ptr and let it be returned if it's already ptr.
    ptr_expr.first = cast_to_ptr(ptr_expr.first, l_eval.kind, ctx);
    ret.val = ctx.builder().CreateInBoundsGEP(word_type, ptr_expr.first,
                                              {ptr_expr.second});
    return ExprResult::Ok(ret);
  }
  case Binop::Minus: {
    auto r_try_eval = rhs.codegen(ctx);
    if (r_try_eval.is_err())
      return r_try_eval;

    auto r_eval = std::move(r_try_eval).unwrap();

    if (r_eval.kind == ExprKind::Unknown) {
      auto &node = static_cast<ASTVariableExpr &>(rhs);
      auto msg =
          std::string("Invalid use of unknown identifier: ") + node.name();

      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));

      return ExprResult::Err(std::move(err));
    }

    // Handle potential pointer arithmetic.
    auto ptr_expr = handle_ptr_arithmetic(l_eval, r_eval, ctx);

    // both exprs have to be null if this is true.
    // If they're both null -> return regular expr_arithmetic.
    if (!ptr_expr.first) {
      return ExprResult::Ok(expr_arithmetic(op, lhs_type, l_eval, r_eval, ctx));
    }

    // The lhs of the pair is the base pointer.
    // If the expression is: idx - ptr, negate the ptr.
    // (and set the ret.kind to r_eval.kind to make sure it's the right kind of
    // ptr.)
    if (ptr_expr.first == l_eval.val) {
      ret.kind = l_eval.kind;
    } else {
      ret.kind = r_eval.kind;
      ptr_expr.first = ctx.builder().CreateNeg(ptr_expr.first);
    }

    // Negate the index of the rhs.
    ptr_expr.second = ctx.builder().CreateNeg(ptr_expr.second);

    // Create GEP.
    // See above re: no byte-stride
    // TODO: see above comment -> this may get removed.
    //  --There's stale state with the pointer tracking.
    // For now, just cast_to_ptr and let it be returned if it's already ptr.
    ptr_expr.first = cast_to_ptr(ptr_expr.first, l_eval.kind, ctx);
    ret.val = ctx.builder().CreateInBoundsGEP(word_type, ptr_expr.first,
                                              {ptr_expr.second});

    return ExprResult::Ok(ret);
  }
  case Binop::Mul:
  case Binop::Div:
  case Binop::Mod:
  case Binop::Lshift:
  case Binop::Rshift:
  case Binop::Bitand:
  case Binop::Bitor:
  case Binop::Xor: {
    auto r_try_eval = rhs.codegen(ctx);
    if (r_try_eval.is_err())
      return r_try_eval;

    auto r_eval = std::move(r_try_eval).unwrap();

    if (r_eval.kind == ExprKind::Unknown) {
      auto &node = static_cast<ASTVariableExpr &>(rhs);
      auto msg =
          std::string("Invalid use of unknown identifier: ") + node.name();

      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));

      return ExprResult::Err(std::move(err));
    }

    return ExprResult::Ok(expr_arithmetic(op, lhs_type, l_eval, r_eval, ctx));
  }

  default:
    // This is an invariant -> the initial match at the ASTBinop node should
    // dispatch to binop_assign
    assert(false && "Assignment operator sent to binop_expr.");
  }
}

// ------------- MAIN ---------------------------------
bool generate_main_entry_point(Llctx &ctx) {
  // Get the function pointer for main.

  auto eh_main = ctx.get_function(main_name());

  // If this fires, there's an issue with the name mangling.
  // --This function only gets called if there's a main function detected.
  assert(eh_main && "No main function found in Llctx.");

  ctx.start_new_function();

  auto word_type = ctx.word_type();
  auto ptr_type = ctx.ptr_type();
  auto libc_int_type = get_libc_int_type(ctx);

  auto f_type =
      ll::FunctionType::get(libc_int_type, {libc_int_type, ptr_type}, false);

  // This has to match libc's "main" (as far as I know).
  auto fn = ll::Function::Create(f_type, ll::Function::ExternalLinkage, "main",
                                 ctx.mod());

  // Handle setting OptimizeForSize/MinSize depending on what's set in the
  // codegen ctx
  switch (ctx.size_opt()) {
  case SizeOpt::SmallSize: {
    fn->addFnAttr(ll::Attribute::OptimizeForSize);
    break;
  }
  case SizeOpt::Minsize: {
    fn->addFnAttr(ll::Attribute::MinSize);
    break;
  }
  default:
    break;
  }

  // Create a basic block.
  auto bb = ll::BasicBlock::Create(ctx.ctx(), "main", fn);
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
  ll::Value *narg = argc;
  narg = ctx.builder().CreateZExt(narg, word_type, "libc_int_to_word");
  // Decrement by one.
  narg = ctx.builder().CreateSub(narg, ll::ConstantInt::get(word_type, 1),
                                 "adjust_argc");
  // Create Arg, is argv + 1.
  // --Just use opaque pointer type (is char*)
  ll::Value *arg = ctx.builder().CreateInBoundsGEP(
      ptr_type, argv, {ll::ConstantInt::get(word_type, 1)}, "adjust_argv");

  // Create the function call.
  auto eh_f_type =
      ll::FunctionType::get(word_type, {word_type, ptr_type}, false);
  // Call the Ehmain function.
  // --These -always- return a word.
  ll::Value *ret =
      ctx.builder().CreateCall(eh_f_type, eh_main, {narg, arg}, "eh_main");

  // Bitcast ret to libc_int_type and return it.
  ret = ctx.builder().CreateTrunc(ret, libc_int_type);
  ctx.builder().CreateRet(ret);

  // Run the verifier over it to make sure the IR is correct.
  // verifyFunction returns 0 on success, 1 on an error.
  auto ok = !verifyFunction(*fn);

  if (!ok) {
    ctx.emit_warning("Failed to compile main entry-point function");
  }

  return ok;
}

//--------------GLOBAL---------------------------------

Result<void, errors::EhErrorLocated> ASTFnDefn::codegen(Llctx &ctx) {
  // Clear the context to start creating a new fn.
  ctx.start_new_function();

  // Copy the name before mangling.
  std::string fn_name{m_name};
  eh_mangle::mangle_name(fn_name);

  auto word_type = ctx.word_type();
  auto ptr_type = ctx.ptr_type();
  auto f_type = ll::FunctionType::get(word_type, {word_type, ptr_type}, false);

  // Create the function prototype
  auto fn = ll::Function::Create(f_type, ll::Function::ExternalLinkage, fn_name,
                                 ctx.mod());

  // Handle setting OptimizeForSize/MinSize depending on what's set in the
  // codegen ctx
  switch (ctx.size_opt()) {
  case SizeOpt::SmallSize: {
    fn->addFnAttr(ll::Attribute::OptimizeForSize);
    break;
  }
  case SizeOpt::Minsize: {
    fn->addFnAttr(ll::Attribute::MinSize);
    break;
  }
  default:
    break;
  }

  // NOTE: fn -> addAttribute(Attribute::MustProgress); can be used
  // to get the optimizer to scrub infinite loops/gotos.
  // --This isn't -really- part of the language; it's a C thing, so I'm
  //   hesitant to slap that on, but it could be a decision to be exposed if a
  //   "modernize" toggle is implemented.
  //
  // -- *** Since ASTRepeat is a construct in this language,
  //    I don't think it's truly correct to add MustProgress.

  // Create the starting block
  auto bb = ll::BasicBlock::Create(ctx.ctx(), "entry", fn);
  ctx.builder().SetInsertPoint(bb);

  // If we're generating debug symbols, set the subprogram in the function.
  // (returns nullptr if not)
  auto sp =
      ctx.debug_emit_subprogram(m_name, fn->getName(), line(), m_args.size());

  if (sp) {
    fn->setSubprogram(sp);
    // This unsets the location for prolog emission.
    // See: kaleidoscope ch 9 for reasoning for the hack.
    ctx.debug_emit_location(nullptr);
  }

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
  // to treat as a pseudofunction that just loads the word.
  // ** If someone sticks .Nargs, .Arg as function arguments, they're going to
  // collide and emit a message.
  ctx.add_fn_arg(nargs_name(), ".Nargs", narg_alloca->getName().str(),
                 narg_alloca, line(), col());

  // If there's a debug ctx, send narg to be the 1st parameter in the fn.
  // It's fine if __EhArg, __EhNargs are both in their mangled form.
  // They're added as additional parameters in the function.
  ctx.debug_declare_alloca_param(narg_alloca, nargs_name(), 0, line());

  // ** This is SSA and not an alloca **
  // ** It's debug information has to be recorded as intrinsic **
  auto eh_arg = (fn_args.begin() + 1);
  eh_arg->setName(arg_name());

  ctx.add_fn_arg(arg_name(), ".Arg", eh_arg->getName().str(), eh_arg, line(),
                 col());

  // ** offset_from_argv has to be any negative number as a sentinel to know
  // this is "arg."
  // The debug intrinsic is -slightly- different.
  ctx.debug_declare_ssa_param(eh_arg, arg_name(), 1, -1, line());

  // For the remaining parameters, store their GEP
  // -i.e. store the pointer-arithmetic computation so that
  //  the resulting address points to a word that can be loaded.
  //
  //  --> at runtime, this will result in UB if a caller doesn't supply the
  //  correct number of args.
  for (size_t i = 0; i < m_args.size(); ++i) {
    // I'm not actually sure if the name is -particularly- necessary, but it
    // may be handy for debugging.

    // Mangle the name for codegen.
    std::string arg_id{m_args[i]};
    eh_mangle::mangle_name(arg_id);

    auto slot = ctx.builder().CreateInBoundsGEP(
        word_type, eh_arg, {ll::ConstantInt::get(word_type, i)}, arg_id);
    // Create a binding in the fn_args map.
    // ** the fallback_name should be accessible from slot -> getName()
    // ** Note, these are the starting line/column of the function, not the
    //    parameter itself, unfortunately :(
    // ** but it's close enough.
    ctx.add_fn_arg(arg_id, m_args[i], slot->getName().str(), slot, line(),
                   col());

    // If there's a debug ctx, add the argument as SSA from the arg ptr.
    // ** the arg_idx is + 2 to insert all parameters -after- nargs and arg.
    // The offset_from_argv is just i.

    // ** use m_args[i] as the name here, since we want the debugging info to
    // reflect the code as written.
    ctx.debug_declare_ssa_param(eh_arg, m_args[i], i + 2, static_cast<int>(i),
                                line());
  }

  // Emit the location (if there's a debug ctx).
  // ** if there's no debug ctx, this is a nop.
  // ** The prologue emission hack (per llvm) is expected to have already
  //    been performed when generating the debug info.
  ctx.debug_emit_location(m_block->get_location());

  // TODO: error logic if the block is incorrect, pls.
  // Codegen the body of the function.
  auto stat_res = m_block->codegen(ctx);
  if (stat_res.is_err())
    return stat_res;

  // Get the location of the cursor to check if it has a return value.
  auto end_block = ctx.builder().GetInsertBlock();
  if (!end_block->getTerminator()) {
    // Create an implicit return
    auto ret_val = ll::UndefValue::get(word_type);
    ctx.builder().CreateRet(ret_val);
  }

  // Pop the debug function scope (if there's a debug ctx).
  // (Otherwise it's just a nop).
  ctx.debug_clear_fn_scope();

  // Validate the function
  // ** verifyFunction returns true if it breaks llvm rules.
  //    Otherwise, it returns false.
  auto ok = !verifyFunction(*fn);

  // TODO: consider stopping the module compilation if a function fails to
  // compile
  // ** (when these functions can return a Result<...>, this should probably
  // -stop- compiling the unit).
  if (!ok) {
    ctx.emit_warning(line(), col(), "Failed to compile function: " + m_name);
  }

  // Add the function to the named functions map
  // mangled, written name, fallback name
  // ** This includes multiple mains -> this isn't an error, only the first one
  // is used.
  ctx.add_function(fn_name, m_name, fn->getName().str(), fn, line(), col());

  // Update the ctx if this module's name is an Eh "main"
  // ** This is idempotent if there are multiple main() -> it's just a flag.
  if (is_main(m_name)) {
    ctx.alert_has_main();
  }

  // Ok(())
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTGlobalNumber::codegen(Llctx &ctx) {
  // Generate the codegen for the value.
  auto try_data = m_initial_value->codegen(ctx);

  if (try_data.is_err())
    return StatResult::Err(std::move(try_data).err());

  auto data = std::move(try_data).unwrap();

  // For sanity's sake, assert that data is type word.
  // ** The grammar should completely prevent this.
  assert(data.kind == ExprKind::Word &&
         "Type invariant violated in ASTGlobalNumber codegen.");

  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  auto type = ll::Type::getIntNTy(ctx.ctx(), ptr_size);

  // Cast it to a Constant*:
  // this data can only be ConstantInt or GlobalVariable; both of which are
  // constant.
  ll::Constant *init = static_cast<ll::Constant *>(data.val);

  // Mangle the identifier name.
  std::string id{m_name};
  eh_mangle::mangle_name(id);

  // Create the global variable
  auto g_num = new ll::GlobalVariable(
      ctx.mod(), type, false, ll::GlobalValue::ExternalLinkage, init, id);

  // If we have a debug context, emit the metadata and bind it to g_num.

  // ** Since all global variables have extern linkage, they're considered
  // extern_visible.
  auto gve =
      ctx.debug_declare_global_var(m_name, g_num->getName(), {}, line(), true);

  if (gve) {
    g_num->addDebugInfo(gve);
  }

  // In case of collisions, the following are supplied
  // ** mangled, given name, fallback name, location
  ctx.add_extern(id, m_name, g_num->getName().str(), g_num, ExprKind::Word,
                 line(), col());

  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTGlobalArray::codegen(Llctx &ctx) {
  // Perform the size tiebreak for the allocation
  auto size = std::max(m_size + 1, m_initial_values.size());

  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Bit-cast all pointer-types to Int, not the other way around.
  auto type = ll::Type::getIntNTy(ctx.ctx(), ptr_size);

  // Handle the pointer-promotions at ASTWordDeref and similar.
  auto arr_type = ll::ArrayType::get(type, size);

  auto arr_values = std::vector<ll::Constant *>(size);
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
    auto try_data = m_initial_values[i]->codegen(ctx);
    if (try_data.is_err())
      return StatResult::Err(std::move(try_data).err());

    auto data = std::move(try_data).unwrap();

    auto val = data.val;
    ll::Constant *init_val;
    switch (data.kind) {
    case ExprKind::Word: {
      // ASTNumber evaluates with ExprKind::Word and is known to already be
      // constant.
      //  It can thusly just be pointer-cast.
      init_val = static_cast<ll::Constant *>(val);
      break;
    }
    case ExprKind::Pointer:
    case ExprKind::BytePointer:
    case ExprKind::Function: {
      // For either of these, it's a global variable to a constant array,
      // bitcast the first element pointer to.
      init_val =
          ll::ConstantExpr::getPtrToInt(static_cast<ll::Constant *>(val), type);
      break;
    }

    // This is a use-before-declare.
    case ExprKind::Unknown: {
      break;
    }

    default:
      // Unknown is a use-before-declare error
      // ---
      // Byte shouldn't ever appear - This is invaariant per the grammar.
      // Foreign shouldn't ever appear - Foreign identifiers only get recorded
      // in extrn statements.
      // Promoted pointers only appear upon use.
      assert(false && "Invalid Expr (foreign/byte) appeared in ASTGlobalArray");
    }

    arr_values[i] = init_val;
  }

  // Emplace the remaining as null value.
  for (size_t i = m_initial_values.size(); i < size; ++i) {
    arr_values[i] = ll::Constant::getNullValue(type);
  }

  ll::Constant *init = ll::ConstantArray::get(arr_type, arr_values);
  // Initialize the global variable.
  //
  // Mangle the identifier name.
  std::string id{m_name};
  eh_mangle::mangle_name(id);
  auto g_arr = new ll::GlobalVariable(
      ctx.mod(), arr_type, false, ll::GlobalValue::ExternalLinkage, init, id);

  auto gve = ctx.debug_declare_global_var(m_name, g_arr->getName(),
                                          DebugTypeInfo(DebugType::Array, size),
                                          line(), true);

  if (gve) {
    g_arr->addDebugInfo(gve);
  }

  // In case of collisions this supplies:
  // mangled, given name, fallback name, location
  ctx.add_extern(id, m_name, g_arr->getName().str(), g_arr, ExprKind::Pointer,
                 line(), col());
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTGlobalString::codegen(Llctx &ctx) {
  // Perform the size tiebreak for the allocation
  size_t size;

  // If we don't have an initial string, just allocate m_size + 1 bytes.
  if (m_initial_string.empty()) {
    size = m_size + 1;
  } else {
    // Do the size tiebreak.
    // --> do str.size() + 1 here to make room for the null byte.
    size = std::max(m_size + 1, m_initial_string.size() + 1);
  }

  // Resize the string to size, "size", so that the null byte(s) get
  // filled in properly.
  m_initial_string.resize(size);

  // Create the global string.
  // Don't add null here -- they've already been added with the resize.
  auto data =
      ll::ConstantDataArray::getString(ctx.ctx(), m_initial_string, false);
  auto str_type = data->getType();

  // Mangle the identifier name.
  std::string id{m_name};
  eh_mangle::mangle_name(id);

  auto g_str = new ll::GlobalVariable(
      ctx.mod(), str_type, false, ll::GlobalValue::ExternalLinkage, data, id);

  auto gve = ctx.debug_declare_global_var(
      m_name, g_str->getName(), DebugTypeInfo(DebugType::String, size), line(),
      true);

  if (gve) {
    g_str->addDebugInfo(gve);
  }

  // In case of collisions
  // mangled, given name, fallback name, location
  ctx.add_extern(id, m_name, g_str->getName().str(), g_str,
                 ExprKind::BytePointer, line(), col());
  return StatResult::Ok();
}

// This is not quite the "first-use" semantics per the language.
// ** I -assume- this was more of a "finite memory for symbol table"
//    sort of requirement.
//
// ** In the interest of historical accuracy, I do think this should
//    still be replicated, in some fashion, but it'll require more tables.
// TODO: look into emulating historical semantics.
Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTGlobalIdentifier::codegen(Llctx &ctx) {
  // Get the pointer value from the ctx global identifier tables.

  // These are all guaranteed to be Constant*, so they can be cast and then
  // PtrToInt in global arrays.
  // Mangle the identifier name first.
  std::string id{m_name};
  eh_mangle::mangle_name(id);

  auto val = ctx.get_extern(id);
  if (!val) {
    // Try the function table.
    val = ctx.get_function(id);
  }

  if (!val) {
    // If neither an extern/function, then it's a use-before-declare error.
    auto msg = std::string("Invalid use of unknown identifier: ") + m_name;
    auto err =
        make_error(line(), col(), errors::CompilerError::MissingIdentifier,
                   std::move(msg));

    return ExprResult::Err(std::move(err));
  }

  LLVMExprCodegen ret;
  ret.val = val;
  ret.kind = ExprKind::Pointer;
  return ExprResult::Ok(ret);
}
//--------------EXPRESSIONS-----------------------------

Result<LLVMExprCodegen, errors::EhErrorLocated> ASTCast::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());

  if (!m_expr) {
    // If m_expr is null, emit a warning and return undefined
    ctx.emit_warning(line(), col(), "No argument to cast.");
    ll::Type *type;

    LLVMExprCodegen expr;
    switch (m_type) {
    case CastType::Word: {
      type = ctx.word_type();
      expr.kind = ExprKind::Word;
      break;
    }
    case CastType::Pointer: {
      type = ctx.ptr_type();
      expr.kind = ExprKind::Pointer;
      break;
    }
    case CastType::Byte: {
      type = ctx.ptr_type();
      expr.kind = ExprKind::Byte;
      break;
    }
    }
    expr.val = ll::UndefValue::get(type);
    // Update the value in the table.

    return ExprResult::Ok(std::move(expr));
  }

  auto try_expr = m_expr->codegen(ctx);
  if (try_expr.is_err())
    // NOTE: this may need to be moved? I don't have a great intuition for
    // which constructor gets called for return types.
    return try_expr;

  auto expr = std::move(try_expr).unwrap();

  switch (m_type) {
  case CastType::Word: {
    expr.val = cast_to_word(expr.val, expr.kind, ctx);
    expr.kind = ExprKind::Word;
    break;
  }
  case CastType::Pointer: {
    expr.val = cast_to_ptr(expr.val, expr.kind, ctx);
    expr.kind = ExprKind::Pointer;
    break;
  }
  case CastType::Byte: {
    // This isn't illegal and assumed to be correct behavior - but warn anyway
    // just in-case.
    // ** It's planned to store a "disable-warnings" flag in Llctx to just nop
    // if warnings are turned off.
    if (expr.kind != ExprKind::Byte) {
      ctx.emit_warning(line(), col(),
                       "Truncation to byte; potential loss of information.");
    }

    expr.val = cast_to_byte(expr.val, expr.kind, ctx);
    expr.kind = ExprKind::Byte;
    break;
  }
  }
  return ExprResult::Ok(std::move(expr));
}

// ** maybe propagate unknowns back up to where it's more relevant.
// -- It's only a bit sticky with function calls, so maybe don't.
// -- Not sure.
Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTVariableExpr::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // std::cout << "Processing AST VariableExpr" << std::endl;
  // Perform the lookup on the mangled name.

  std::string id{m_name};
  eh_mangle::mangle_name(id);

  auto lookup = lookup_addr(ctx, id);
  // If it's unknown, then this is considered a semantic violation
  // since this codegen is called up during rvalue evaluation.
  LLVMExprCodegen ret;
  ret.kind = lookup.second;
  switch (lookup.second) {
  case ExprKind::Promoted:
  case ExprKind::Word: {
    // Create a word load.
    ret.val = ctx.builder().CreateLoad(ctx.word_type(), lookup.first);
    ret.val = ctx.builder().CreateIntToPtr(ret.val, ctx.word_type());
    break;
  }
  case ExprKind::Byte: {
    // Create a byte load.
    ret.val = ctx.builder().CreateLoad(ctx.byte_type(), lookup.first);
    break;
  }
  case ExprKind::Unknown: {

    auto msg = std::string("Invalid use of unknown identifier: ") + m_name;
    auto err =
        make_error(line(), col(), errors::CompilerError::MissingIdentifier,
                   std::move(msg));

    return ExprResult::Err(std::move(err));
  }
  default:
    // Pointer(/Function)/BytePointer/Foreign/ all just
    // return the address. A foreign extern identifier
    // is -assumed- to be a word, but is only evaluated
    // as such in an rvalue context.
    {
      if (ctx.is_shadowed(id)) {
        // Shadowed pointers are an alloca and need to be loaded.
        ret.val = ctx.builder().CreateLoad(ctx.ptr_type(), lookup.first);
      } else {
        ret.val = lookup.first;
      }
      break;
    }
  }

  return ExprResult::Ok(ret);
}

Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTExprList::codegen(Llctx &ctx) {
  auto size = m_exprs.size();
  // This deals exclusively in words.
  auto type = ctx.word_type();

  auto arr_type = ll::ArrayType::get(type, size);
  auto arr_values = std::vector<ll::Constant *>(size);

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
    auto try_data = m_exprs[i]->codegen(ctx);
    // If any one of these is an error, bail out of codegen entirely.
    if (try_data.is_err())
      return try_data;
    auto data = std::move(try_data).unwrap();

    auto val = data.val;
    ll::Constant *init_val;
    switch (data.kind) {
    case ExprKind::Word: {
      // ASTNumber evaluates with ExprKind::Word and is known to already be
      // constant.
      //  It can thusly just be pointer-cast.
      init_val = static_cast<ll::Constant *>(val);
      break;
    }
    case ExprKind::Pointer:
    case ExprKind::BytePointer:
      // Function pointers are allowed in global expr lists.
    case ExprKind::Function: {
      // For either of these, it's a global variable to a constant array,
      // cast the first element pointer to.
      init_val =
          ll::ConstantExpr::getPtrToInt(static_cast<ll::Constant *>(val), type);
      break;
    }
    default:
      assert(false && "Byte/foreign/promoted/unknown constants in global "
                      "initializer list.");
    }

    arr_values[i] = init_val;
  }

  ll::Constant *init = ll::ConstantArray::get(arr_type, arr_values);
  auto anon_arr = new ll::GlobalVariable(ctx.mod(), arr_type, true,
                                         ll::GlobalValue::PrivateLinkage, init);

  // Same as ASTStringConst; don't treat the address as significant.
  // Just the constant values in the array.
  anon_arr->setUnnamedAddr(ll::GlobalValue::UnnamedAddr::Global);

  // Prep the return struct
  LLVMExprCodegen ret;
  ret.val = anon_arr;
  ret.kind = ExprKind::Pointer;
  return ExprResult::Ok(ret);
}

// The complexity is buried in the above binop functions.
Result<LLVMExprCodegen, errors::EhErrorLocated> ASTBinop::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto binop_cat = binop_category(m_op);
  switch (binop_cat) {
  case BinopCategory::Assign:
    return binop_assignment(*m_lhs.get(), *m_rhs.get(), ctx);
  case BinopCategory::AugAssign:
    return binop_aug_assign(m_op, *m_lhs.get(), *m_rhs.get(), ctx);
  case BinopCategory::Expr:
    return binop_expr(m_op, *m_lhs.get(), *m_rhs.get(), ctx);
  default:
    assert(false && "Unreachable case in binop codegen.");
  }
}

Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTUnaryop::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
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

  auto word_type = ctx.word_type();
  auto ptr_type = ctx.ptr_type();
  switch (m_op) {
  case Unop::Addr: {
    ret.kind = ExprKind::Pointer;
    auto type = m_expr->type();
    if (type == ASTType::ASTVariableExpr) {
      auto &node = *static_cast<ASTVariableExpr *>(m_expr.get());
      // Perform the lookup.
      std::string id{node.name()};
      eh_mangle::mangle_name(id);
      auto addr = lookup_addr(ctx, id);

      if (!addr.first) {
        auto msg =
            std::string("Invalid use of unknown identifier: ") + node.name();
        auto err =
            make_error(line(), col(), errors::CompilerError::MissingIdentifier,
                       std::move(msg));

        return ExprResult::Err(std::move(err));
      }

      // Check for shadowing
      // If the variable is shadowed, a load needs to be performed.
      if (ctx.is_shadowed(id)) {
        ret.val = ctx.builder().CreateLoad(ctx.ptr_type(), addr.first);
      } else {
        ret.val = addr.first;
      }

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
      auto try_addr = node.address(ctx);
      if (try_addr.is_err())
        return ExprResult ::Err(std::move(try_addr).err());
      ret.val = std::move(try_addr).unwrap();
    } else if (type == ASTType::ASTStringDeref) {
      auto &node = *static_cast<ASTStringDeref *>(m_expr.get());
      // Again, this is best-effort, but there are more rules in place.
      // The LHS must be the absolute pointer and thus
      // scalar{ptr} is UB and will be a runtime error.
      auto try_addr = node.address(ctx);
      if (try_addr.is_err())
        return ExprResult::Err(std::move(try_addr).err());
      ret.val = std::move(try_addr).unwrap();
    } else {
      auto err = make_error(line(), col(), errors::CompilerError::IllegalLvalue,
                            "Cannot take the address of an rvalue.");
      return ExprResult::Err(std::move(err));
    }
    break;
  }
  case Unop::Neg: {
    auto try_expr = m_expr->codegen(ctx);
    if (try_expr.is_err())
      return try_expr;
    auto expr = std::move(try_expr).unwrap();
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
      // This is only true if m_expr is a variable expr.
    case ExprKind::Unknown: {
      auto &node = static_cast<ASTVariableExpr &>(*m_expr.get());
      auto msg =
          std::string("Invalid use of unknown identifier: ") + node.name();
      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));
      return ExprResult::Err(std::move(err));
    }
    default: {
      // Check first for shadowing.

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
    auto try_expr = m_expr->codegen(ctx);
    if (try_expr.is_err())
      return try_expr;

    auto expr = std::move(try_expr).unwrap();

    auto val = cast_to_word(expr.val, expr.kind, ctx);
    // ICmp it with 0 to create logical not.
    // This is i1, so it needs to be zexted back.
    ret.val =
        ctx.builder().CreateICmpEQ(val, ll::ConstantInt::get(word_type, 0));
    ret.val = ctx.builder().CreateZExt(ret.val, word_type);
    break;
  }
  case Unop::Bitnot: {
    // This one can be whatever the original type was, but needs pointer
    // casting.
    auto try_expr = m_expr->codegen(ctx);
    if (try_expr.is_err())
      return try_expr;

    auto expr = std::move(try_expr).unwrap();

    ret.kind = expr.kind;
    switch (expr.kind) {
    // This will just operate on the type itself.
    case ExprKind::Byte:
    case ExprKind::Word: {
      ret.val = ctx.builder().CreateNot(expr.val);
      break;
    }
      // This can only happen after a Variable lookup.
    case ExprKind::Unknown: {
      auto &node = static_cast<ASTVariableExpr &>(*m_expr.get());
      auto msg =
          std::string("Invalid use of unknown identifier: ") + node.name();
      auto err =
          make_error(node.line(), node.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));
      return ExprResult::Err(std::move(err));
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
    // This is invariant and should be considered unreachable.
    assert(false && "Unreachable: Invalid unop in ASTUnop codegen.");
  }

  return ExprResult::Ok(ret);
}

// NOTE: as mentioned above the InBounds contract is not enforced by llvm.
// An incorrect program indexing out of bounds is UB, and optimization
// passes will make this difficult to differentiate between an
// implementation error and a genuine program error.
// --i.e. test on correct programs first to make sure the implementation is
// correct.
//
Result<ll::Value *, errors::EhErrorLocated> ASTWordDeref::address(Llctx &ctx) {
  // Get the dereferencing type for the GEP and the load.
  auto type = ctx.word_type();

  // This is invariant by the grammar.
  assert(m_rhs && "No offset in ASTWordDeref.");

  // Evaluate both halves
  auto try_rhs = m_rhs->codegen(ctx);
  if (try_rhs.is_err())
    return AddrResult::Err(std::move(try_rhs).err());

  auto rhs = std::move(try_rhs).unwrap();

  auto try_lhs = m_lhs->codegen(ctx);
  if (try_lhs.is_err())
    return AddrResult::Err(std::move(try_lhs).err());

  auto lhs = std::move(try_lhs).unwrap();

  // Check which half is the absolute pointer.
  // If -both- are pointer, pick the LHS.

  // For foreign identifiers that -are- pointers,
  // I think it has to be the case that if the address is required,
  // it should have to be &id, specifically.
  bool rhs_has_ptr = false;
  switch (rhs.kind) {
    // ExprKind::Promoted is assumed to have already been loaded and holds the
    // pointer value.
  case ExprKind::Promoted: {
    // It -does- need to be turned into a pointer to be able to dereference it
    // though.
    rhs.val = cast_to_ptr(rhs.val, rhs.kind, ctx);
    // The fallthrough in this switch is intentional.
  }
  case ExprKind::Pointer:
  case ExprKind::BytePointer:
    // If the rhs is a function pointer, this is a logic error, but not
    // a synctactical one.
    // It is legal to dereference a function pointer; it's just going to result
    // in problems.
  case ExprKind::Function: {
    rhs_has_ptr = true;
    break;
  }
    // Foreign identifiers used as exprs are assumed to be word.
  case ExprKind::Foreign: {
    // Create a load instruction.
    rhs.val = ctx.builder().CreateLoad(type, rhs.val);
    rhs.kind = ExprKind::Word;
    break;
  }
    // This is a genuine use-before-declare, and is a semantic violation.
  case ExprKind::Unknown: {
    auto &node = static_cast<ASTVariableExpr &>(*m_rhs.get());
    auto msg = std::string("Invalid use of unknown identifier: ") + node.name();
    auto err =
        make_error(node.line(), node.col(),
                   errors::CompilerError::MissingIdentifier, std::move(msg));
    return AddrResult::Err(std::move(err));
  }
  default:
    break;
  }

  // If the lhs has a foreign identifier -used- on the lhs,
  // it can be assumed to -be- a pointer only if the rhs isn't a pointer.
  bool lhs_has_ptr = false;
  switch (lhs.kind) {
  case ExprKind::Promoted: {
    // It -does- need to be turned into a pointer to be able to dereference it
    // though.
    lhs.val = cast_to_ptr(lhs.val, lhs.kind, ctx);
    // The fallthrough in this switch is intentional.
  }
  case ExprKind::Pointer:
  case ExprKind::BytePointer:
    // Same as rhs -> this is a logic error, but not enforced by the language.
  case ExprKind::Function: {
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
      lhs.val = cast_to_ptr(lhs.val, ExprKind::Word, ctx);
      lhs.kind = ExprKind::Word;
    }
    break;
  }

  case ExprKind::Unknown: {
    auto &node = static_cast<ASTVariableExpr &>(*m_lhs.get());
    auto msg = std::string("Invalid use of unknown identifier: ") + node.name();
    auto err =
        make_error(node.line(), node.col(),
                   errors::CompilerError::MissingIdentifier, std::move(msg));
    return AddrResult::Err(std::move(err));
  }
  default:
    break;
  }

  // For storing the GEP
  ll::Value *addr;

  // There's a bug in the current pointer-promotion implementation.
  // -I'm not quite sure what that is.
  // -Always casting to pointer is -not- the solution,
  //   -But use it currently for debugging, as it's a reasonably good
  //    breakpoint.
  //
  // (lhs_has, rhs_has) => addition,
  // (!lhs_has, rhs_has) => GEP, rhs is abs ptr
  // (lhs_has, !hrs_has) => GEP, lhs is abs ptr
  // (!lhs_has, !rhs_has) => GEP, lhs is promoted to abs ptr.
  // See above for justification: tl;dr--it's not guaranteed that the in memory
  // representation is a pointer; a "promoted" pointer can sometimes
  // be assumed to be "Pointer"/"BytePointer" in exprs, depending
  // on the expression.
  // (e.g.: ptr + ptr -> which ExprKind? Eh is typeless, so this is undecidable)
  // -IF- the deduced pointer from the above heuristic is already ptr, then
  // cast_to_ptr will just return it back. If it's not, or the ExprKind is
  // not completely correct, it'll CreateIntToPtr which should get scrubbed out
  // if it's actually a redundant call.
  if (lhs_has_ptr && rhs_has_ptr) {
    lhs.val = cast_to_ptr(lhs.val, lhs.kind, ctx);
    addr = ctx.builder().CreateAdd(lhs.val, rhs.val);
  } else if (!lhs_has_ptr && rhs_has_ptr) {
    rhs.val = cast_to_ptr(rhs.val, rhs.kind, ctx);
    addr = ctx.builder().CreateInBoundsGEP(type, rhs.val, {lhs.val});
  } else if (lhs_has_ptr && !rhs_has_ptr) {
    lhs.val = cast_to_ptr(lhs.val, lhs.kind, ctx);
    addr = ctx.builder().CreateInBoundsGEP(type, lhs.val, {rhs.val});
  } else {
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
    //
    // *** Pointer casts can -help- with this, but if
    //     -both- are pointers, then it's UB.
    auto ptr = cast_to_ptr(lhs.val, lhs.kind, ctx);
    addr = ctx.builder().CreateInBoundsGEP(type, ptr, {rhs.val});
  }

  return AddrResult::Ok(addr);
}

Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTWordDeref::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto type = ctx.word_type();
  auto try_addr = address(ctx);

  // Bail out of codegen if there's an error.
  if (try_addr.is_err())
    return ExprResult::Err(std::move(try_addr).err());

  // Unwrap the value and proceed.
  auto addr = std::move(try_addr).unwrap();
  // Create the load
  auto load = ctx.builder().CreateLoad(type, addr);

  // The load produces a "Word" as far as this array dereference is
  // concerned. See above NOTE.
  LLVMExprCodegen ret;
  ret.val = load;
  ret.kind = ExprKind::Word;
  return ExprResult::Ok(ret);
}

Result<ll::Value *, errors::EhErrorLocated>
ASTStringDeref::address(Llctx &ctx) {
  // Get the dereferencing type.
  auto type = ctx.byte_type();

  // Get the Word dereferncing type in-case one of the sides is foreign
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  auto word_type = ll::Type::getIntNTy(ctx.ctx(), ptr_size);

  // Some of this can probably be factored out, since the behavior
  // is similar to the ASTWordDeref and the GEP only differs on type.
  //
  // -> this is probably a good case for additional nodes in the inheritance
  //    hierarchy.
  //
  // -> or, just write a function that takes in m_lhs/m_rhs.

  // Evaluate both halves
  auto try_rhs = m_rhs->codegen(ctx);
  if (try_rhs.is_err())
    return AddrResult::Err(std::move(try_rhs).err());

  auto rhs = std::move(try_rhs).unwrap();

  auto try_lhs = m_lhs->codegen(ctx);
  if (try_lhs.is_err())
    return AddrResult::Err(std::move(try_lhs).err());

  auto lhs = std::move(try_lhs).unwrap();

  bool rhs_has_ptr = false;
  switch (rhs.kind) {
    // This is assumed to be loaded and holding the ptr value.
  case ExprKind::Promoted: {
    // It -does- need to be turned into a pointer to be able to dereference it
    // though.
    rhs.val = ctx.builder().CreateIntToPtr(rhs.val, type);
    // The fallthrough in this switch is intentional.
  }
  case ExprKind::Pointer:
  case ExprKind::BytePointer:
    // This is not a semantic error, but a logical one.
  case ExprKind::Function: {
    rhs_has_ptr = true;
    break;
  }
  case ExprKind::Foreign: {
    // Create a load instruction.
    rhs.val = ctx.builder().CreateLoad(word_type, rhs.val);
    rhs.kind = ExprKind::Word;
    break;
  }

  case ExprKind::Unknown: {
    auto &node = static_cast<ASTVariableExpr &>(*m_rhs.get());
    auto msg = std::string("Invalid use of unknown identifier: ") + node.name();
    auto err =
        make_error(node.line(), node.col(),
                   errors::CompilerError::MissingIdentifier, std::move(msg));
    return AddrResult::Err(std::move(err));
  }
  default:
    break;
  }

  // If the lhs has a foreign identifier -used- on the lhs,
  // it can be assumed to -be- a pointer only if the rhs isn't a pointer.
  bool lhs_has_ptr = false;
  switch (lhs.kind) {
    // This is assumed to be loaded and holding the ptr value.
  case ExprKind::Promoted: {
    // It -does- need to be turned into a pointer to be able to dereference it
    // though.
    lhs.val = ctx.builder().CreateIntToPtr(lhs.val, type);
    // The fallthrough in this switch is intentional.
  }
  case ExprKind::Pointer:
  case ExprKind::BytePointer:
  case ExprKind::Function: {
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

  case ExprKind::Unknown: {
    auto &node = static_cast<ASTVariableExpr &>(*m_lhs.get());
    auto msg = std::string("Invalid use of unknown identifier: ") + node.name();
    auto err =
        make_error(node.line(), node.col(),
                   errors::CompilerError::MissingIdentifier, std::move(msg));
    return AddrResult::Err(std::move(err));
  }
  default:
    break;
  }

  // For storing the GEP
  ll::Value *addr;

  // ** -One- of these is treated as the absolute pointer.
  // --> if both are pointers, it's UB, but legal.
  // (lhs_has, rhs_has) => addition,
  // (!lhs_has, rhs_has) => GEP, rhs is abs ptr
  // (lhs_has, !hrs_has) => GEP, lhs is abs ptr
  // (!lhs_has, !rhs_has) => GEP, lhs is promoted to abs ptr.
  //
  // *** It's not always guaranteed that the "pointer"
  //     from an expr is internally pointer type.
  //     For the most part, this should be true,
  //     but in-case of pointer-promotion  that's
  //     in a deeply-nested expresision, it can
  //     propagate a word (promoted pointer)
  //     that hasn't yet been cast above.
  // *** cast_to_ptr will just return the pointer value again if it's already
  //     of pointer type.
  if (lhs_has_ptr && rhs_has_ptr) {
    lhs.val = cast_to_ptr(lhs.val, lhs.kind, ctx);
    addr = ctx.builder().CreateAdd(lhs.val, rhs.val);
  } else if (!lhs_has_ptr && rhs_has_ptr) {
    rhs.val = cast_to_ptr(rhs.val, rhs.kind, ctx);
    addr = ctx.builder().CreateInBoundsGEP(type, rhs.val, {lhs.val});
  } else if (lhs_has_ptr && !rhs_has_ptr) {
    lhs.val = cast_to_ptr(lhs.val, lhs.kind, ctx);
    addr = ctx.builder().CreateInBoundsGEP(type, lhs.val, {rhs.val});
  } else {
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
    //
    // *** Pointer casts can -help- with this, but if
    //     -both- are pointers, then it's UB.
    lhs.val = cast_to_ptr(lhs.val, lhs.kind, ctx);
    addr = ctx.builder().CreateInBoundsGEP(type, lhs.val, {rhs.val});
  }

  return AddrResult::Ok(addr);
}

Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTStringDeref::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto type = ctx.byte_type();
  auto try_addr = address(ctx);
  if (try_addr.is_err())
    return ExprResult::Err(std::move(try_addr).err());
  ll::Value *addr = std::move(try_addr).unwrap();

  // Create the load
  auto load = ctx.builder().CreateLoad(type, addr);

  // This dereference produces a byte.
  LLVMExprCodegen ret;
  ret.val = load;
  ret.kind = ExprKind::Byte;
  return ExprResult::Ok(ret);
}

//   NOTE: a fair amount of this could could be factored out into a
//   function. The only differing behavior between pre and Post is that Post
//   requires to return a subtraction (or the previous value).
//   ** They're also long and I don't want to have to maintain
//      coherence.
//      -> It's a case where inheritance might be useful
//      (or tag-type + static cast)
//      -> or just send a reference to m_variable and m_inc_type
//   -- For now, just kung-fu copy-paste the code.
//
// TODO: once a solution has been reasoned out for ExprKind::Pointer vs
// array, come back to this and factor out the bulk of the top level code +
// the switch case into a utility function. Most of the code between Pre and
// PostIncDec is identical.
Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTPreIncDec::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // These are only valid on lvalues/names: ASTWordDeref, ASTVariableExpr,
  // (ASTStringDeref is a byte-name).

  // Check the semantics by interrogating the type.
  auto ast_type = m_variable->type();
  if (!(ast_type == ASTType::ASTWordDeref ||
        ast_type == ASTType::ASTVariableExpr)) {

    auto err = make_error(line(), col(), errors::CompilerError::IllegalLvalue,
                          "Cannot inc/decrement rvalue.");

    return ExprResult::Err(std::move(err));
  }

  LLVMExprCodegen ret;
  ret.kind = ExprKind::Word;

  // For loading/Constants.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  auto type = ll::Type::getIntNTy(ctx.ctx(), ptr_size);
  auto byte_type = ctx.byte_type();

  int diff = (m_inc_type == IncrementType::Increment) ? 1 : -1;

  if (ast_type == ASTType::ASTWordDeref) {
    auto pre_incr = ll::ConstantInt::get(type, diff, true, false);
    ASTWordDeref &arr = *static_cast<ASTWordDeref *>(m_variable.get());
    // Get the address.
    auto try_addr = arr.address(ctx);
    if (try_addr.is_err())
      return ExprResult::Err(std::move(try_addr).err());

    auto addr = std::move(try_addr).unwrap();
    // Create a load
    // & Create an add/sub (+- 1)
    ret.val =
        ctx.builder().CreateAdd(ctx.builder().CreateLoad(type, addr), pre_incr);

    // Create a store
    ctx.builder().CreateStore(ret.val, addr);
    // Return the add/sub
    return ExprResult::Ok(ret);
  }

  ASTVariableExpr &var = *static_cast<ASTVariableExpr *>(m_variable.get());
  std::string id{var.name()};
  eh_mangle::mangle_name(id);
  // Figure out -what- it is first.
  auto lookup = lookup_addr(ctx, id);

  // If it's a Word/Byte/Foreign, the logic remains as per above.
  // If it's Pointer/StringPointer, bump the address (GEP)
  switch (lookup.second) {
  case ExprKind::Foreign:
  case ExprKind::Word: {
    auto pre_incr = ll::ConstantInt::get(type, diff, true, false);
    ret.val = ctx.builder().CreateAdd(
        ctx.builder().CreateLoad(type, lookup.first), pre_incr);
    ctx.builder().CreateStore(ret.val, lookup.first);
    break;
  }

  case ExprKind::Byte: {
    auto pre_incr = ll::ConstantInt::get(byte_type, diff, true, false);
    // Perform byte arithmetic.
    ret.val = ctx.builder().CreateAdd(
        ctx.builder().CreateLoad(byte_type, lookup.first), pre_incr);
    ctx.builder().CreateStore(ret.val, lookup.first);
    break;
  }

    // TODO: come back to this once arrays and pointers are separated.
    // -- The logic is going to be slightly different, since the tracked
    // non-array pointer
    //    will just be a word alloca.

    // NOTE: this will make the initial element inaccessible without reversing
    // the operation/storing the address.
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    auto pre_incr = ll::ConstantInt::get(type, diff, true, false);

    // Store in the Llctx, but don't create a store instruction.
    // If the original array wasn't stored elsewhere, then the first element can
    // no longer be accessed.
    // Similarly, incrementing out of bounds is UB.
    // NOTE: if these -do- happen to clobber a global scope variable,
    //     it -should- create a shadow local variable that only exists for the
    //     life of the function.

    if (!ctx.is_shadowed(id)) {
      create_shadow_pointer(ctx, id, lookup.first, lookup.second);
      // Get the new shadowed pointer.
      lookup = lookup_addr(ctx, id);
      assert(lookup.first && "Missing base shadow pointer.");
      assert(is_pointer(lookup.second) &&
             "ExprKind not recorded in shadow pointer creation.");
    }

    // Load the shadow pointer:
    auto addr = ctx.builder().CreateLoad(ctx.ptr_type(), lookup.first);
    // Increment it
    ret.val = ctx.builder().CreateInBoundsGEP(type, addr, {pre_incr});
    // Create a store instruction.
    ctx.builder().CreateStore(ret.val, lookup.first);
    break;
  }
  case ExprKind::Promoted: {
    auto pre_incr = ll::ConstantInt::get(type, diff, true, false);
    // Load the pointer:
    auto addr = ctx.builder().CreateLoad(ctx.ptr_type(), lookup.first);
    // Increment it
    ret.val = ctx.builder().CreateInBoundsGEP(type, addr, {pre_incr});
    // Create a store instruction.
    ctx.builder().CreateStore(ret.val, lookup.first);
    break;
  }

  // This is an invalid lvalue.
  case ExprKind::Function: {
    auto msg =
        std::string(
            "Illegal lvalue reference, cannot inc/decrement function: ") +
        var.name();
    auto err = make_error(var.line(), var.col(),
                          errors::CompilerError::IllegalLvalue, std::move(msg));
    return ExprResult::Err(std::move(err));
  }
  default: {
    auto msg = std::string("Invalid use of unknown identifier: ") + var.name();
    auto err =
        make_error(var.line(), var.col(),
                   errors::CompilerError::MissingIdentifier, std::move(msg));
    return ExprResult::Err(std::move(err));
  }
  }

  return ExprResult::Ok(ret);
}

Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTPostIncDec::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // These are only valid on lvalues/names: ASTWordDeref, ASTVariableExpr,
  // (ASTStringDeref is a byte-name).

  // Check the semantics by interrogating the type.
  auto ast_type = m_variable->type();
  if (!(ast_type == ASTType::ASTWordDeref ||
        ast_type == ASTType::ASTVariableExpr)) {

    auto err = make_error(line(), col(), errors::CompilerError::IllegalLvalue,
                          "Cannot inc/decrement rvalue.");

    return ExprResult::Err(std::move(err));
  }

  LLVMExprCodegen ret;
  ret.kind = ExprKind::Word;

  // For loading/Constants.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  auto type = ll::Type::getIntNTy(ctx.ctx(), ptr_size);
  auto byte_type = ctx.byte_type();

  int diff = (m_inc_type == IncrementType::Increment) ? 1 : -1;

  if (ast_type == ASTType::ASTWordDeref) {
    auto post_incr = ll::ConstantInt::get(type, diff, true, false);
    ASTWordDeref &arr = *static_cast<ASTWordDeref *>(m_variable.get());
    // Get the address.
    auto try_addr = arr.address(ctx);
    if (try_addr.is_err())
      return ExprResult::Err(std::move(try_addr).err());

    auto addr = std::move(try_addr).unwrap();
    // Create a load
    auto pre_val = ctx.builder().CreateLoad(type, addr);

    // & Create an add/sub (+- 1)
    ret.val = ctx.builder().CreateAdd(pre_val, post_incr);

    // Create a store of the new value.
    ctx.builder().CreateStore(ret.val, addr);

    // Return the previous load to avoid additional subtraction
    ret.val = pre_val;
    return ExprResult::Ok(ret);
  }

  ASTVariableExpr &var = *static_cast<ASTVariableExpr *>(m_variable.get());
  // Figure out -what- it is first.
  // ** mangle the name
  std::string id{var.name()};
  eh_mangle::mangle_name(id);
  auto lookup = lookup_addr(ctx, id);

  // If it's a Word/Byte/Foreign, the logic remains as per above.
  // If it's Pointer/StringPointer, bump the address (GEP)
  switch (lookup.second) {
  case ExprKind::Foreign:
  case ExprKind::Word: {
    auto post_incr = ll::ConstantInt::get(type, diff, true, false);
    // Load the previous value
    auto pre_val = ctx.builder().CreateLoad(type, lookup.first);
    // Increment/decrement it
    ret.val = ctx.builder().CreateAdd(pre_val, post_incr);
    // Store it.
    ctx.builder().CreateStore(ret.val, lookup.first);

    // Restore the previous value to avoid the subtraction.
    // This is -technically- not completely historically accurate,
    // but it achieves the same thing.
    ret.val = pre_val;
    break;
  }

  case ExprKind::Byte: {
    auto post_incr = ll::ConstantInt::get(byte_type, diff, true, false);
    auto pre_val = ctx.builder().CreateLoad(byte_type, lookup.first);
    // Perform byte arithmetic.
    ret.val = ctx.builder().CreateAdd(pre_val, post_incr);
    ctx.builder().CreateStore(ret.val, lookup.first);
    // Restore the previous value before returning (avoids the subtraction).
    ret.val = pre_val;
    break;
  }

    // NOTE: this will make the initial element inaccessible without reversing
    // the operation/storing the address.
  case ExprKind::Pointer:
  case ExprKind::BytePointer: {
    auto post_incr = ll::ConstantInt::get(type, diff, true, false);

    // NOTE: if these -do- happen to clobber a global scope variable,
    //     it -should- create a shadow local variable that only exists for the
    //     life of the function.
    if (!ctx.is_shadowed(id)) {
      // If a shadow pointer hasn't already been created,
      // Make one from the base pointer and store the address.
      create_shadow_pointer(ctx, id, lookup.first, lookup.second);
      // Get the new shadowed pointer.
      lookup = lookup_addr(ctx, id);
      assert(lookup.first && "Missing base shadow pointer.");
      assert(is_pointer(lookup.second) &&
             "ExprKind not recorded in shadow pointer creation.");
      // Set the base pointer to the updated address.
    }
    // Then, use the shadow pointer.
    // Load the pointer:
    auto addr = ctx.builder().CreateLoad(ctx.ptr_type(), lookup.first);
    // Increment it
    ret.val = ctx.builder().CreateInBoundsGEP(type, addr, {post_incr});
    // Create a store instruction.
    ctx.builder().CreateStore(ret.val, lookup.first);
    // Return the previous address.
    ret.val = addr;

    break;
  }
  case ExprKind::Promoted: {
    auto post_incr = ll::ConstantInt::get(type, diff, true, false);
    // Load the pointer:
    auto addr = ctx.builder().CreateLoad(ctx.ptr_type(), lookup.first);
    // Increment it
    ret.val = ctx.builder().CreateInBoundsGEP(type, addr, {post_incr});
    // Create a store instruction.
    ctx.builder().CreateStore(ret.val, lookup.first);
    // Return the previous address.
    ret.val = addr;

    break;
  }

  // This is an invalid lvalue.
  case ExprKind::Function: {
    auto msg =
        std::string(
            "Illegal lvalue reference, cannot inc/decrement function: ") +
        var.name();
    auto err = make_error(var.line(), var.col(),
                          errors::CompilerError::IllegalLvalue, std::move(msg));
    return ExprResult::Err(std::move(err));
  }
    // This is a use-before-declare error.
  default: {
    auto msg = std::string("Invalid use of unknown identifier: ") + var.name();
    auto err =
        make_error(var.line(), var.col(),
                   errors::CompilerError::MissingIdentifier, std::move(msg));
    return ExprResult::Err(std::move(err));
  }
  }

  return ExprResult::Ok(ret);
}

Result<LLVMExprCodegen, errors::EhErrorLocated> ASTFnCall::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());

  auto word_type = ctx.word_type();
  auto ptr_type = ctx.ptr_type();
  // Functions are all implicitly variadic, but the stack frame is handled
  // by this runtime.
  auto f_type = ll::FunctionType::get(word_type, {word_type, ptr_type}, false);

  // Get the callee.
  // By the parsing invariants (lvalue checking), this is guaranteed to be
  // ASTVariableExpr or ASTWordDeref.
  // -> whatever it evaluates to, (lookup/loading), it can be assumed to be
  //    a callable.
  // -> Provided the implementation is correct for a correct piece of code,
  //    then it follows that the user has most likely made an error calling
  //    a non callable.

  LLVMExprCodegen callee;
  if (m_lvalue->type() == ASTType::ASTVariableExpr) {
    auto &node = *static_cast<ASTVariableExpr *>(m_lvalue.get());
    // Lookups need to be mangled.
    std::string id{node.name()};
    eh_mangle::mangle_name(id);
    auto addr_p = lookup_addr(ctx, id);

    // If we have an unknown value, create a getOrInsertFunction to link with a
    // potentially unknown function.
    if (addr_p.second == ExprKind::Unknown) {
      auto f_callee = ctx.mod().getOrInsertFunction(id, f_type);
      callee.kind = ExprKind::Function;
      callee.val = f_callee.getCallee();
    } else {
      // Otherwise, try for a function/array address.
      auto try_callee = m_lvalue->codegen(ctx);
      if (try_callee.is_err())
        return try_callee;

      callee = std::move(try_callee).unwrap();
    }
  } else {
    auto try_callee = m_lvalue->codegen(ctx);
    if (try_callee.is_err())
      return try_callee;

    callee = std::move(try_callee).unwrap();
  }

  if (callee.kind == ExprKind::Byte) {
    auto err = make_error(m_lvalue->line(), m_lvalue->col(),
                          errors::CompilerError::IllegalLvalue,
                          "Lvalue is not a callable.");
    return ExprResult::Err(std::move(err));
  }

  // This is an invariant; it should have been addressed above with
  // get-or-insert function.
  // --ExprKind::Unknown is a sentinel member to indicate ("missing from symbol
  // table");
  assert(callee.kind != ExprKind::Unknown &&
         "Unknown functions should already have correct codegen.");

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
  //     first,
  //     then prepare the function call & branch on ExprKind::Function vs
  //     pointer (indirect).

  std::vector<ll::Value *> args;
  args.reserve(m_args.size());

  for (auto &arg : m_args) {
    auto try_expr = arg->codegen(ctx);

    // If we hit an error processing any of the arguments, bail out.
    if (try_expr.is_err())
      return try_expr;

    auto expr = std::move(try_expr).unwrap();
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

  return ExprResult::Ok(ret);
}

Result<LLVMExprCodegen, errors::EhErrorLocated> ASTNumber::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // Get the target's "word" size.
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // Get the LLVM repr for said word.
  auto type = ll::Type::getIntNTy(ctx.ctx(), ptr_size);

  // Construct a ConstantInt -> All numbers are signed,
  // get(type, uint64_t value, IsSigned, ImplicitTrunc = false)
  auto val = ll::ConstantInt::get(type, m_val, true, false);

  // Prep the return struct
  LLVMExprCodegen ret;
  ret.val = val;
  ret.kind = ExprKind::Word;
  return ExprResult::Ok(ret);
}

Result<LLVMExprCodegen, errors::EhErrorLocated> ASTByte::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto type = ctx.byte_type();
  auto val = ll::ConstantInt::get(type, m_byte, true, false);

  // Prep the return struct
  LLVMExprCodegen ret;
  ret.val = val;
  // Kind is set to byte to trigger bitcasts.
  // Adding a byte to a word is legal, so the rhs needs to be
  // cast and sign-extended before the add.
  ret.kind = ExprKind::Byte;
  return ExprResult::Ok(ret);
}

// I -think-? This is correct?  I'm not sure.
// Expect to have to return to this.
// Private Linkage here to keep all interned string constants that aren't
// ASTGlobalString within the current translation unit.
// ASTGlobalString needs to be handled differently.
Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTStringConst::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // This creates a constant string array to be
  // emplaced in the global ".data" section
  auto data = ll::ConstantDataArray::getString(ctx.ctx(), m_value, true);
  auto str_type = data->getType();
  auto anon_arr = new ll::GlobalVariable(
      ctx.mod(), str_type, true, ll::GlobalValue::PrivateLinkage, data, "");

  anon_arr->setUnnamedAddr(ll::GlobalValue::UnnamedAddr::Global);

  LLVMExprCodegen ret;
  ret.val = anon_arr;
  ret.kind = ExprKind::BytePointer;
  return ExprResult::Ok(ret);
}

Result<LLVMExprCodegen, errors::EhErrorLocated>
ASTTernary::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto type = ctx.word_type();
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();

  // This is an invariant and not an error.
  assert(parent_fn && "A ternary can only be inside a function.");
  auto then = ll::BasicBlock::Create(ctx.ctx(), "then", parent_fn);
  auto else_bb = ll::BasicBlock::Create(ctx.ctx(), "else", parent_fn);
  auto merge = ll::BasicBlock::Create(ctx.ctx(), "else", parent_fn);

  auto try_cond_eval = m_test->codegen(ctx);
  if (try_cond_eval.is_err())
    return try_cond_eval;

  auto cond_eval = std::move(try_cond_eval).unwrap();
  // This is a "check for nonzero" to get i1 (boolean)
  ll::Value *cmp = cast_to_word(cond_eval.val, cond_eval.kind, ctx);

  // Create the test.
  cmp = ctx.builder().CreateICmpNE(cmp, ll::ConstantInt::get(type, 0));
  // Create the conditional branch.
  // --> if the test succeeds, we go to then, else else_bb
  ctx.builder().CreateCondBr(cmp, then, else_bb);

  // Switch to the else block, evaluate the expression and cache in a
  // variable for PN
  ctx.builder().SetInsertPoint(else_bb);
  auto try_else_val = m_else->codegen(ctx);
  if (try_else_val.is_err())
    return try_else_val;

  auto else_val = std::move(try_else_val).unwrap();
  else_bb = ctx.builder().GetInsertBlock();
  // Create an unconditional branch to "merge"
  ctx.builder().CreateBr(merge);

  // Do the same for "then"
  ctx.builder().SetInsertPoint(then);
  auto try_then_val = m_then->codegen(ctx);
  if (try_then_val.is_err())
    return try_then_val;

  auto then_val = std::move(try_then_val).unwrap();
  then = ctx.builder().GetInsertBlock();
  ctx.builder().CreateBr(merge);

  // Swap to write in the merge block
  ctx.builder().SetInsertPoint(merge);

  // Despite everything being "word",
  // some bitcasting needs to be done if the lhs/rhs don't agree.
  // -Technically- ExprKind::Promoted and ExprKind::Word have the same memory
  // representation, but they'll just get returned.
  // ** In a mixed expression: e.g. p = &a => p = (expr) ? p : word
  //    it's not super clear -what- that means.
  // ** In keeping with trying to emulate Eh's semantics as much as possible
  //    I think this should assume that if an address appears in the expression
  //    anywhere, that it should be interpreted as an address.
  // ** (set as ExprKind::Promoted if there are pointers and let the caller
  //     decide what to do)
  auto lhs_ptr = is_pointer(then_val.kind);
  auto rhs_ptr = is_pointer(else_val.kind);

  auto both_ptr_type = (lhs_ptr && rhs_ptr) &&
                       then_val.kind != ExprKind::Promoted &&
                       else_val.kind != ExprKind::Promoted;

  auto kind = then_val.kind;
  if (then_val.kind != else_val.kind && !both_ptr_type) {

    then_val.val = cast_to_word(then_val.val, then_val.kind, ctx);
    else_val.val = cast_to_word(else_val.val, else_val.kind, ctx);
    kind = (lhs_ptr || rhs_ptr) ? ExprKind::Promoted : ExprKind::Word;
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
  return ExprResult::Ok(ret);
}
// -------------STATEMENTS-------------------------------

Result<void, errors::EhErrorLocated> ASTAuto::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // -> Loop through and codegen everything
  // -> Variable declarations are statements and update the symbol tables
  // accordingly.
  //
  // --> since these only happen within functions, there should always be a
  // basic block to get via the parent.

  for (auto &var : m_names) {
    // This is an invariant.
    assert(var && "Null pointer in ASTAuto node.");

    auto res = var->codegen(ctx);
    if (res.is_err())
      return res;
  }
  return StatResult::Ok();
}

// NOTE: since names themselves are not technically
// all that significant, their specific location data
// ends up being the extrn statement itself.
//
// This is less rich for debugging and warnings,
// the line information is generally most useful.
Result<void, errors::EhErrorLocated> ASTExtern::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());

  // NOTE:
  // Since it's not technically known until linking, whether an extern
  // is a genuine linked storage class, or a use-before-declare,
  // this assumes it's foreign linkage and does the codegen accordingly.
  // *** This needs to be documented; the use-before-declare will still be
  //     an issue; it'll just be caught at link time with an Eh-prefixed
  //     (manngled) name.

  // Foreign identifiers in rvalue contexts get implicitly loaded as a
  // scalar, Since it's assumed to be the intention. Only local and -known-
  // externs pointers will decay to their address in rvalue context. i.e.
  // use &id to get the address of a foreign/undeclared identifier.
  auto word_type = ctx.word_type();
  for (auto name : m_names) {

    // Mangle the identifier name for lookup.
    // ** the tables only store the mangled names.
    std::string id{name};
    eh_mangle::mangle_name(id);
    // Check the extern map
    auto try_extern = ctx.get_extern(id);
    if (try_extern) {

      // This is an invariant that needs to hold for the program to be correct.
      assert(ctx.get_extern_kind(id) &&
             "No extern kind to accompany known global extern.");

      // Since we've got a successful lookup, the variable is defined
      // already in the module, and so it's already had its debug information
      // attached.

      // Register its visibility.
      //
      // ** Since it was grabbed from the symbol tables, it's assumed
      //    to be local to the module.
      //
      // ** If there are duplicate identifiers, the context emits a warning,
      //    but both identifiers have to refer to the same thing, so the
      //    duplicate is effectively ignored.
      ctx.add_visible_extern(id, name, ExternIdKind::Local, line(), col());
    } else {
      // Register a foreign identifier of type word.
      // It'll -be- a pointer and is expected to decay/cast to what it needs
      // to be to be able to use it. The bit-width is going to be the same
      // no matter what, so it's expected to be fine.
      //
      // ** It's unlikely to cause any collisions, but to encourage "first-use"
      //    rules, grab the name from the generated variable.

      auto foreign = ctx.mod().getOrInsertGlobal(id, word_type);

      // Generate debug information for the identifier
      auto gve =
          ctx.debug_declare_foreign_var(name, foreign->getName(), line());

      if (gve) {
        foreign->addDebugInfo(gve);
      }

      // getOrInsertGlobal is expected to be idempotent, so its
      // redefinition -should- not collide once the identifier is known.
      ctx.add_foreign(id, foreign);
    }
  }
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTScalarVariable::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // Declarations are separate from initialization, so just create the
  // entry-block alloca.

  // Create a temporary builder at the last known insertion point.
  // This asserts that this is being called in a function.
  auto tmp = ctx.entry_builder();

  // Get the LLVM repr for said word.
  auto type = ctx.word_type();

  // Mangle the identifier name to prevent any weird collisions -> and to just
  // keep everything consistent for lookups.
  std::string id{m_name};
  eh_mangle::mangle_name(id);

  // Create the temp alloca.
  auto alloca = tmp.CreateAlloca(type, nullptr, id);
  // Update the most recent Instruction.
  ctx.set_last_entry_inst(alloca);

  // Emit the debug declaration (if there's a debug ctx).
  // ** These are words, so their internal debug representation is non-pointer.
  ctx.debug_declare_auto_var(alloca, m_name, DebugTypeInfo(), line(), col());

  // Push the alloca to the local auto symbol tables
  // ** mangled, given name, fallback name, location data.
  ctx.add_auto(id, m_name, alloca->getName().str(), alloca, ExprKind::Word,
               line(), col());

  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTArrayVariable::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // Create a temporary builder at the last known insertion point.
  // This asserts that this is being called in a function.
  auto tmp = ctx.entry_builder();

  // Create the array type -> the size is allocated m_size + 1
  auto arr_type = ll::ArrayType::get(ctx.word_type(), m_size + 1);

  // Mangle the identifier name to prevent any weird collisions -> and to just
  // keep everything consistent for lookups.
  std::string id{m_name};
  eh_mangle::mangle_name(id);

  // Create the temp alloca.
  auto alloca = tmp.CreateAlloca(arr_type, nullptr, id);
  ctx.set_last_entry_inst(alloca);

  // Emit the debug declaration (if there's a debug ctx).
  // ** These are arrays, so their internal debug representation is pointer.
  ctx.debug_declare_auto_var(alloca, m_name,
                             DebugTypeInfo(DebugType::Array, m_size + 1),
                             line(), col());

  // Push the alloca to the local auto symbol tables
  // ** mangled, given name, fallback name, location data.
  ctx.add_auto(id, m_name, alloca->getName().str(), alloca, ExprKind::Pointer,
               line(), col());
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTStringVariable::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // Create a temporary builder at the last known insertion point.
  // This asserts that this is being called in a function.
  auto tmp = ctx.entry_builder();

  auto type = ctx.byte_type();
  auto arr_type = ll::ArrayType::get(type, m_size + 1);

  // Mangle the identifier name to prevent any weird collisions -> and to just
  // keep everything consistent for lookups.
  std::string id{m_name};
  eh_mangle::mangle_name(id);

  auto alloca = tmp.CreateAlloca(arr_type, nullptr, id);
  // I'm not sure whether automatic strings have to be null-initialized or
  // not.
  // TODO: come back to this after further research --> it's most likely
  // supposed to be left completely uninitialized to place responsibility
  // on the programmer.
  // If not, and it should be null-initialized, uncomment these few lines
  // --- I believe per the spec it's supposed to be zero'd out
  auto ptr_size = ctx.mod().getDataLayout().getPointerSizeInBits();
  // // Get the LLVM repr for said word.
  auto size_type = ll::Type::getIntNTy(ctx.ctx(), ptr_size);
  auto size = ll::ConstantInt::get(size_type, m_size + 1);

  auto set = tmp.CreateMemSet(alloca, ll::ConstantInt::get(type, 0), size,
                              ll::MaybeAlign(1));

  // Update the context's last insertion point to follow initialization.
  ctx.set_last_entry_inst(set);

  // Emit the debug declaration (if there's a debug ctx).
  // ** These are strings, so their internal debug representation is pointer.
  ctx.debug_declare_auto_var(alloca, m_name,
                             DebugTypeInfo(DebugType::String, m_size + 1),
                             line(), col());

  // Add to the symbol table
  // ** mangled, given name, fallback name, location data.
  ctx.add_auto(id, m_name, alloca->getName().str(), alloca,
               ExprKind::BytePointer, line(), col());
  return StatResult::Ok();
}

// Gotos and labels don't really need to be mangled at all.
Result<void, errors::EhErrorLocated> ASTGoto::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());

  auto block = ctx.get_goto_block(m_label);

  // If the block doesn't exist yet, assume it will.
  // LLVM will catch malformed IR and per my knowledge,
  // the only semantic rule (like B) is that the label has to be defined
  // within the function.
  if (!block) {
    auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
    // This is an invariant.
    assert(parent_fn && "Goto exists outside of a function.");
    block = ll::BasicBlock::Create(ctx.ctx(), m_label, parent_fn);
    ctx.add_goto_label(m_label, block->getName().str(), block, line(), col());
  }

  // Create an unconditional branch (jump) to the goto block.
  ctx.builder().CreateBr(block);

  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  // This is an invariant -> by the grammar this is not possible.
  assert(parent_fn && "ASTGoto exists outside of a function.");

  auto dead_bb =
      ll::BasicBlock::Create(ctx.ctx(), "unreachable_after_goto", parent_fn);
  // Insert into an arbitrary "dead" basic block.
  ctx.builder().SetInsertPoint(dead_bb);
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTLabel::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // Create the start of another "basic block" with insertion point,
  // then place in the Llctx for lookup.
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();

  // This is an invariant.
  assert(parent_fn && "ASTLabel exists outside of a function.");

  // Check whether the label exists.
  auto bb = ctx.get_goto_block(m_name);
  // If it doesn't, this is the first time we've seen the label
  // (ie. There's a previous goto that jumps here.)
  bool new_label = false;
  if (!bb) {
    bb = ll::BasicBlock::Create(ctx.ctx(), m_name, parent_fn);
    new_label = true;
  }

  // Create an unconditional branch to the block.
  ctx.builder().CreateBr(bb);
  ctx.builder().SetInsertPoint(bb);

  // Add the goto label to the Llctx if it's not already in the table.
  if (new_label) {
    // ** this emits a warning on collisions, only the first label has
    // significance.
    ctx.add_goto_label(m_name, bb->getName().str(), bb, line(), col());
  }

  // The rest of the codegen is in the block that follows this particular label.
  // Return the codegen for it.
  // --> Until it's proven necessary that a terminator is
  //     absolutely required/needs to be checked for,
  //     don't bother checking here.
  //
  // ** A label in the middle of the function just emits the rest
  //    of the body of the function-->which is guaranteed to return.
  // ** If another label is marked, the current block will branch-always into
  // it.
  return m_block->codegen(ctx);
}

Result<void, errors::EhErrorLocated> ASTReturn::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  ll::Value *ret_val;
  auto type = ctx.word_type();

  // If it's an empty return, treat it as "undefined."
  if (!m_retval) {
    ret_val = ll::UndefValue::get(type);
  } else {
    // Otherwise, evaluate the expression, find out what it is, and bitcast
    // it.
    auto try_eval = m_retval->codegen(ctx);
    if (try_eval.is_err())
      return StatResult::Err(std::move(try_eval).err());

    auto eval = std::move(try_eval).unwrap();
    ret_val = cast_to_word(eval.val, eval.kind, ctx);
  }

  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  // This is an invariant.
  assert(parent_fn && "ASTReturn exists outside of a function.");

  // Create a return statement.
  ctx.builder().CreateRet(ret_val);
  // Fill in an empty "unreachable block"
  auto dead_bb =
      ll::BasicBlock::Create(ctx.ctx(), "unreachable_after_return", parent_fn);
  // Insert into an arbitrary "dead" basic block.
  ctx.builder().SetInsertPoint(dead_bb);
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTIf::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto type = ctx.word_type();
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();

  // This is an invariant.
  assert(parent_fn && "ASTIf exists outside of a function.");

  auto then = ll::BasicBlock::Create(ctx.ctx(), "then", parent_fn);
  auto merge = ll::BasicBlock::Create(ctx.ctx(), "merge", parent_fn);

  // Create the "cond"/cmp test.
  auto try_cond_eval = m_cond->codegen(ctx);
  if (try_cond_eval.is_err())
    return StatResult::Err(std::move(try_cond_eval).err());

  auto cond_eval = std::move(try_cond_eval).unwrap();

  // This is a "check for nonzero" to get i1 (boolean)
  ll::Value *cond = cast_to_word(cond_eval.val, cond_eval.kind, ctx);

  // Create the test.
  cond = ctx.builder().CreateICmpNE(cond, ll::ConstantInt::get(type, 0));

  // Push a branch context.
  ctx.push_branch_context();

  // Handle "else"
  if (m_else) {
    auto else_bb = ll::BasicBlock::Create(ctx.ctx(), "else", parent_fn);
    // Create the if-then-else branch
    ctx.builder().CreateCondBr(cond, then, else_bb);
    // Write the else code.
    ctx.builder().SetInsertPoint(else_bb);

    // Store the result of the codegen and bail out if there's an error.
    auto else_res = m_else->codegen(ctx);
    if (else_res.is_err())
      return else_res;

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

  auto then_res = m_then->codegen(ctx);
  if (then_res.is_err())
    return then_res;

  // If there's no early return in the "then" block, branch to the "merge"
  // to continue computation.
  // --This should actually be an invariant, but keep it here for now
  //   and remove it once it's shown the invariant holds.
  then = ctx.builder().GetInsertBlock();
  if (!then->getTerminator())
    ctx.builder().CreateBr(merge);

  // Pop the branch context.
  ctx.pop_branch_context();

  // Set the builder to point to the "merge" block for the rest of the
  // function.
  ctx.builder().SetInsertPoint(merge);
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTFor::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto type = ctx.word_type();
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  // This is an invariant.
  assert(parent_fn && "ASTFor exists outside of a function.");

  auto cond = ll::BasicBlock::Create(ctx.ctx(), "loop_cond", parent_fn);
  // Loop body block
  auto then = ll::BasicBlock::Create(ctx.ctx(), "body", parent_fn);
  // Loop Increment
  auto incr = ll::BasicBlock::Create(ctx.ctx(), "increment", parent_fn);
  // Loop after block.
  auto merge = ll::BasicBlock::Create(ctx.ctx(), "merge", parent_fn);
  // Push a loop context to the llctx.
  // (next = increment, break = merge)
  ctx.push_loop_context({incr, merge});
  // Emit the pre-loop expr (if it's there).
  if (m_start) {
    auto start_res = m_start->codegen(ctx);
    if (start_res.is_err()) {
      return StatResult::Err(std::move(start_res).err());
    }
  }

  // Unconditionally branch into cond
  ctx.builder().CreateBr(cond);

  // Set the inertion pt for cond block
  ctx.builder().SetInsertPoint(cond);
  // Emit expr-test into the cond block.
  // Create the "cond"/cmp test.
  auto try_cond_eval = m_test->codegen(ctx);
  if (try_cond_eval.is_err())
    return StatResult::Err(std::move(try_cond_eval).err());

  auto cond_eval = std::move(try_cond_eval).unwrap();
  // This is a "check for nonzero" to get i1 (boolean)
  ll::Value *cmp = cast_to_word(cond_eval.val, cond_eval.kind, ctx);

  // Create the test.
  cmp = ctx.builder().CreateICmpNE(cmp, ll::ConstantInt::get(type, 0));
  // Create the branch
  ctx.builder().CreateCondBr(cmp, then, merge);

  // Emit the body.
  ctx.builder().SetInsertPoint(then);
  auto body_res = m_body->codegen(ctx);
  if (body_res.is_err())
    return body_res;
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
  if (m_step) {
    auto step_res = m_step->codegen(ctx);
    if (step_res.is_err())
      return StatResult::Err(std::move(step_res).err());
  }
  // Unconditionally branch back to cond for the next loop iteration.
  // it's not possible for expressions to change the control flow.
  ctx.builder().CreateBr(cond);
  // Et voila.

  // Set the insertion to merge to continue emitting.
  ctx.builder().SetInsertPoint(merge);

  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTWhile::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto type = ctx.word_type();
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  // This is an invariant.
  assert(parent_fn && "ASTWhile exists outside of a function.");

  // ** since next/break necessitate this, there needs to be a cond block.
  // ** i.e. This can't be rotated to save on branching
  //    -> llvm's loop rotate can deal with this in an optimization pass.
  // Cond block -> jump back to this unconditionally after loop body..
  auto cond = ll::BasicBlock::Create(ctx.ctx(), "loop_cond", parent_fn);
  // Loop body block
  auto then = ll::BasicBlock::Create(ctx.ctx(), "body", parent_fn);
  // Loop end block.
  auto merge = ll::BasicBlock::Create(ctx.ctx(), "merge", parent_fn);

  // Push a new Loop Context (cond = next, merge = break) to the llctx
  ctx.push_loop_context({cond, merge});
  // Branch unconditionally from this block into cond
  ctx.builder().CreateBr(cond);

  // Set the inertion pt for cond block
  ctx.builder().SetInsertPoint(cond);
  // Emit the icmp.
  auto try_cond_eval = m_cond->codegen(ctx);
  if (try_cond_eval.is_err())
    return StatResult::Err(std::move(try_cond_eval).err());

  auto cond_eval = std::move(try_cond_eval).unwrap();
  // This is a "check for nonzero" to get i1 (boolean)
  ll::Value *cmp = cast_to_word(cond_eval.val, cond_eval.kind, ctx);
  // Create the test.
  cmp = ctx.builder().CreateICmpNE(cmp, ll::ConstantInt::get(type, 0));
  // Create the branch
  ctx.builder().CreateCondBr(cmp, then, merge);

  // Move to the "then" block
  ctx.builder().SetInsertPoint(then);
  // Emit the body of the loop.
  auto body_res = m_body->codegen(ctx);
  if (body_res.is_err())
    return body_res;

  // Pop the loop context.
  ctx.pop_loop_context();

  // Emit a branch back to the cond if we don't already have a terminator.
  then = ctx.builder().GetInsertBlock();
  if (!then->getTerminator())
    ctx.builder().CreateBr(cond);

  // Set the builder to point to the merge block for the rest of the parent
  // statements.
  ctx.builder().SetInsertPoint(merge);
  return StatResult::Ok();
}

// TODO: test that the ASTRepeat codegen is correct pls.
Result<void, errors::EhErrorLocated> ASTRepeat::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  // This is an invariant.
  assert(parent_fn && "ASTRepeat exists outside of a function.");

  auto then = ll::BasicBlock::Create(ctx.ctx(), "repeat", parent_fn);
  auto merge = ll::BasicBlock::Create(ctx.ctx(), "merge", parent_fn);
  // Push a new loop context:
  // (then = next, merge = break)
  ctx.push_loop_context({then, merge});
  // Create unconditional branch to the then block for the repeat loop
  ctx.builder().CreateBr(then);
  ctx.builder().SetInsertPoint(then);
  // Emit the loop body.
  auto body_res = m_body->codegen(ctx);
  if (body_res.is_err())
    return body_res;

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
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTLoopControl::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // --- next/break aren't supposed to be used outside of loop contexts
  // --- e.g. in a select statement.
  auto loop_ctx = ctx.loop_top();
  // This is an invariant (and should be enforced by the grammar)
  assert(loop_ctx && "Loop control statement outside of loop.");

  auto bb =
      (m_control == LoopControl::Break) ? loop_ctx->b_break : loop_ctx->b_next;

  // Create an unconditional branch to said block.
  ctx.builder().CreateBr(bb);
  // Create a dead block to capture IR that still emits following the
  // break/next.
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();

  // Also invariant.
  assert(parent_fn && "ASTLoopControl exists outside of function.");

  auto dead_bb = ll::BasicBlock::Create(
      ctx.ctx(), "unreachable_after_loop_ctrl", parent_fn);

  ctx.builder().SetInsertPoint(dead_bb);
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTWordSelect::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  // Invariant.
  assert(parent_fn && "ASTWordSelect exists outside of function.");
  // Create a merge block for -after-
  // --> if the default case gets run, it needs to jump to the merge right
  // after.
  auto merge = ll::BasicBlock::Create(ctx.ctx(), "wselect_merge", parent_fn);

  auto try_select = m_select->codegen(ctx);
  if (try_select.is_err())
    return StatResult::Err(std::move(try_select).err());

  auto select = std::move(try_select).unwrap();

  // The only way this is ever true is if the select is a variable.
  if (select.kind == ExprKind::Unknown) {
    auto &node = static_cast<ASTVariableExpr &>(*m_select.get());
    auto msg = std::string{"Invalid use of unknown identifier: "} + node.name();
    auto err =
        make_error(node.line(), node.col(),
                   errors::CompilerError::MissingIdentifier, std::move(msg));

    return StatResult::Err(std::move(err));
  }

  // If it's a byte, zext it to a word.
  if (select.kind == ExprKind::Byte) {

    // I don't think this really needs a warning.
    select.val = ctx.builder().CreateZExt(select.val, ctx.word_type());
    select.kind = ExprKind::Word;
  }

  // If it's not already a word, it's a pointer, so cast to a word.
  // -> If it's a "promoted" pointer, it's internal representation is
  //    a word already.
  if (select.kind != ExprKind::Word && select.kind != ExprKind::Promoted) {
    select.val = ctx.builder().CreatePtrToInt(select.val, ctx.word_type());
    select.kind = ExprKind::Word;
  }

  // Push a select context for evaluation
  ctx.push_select_context({select.val, merge});
  // Push a branch context to prevent pointer promotion
  ctx.push_branch_context();

  // Like with string case, default needs to be shoved to the back.
  // -> this emits a warning located at the first default case.
  move_default_case_last(m_cases, ctx);

  // Emit code for each of the cases
  // -> each of these will jump to merge if they don't terminate.
  int i = 0;
  for (auto &w_case : m_cases) {
    ctx.update_select_context_current_case(i++);
    auto w_res = w_case->codegen(ctx);
    // Bail out if there's a failed w_case.
    if (w_res.is_err())
      return w_res;
    // It is -expected- that each set of (possibly fallthrough) cases
    // ends up either in "default" -> branch always to merge.
    // or in the next basic block for creating a comparison branch.
  }

  ctx.pop_select_context();
  ctx.pop_branch_context();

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

  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTWordCase::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();

  // Invariant
  assert(parent_fn && "ASTWordCase exists outside of function.");
  auto select_ctx = ctx.select_top();
  // Invariant
  assert(select_ctx && "No select context in ASTWordCase.");

  auto s_ctx = *select_ctx;
  // Invariant
  assert(s_ctx.b_merge && "No merge in ASTWordCase.");
  // Invariant
  assert(s_ctx.select && "No select in ASTWordCase.");
  // Invariant
  assert(s_ctx.case_no != -1 && "Case number not set in ASTWordCase.");

  // Create a vector of BB's for fallthrough cases + (default case or "next
  // block")
  auto w_cmps = std::vector<ll::BasicBlock *>{};

  // Invariant. --There must be at -least- one condition for a word-case to
  // exist.
  assert(!m_cmps.empty() && "Empty set of word comparisons in word case.");
  w_cmps.reserve(m_cmps.size());

  for (size_t i = 0; i < m_cmps.size(); ++i) {
    w_cmps.push_back(ll::BasicBlock::Create(
        ctx.ctx(),
        "w_cmp_" + std::to_string(s_ctx.case_no) + "_" + std::to_string(i),
        parent_fn));
  }

  // Create an additional BasicBlock for the next stmt.
  auto then = ll::BasicBlock::Create(ctx.ctx(), "then", parent_fn);
  for (size_t i = 0; i < m_cmps.size(); ++i) {
    // --> unpack lhs & rhs, codegen them.
    // 1. val = rhs - select
    // 2. val >= lhs.
    auto &w_pair = m_cmps[i];
    auto try_lhs = w_pair.first->codegen(ctx);
    if (try_lhs.is_err())
      return StatResult::Err(std::move(try_lhs).err());

    auto lhs = std::move(try_lhs).unwrap();
    // If lhs/rhs are already word, the operation is idempotent & just
    // returns the same ptr.
    lhs.val = cast_to_word(lhs.val, lhs.kind, ctx);
    auto try_rhs = w_pair.second->codegen(ctx);
    if (try_rhs.is_err())
      return StatResult::Err(std::move(try_rhs).err());

    auto rhs = std::move(try_rhs).unwrap();

    rhs.val = cast_to_word(rhs.val, rhs.kind, ctx);

    // Create the test value.
    // This is easiest to just do a logical and of:
    // select <= rhs.val
    // select >= lhs.val
    // And them together as boolean and let it be the comp.
    ll::Value *min =
        ctx.builder().CreateICmpSGE(s_ctx.select, lhs.val, "in-min");
    ll::Value *max =
        ctx.builder().CreateICmpSLE(s_ctx.select, rhs.val, "in-max");

    ll::Value *test = ctx.builder().CreateAnd(min, max, "word_test");

    ctx.builder().CreateCondBr(test, then, w_cmps[i]);
    ctx.builder().SetInsertPoint(w_cmps[i]);
  }

  if (m_holds_default) {
    // Branch always into the -then- block.
    ctx.builder().CreateBr(then);
  }

  // Emit the "then" code.
  ctx.builder().SetInsertPoint(then);
  auto block_res = m_block->codegen(ctx);

  if (block_res.is_err())
    return block_res;

  then = ctx.builder().GetInsertBlock();
  // Emit an unconditional branch to merge -->
  // see ASTStringCase for full comment explanation.
  // This invariant is expected to hold, but until proven,
  // this is guarded against.
  if (!then->getTerminator())
    ctx.builder().CreateBr(s_ctx.b_merge);

  // If we've got the default case, there needs to be a dummy block.
  if (m_holds_default) {
    auto dead_bb = ll::BasicBlock::Create(
        ctx.ctx(), "unreachable_after_default", parent_fn);
    ctx.builder().SetInsertPoint(dead_bb);
    return StatResult::Ok();
  }

  // Otherwise, set the cursor back to the last w_cmp block.
  ctx.builder().SetInsertPoint(w_cmps.back());
  return StatResult::Ok();
}

// NOTE: this does call the .Equal that was originally implemented.
// If the select expr (string) is not null terminated, this will encounter UB.
Result<void, errors::EhErrorLocated> ASTStringSelect::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());

  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();

  // Invariant.
  assert(parent_fn && "ASTStringSelect exists outside of function.");
  auto merge = ll::BasicBlock::Create(ctx.ctx(), "sselect_merge", parent_fn);

  auto try_select = m_select->codegen(ctx);

  if (try_select.is_err())
    return StatResult::Err(std::move(try_select).err());
  auto select = std::move(try_select).unwrap();

  // The only way this is true is if the select is ASTVariableExpr
  if (select.kind == ExprKind::Unknown) {
    auto &node = static_cast<ASTVariableExpr &>(*m_select.get());
    auto msg = std::string{"Invalid use of unknown identifier: "} + node.name();
    auto err =
        make_error(node.line(), node.col(),
                   errors::CompilerError::MissingIdentifier, std::move(msg));

    return StatResult::Err(std::move(err));
  }

  // If the exprkind is a byte, that's an error, but don't correct it per
  // language rules. Instead, cast it to a word for chaos <3--but emit a
  // warning to make debugging easier.
  if (select.kind == ExprKind::Byte) {
    ctx.emit_warning(m_select->line(), m_select->col(),
                     "Character literals are not valid in string selects and "
                     "will be treated as an address.");
    // Zext the value to a word.
    select.val = ctx.builder().CreateZExt(select.val, ctx.word_type());
    select.kind = ExprKind::Word;
  }

  // If it's a word, assume it to be a pointer and cast it.
  // If it's a "promoted pointer", it's internal representation is
  // a word --> cast accordingly.
  auto ptr_type = ctx.ptr_type();
  if (select.kind == ExprKind::Word || select.kind == ExprKind::Promoted) {
    select.val = ctx.builder().CreateIntToPtr(select.val, ptr_type);
    select.kind = ExprKind::BytePointer;
  }

  // Push the select ctx to the stack
  // --> If there is no terminator after the statement
  //     emission, there needs to be a branch-always to merge.
  ctx.push_select_context({select.val, merge});
  // Push a branch context to prevent pointer promotion
  ctx.push_branch_context();

  // NOTE: per the semantics as written (see section 10, p 26), it doesn't
  // necessitate that the default case has to be written last in the block
  // --but its codegen has to be done last.
  // --Only the first default case will be respected; there's a warning for
  // this.
  move_default_case_last(m_cases, ctx);

  // Emit code for each of the cases
  // -> each of these will jump to merge if they don't terminate.
  int i = 0;
  for (auto &s_case : m_cases) {
    // Update the current select context's case no.
    ctx.update_select_context_current_case(i++);
    // Codegen the case.
    auto s_res = s_case->codegen(ctx);
    // Bail out if there's a bad case.
    if (s_res.is_err())
      return s_res;
    // It is -expected- that each set of (possibly fallthrough) cases
    // ends up either in "default" -> branch always to merge.
    // or in the next basic block for creating a comparison branch.
    // --There should always be a branch into the next comparison branch
  }
  // Pop the select context
  ctx.pop_select_context();
  ctx.pop_branch_context();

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
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTStringCase::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  // Invariant
  assert(parent_fn && "ASTStringCase exists outside of function.");
  auto select_ctx = ctx.select_top();
  // Invariant
  assert(select_ctx && "No select context in ASTStringCase.");

  auto s_ctx = *select_ctx;
  // Invariant
  assert(s_ctx.b_merge && "No merge in ASTStringCase.");
  // Invariant
  assert(s_ctx.select && "No select in ASTStringCase.");
  // Invariant
  assert(s_ctx.case_no != -1 && "Select case no not updated in ASTStringCase.");

  // Create a vector of BB's for fallthrough cases + (default case or "next
  // block")
  auto s_cmps = std::vector<ll::BasicBlock *>{};

  // This is invariant and should be enforced by the grammar.
  assert(!m_cmps.empty() && "Empty set of string comparisons in select case.");

  s_cmps.reserve(m_cmps.size());
  // Initialize all of the s_cmps blocks (it's easier that way)
  for (size_t i = 0; i < m_cmps.size(); ++i) {
    // -> this sets up both the CASE no + the fallthrough cases no as the
    // label
    s_cmps.push_back(ll::BasicBlock::Create(
        ctx.ctx(),
        "s_cmp_" + std::to_string(s_ctx.case_no) + "_" + std::to_string(i),
        parent_fn));
  }

  // Create an additional BasicBlock for the statement.
  auto then = ll::BasicBlock::Create(ctx.ctx(), "then", parent_fn);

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
    auto try_cmp = m_cmps[i]->codegen(ctx);
    if (try_cmp.is_err())
      return StatResult::Err(std::move(try_cmp).err());

    auto cmp = std::move(try_cmp).unwrap();

    // This is invariant -> the grammar will enforce it.
    assert(cmp.kind == ExprKind::BytePointer &&
           "Non string case in ASTStringCase.");

    // Create a function call to ".Equal"
    // Prep .Nargs() .Arg(n)
    auto argv_p = prep_fn_argv({s_ctx.select, cmp.val}, ctx);
    auto word_type = ctx.word_type();
    auto ptr_type = ctx.ptr_type();
    auto f_type =
        ll::FunctionType::get(word_type, {word_type, ptr_type}, false);

    auto callee = ctx.mod().getOrInsertFunction(equal_name(), f_type);

    auto ret = ctx.builder().CreateCall(callee, {argv_p.first, argv_p.second});
    auto test =
        ctx.builder().CreateICmpEQ(ret, ll::ConstantInt::get(word_type, 1));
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
  auto block_res = m_block->codegen(ctx);
  if (block_res.is_err())
    return block_res;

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
    auto dead_bb = ll::BasicBlock::Create(
        ctx.ctx(), "unreachable_after_default", parent_fn);
    ctx.builder().SetInsertPoint(dead_bb);
    return StatResult::Ok();
  }
  // Otherwise, we don't have a default.
  // Set the cursor to start inserting at the next case comparison.
  ctx.builder().SetInsertPoint(s_cmps.back());
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated> ASTDefaultCase::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // Get the select context.
  auto select_ctx = ctx.select_top();
  // Invariant
  assert(select_ctx && "Default Case codegen without select context.");

  // Load the context.
  auto s_ctx = *select_ctx;
  // Invariant
  assert(s_ctx.b_merge && "No merge block in select context default case.");

  auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
  // Invariant
  assert(parent_fn && "ASTDefaultCase exists outside of function.");

  auto bb = ll::BasicBlock::Create(ctx.ctx(), "default_case", parent_fn);
  // Create an unconditional branch to the block.
  ctx.builder().CreateBr(bb);
  // Set the insertion point to the bb and emit the code.
  ctx.builder().SetInsertPoint(bb);
  auto block_res = m_block->codegen(ctx);

  if (block_res.is_err())
    return block_res;

  // If there's no terminator after codegen, branch always to merge.
  if (!ctx.builder().GetInsertBlock()->getTerminator())
    ctx.builder().CreateBr(s_ctx.b_merge);

  // Create a dead_bb to avoid additional terminator problem.
  auto dead_bb =
      ll::BasicBlock::Create(ctx.ctx(), "unreachable_after_default", parent_fn);
  ctx.builder().SetInsertPoint(dead_bb);
  return StatResult::Ok();
}

// - AT&T syntax is the default.
// - At some point this should hopefully support
//   additional syntaxes.
//   ** As for how that may happen: TBD.
//
// This is going to be nowhere near as sophisticated as Clang/GCC
// I have yet to learn x86 assembly and this language really
// doesn't really have the same philosophies about semantic analysis.
//
// It is up to the programmer to write this correctly if they plan on using it.
// The syntax for this (GNU) can be found here:
// https://wiki.osdev.org/Inline_Assembly
// NOTE: remember to document this --> labels are just appended to the end
// instead of separate asm goto vs asm.
// ** If labels are provided as well as output operands, this is an error (can't
// do both) and will be returned as such.
//
// NOTE: for the interim, no work has been done to ensure that labels/jumping
// have been implemented properly just yet. Don't use them yet or there will be
// chaos.
//
//
// REF:
// - Inline asm in llvm: https://nondot.org/sabre/LLVMNotes/InlineAsm.txt
// - https://llvm.org/docs/LangRef.html#inline-assembler-expressions
//  - For now, template argument modifiers are not going to be supported.
//  - Neither are named (labelled) operands:
//    - For now, use the enumerated outputs.
//    - These will happen after, and will most likely adopt gcc syntax.
//
// - Multiple Return Values (initial implementation notes):
//   https://nondot.org/sabre/LLVMNotes/MultipleReturnValues.txt
//   ** (iirc, this should be implemented as a "struct")
//
Result<void, errors::EhErrorLocated> ASTTwit::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());

  // If the asm template is empty, return an error: this can't compile.
  if (m_asm_template.empty()) {
    auto err = make_error(line(), col(), errors::CompilerError::InvalidAsm,
                          "Empty assembly temlate string.");

    return StatResult::Err(std::move(err));
  }

  // Otherwise, build up the asm template by implicitly concatenating strings.
  std::string asm_tmp{};
  asm_tmp.reserve(11 * m_asm_template.size());
  for (auto &str : m_asm_template)
    asm_tmp += str;

  // -If- there are goto labels, there must not be output labels
  // - No goto labels -> CallInst
  // - Goto labels -> CallBrInst
  // First: check the output registers vs goto labels.
  // We can't both jump and output at the same time.
  auto outputs = !m_out_ops.empty();
  auto jumps = !m_goto_labels.empty();

  // This is an error state.
  if (outputs && jumps) {
    auto err =
        make_error(line(), col(), errors::CompilerError::InvalidAsm,
                   "Cannot branch and output in the same assembly block.");
    return StatResult::Err(std::move(err));
  }

  // AsmString -> m_template
  // Constraints -> concatenate all the output/input strings together, comma
  //                separated?
  //             -> If there's an invalid identifier/missing goto label block,
  //                return error.
  // hasSideEffects -> true
  // ... -> the remaining arguments can be left as the default
  //        (alignStack, asmDialect, canThrow).

  // First, transform the asm template into one for LLVM:
  // %% -> % (registers)
  // $ -> $$ (immediate constants)
  // % -> $ (input/output operands)

  std::string asm_string;
  asm_string.reserve(asm_tmp.size());

  // Boilerplate: handy info
  auto num_outputs = m_out_ops.size();
  auto num_inputs = m_in_ops.size();
  auto word_type = ctx.word_type();

  // Iterate over the characters.
  // NOTE: at the moment this isn't doing any clever parsing
  // to allow explicit label names.
  for (size_t i = 0; i < asm_tmp.size(); ++i) {
    auto ch = asm_tmp[i];
    switch (ch) {
    case '%': {
      // Check the next character.
      // if it's %%, push % (is a register).
      if (i + 1 < asm_tmp.size() && asm_tmp[i + 1] == '%') {
        // Increment i, push '%'
        ++i;
        asm_string.push_back('%');
      } else { // Otherwise, it's %0, %1,... (parameter).
        // Just swap accordingly
        // %0 -> $0
        // Labels will be %{...} -> ${...}
        asm_string.push_back('$');
      }
      break;
    }
    case '$': {
      asm_string.push_back('$');
      asm_string.push_back('$');
      break;
    }
    default: {
      asm_string.push_back(ch);
      break;
    }
    }
  }

  // Create the function return type:
  ll::Type *return_type;
  if (num_outputs == 0) {
    // Void
    return_type = ctx.builder().getVoidTy();
  } else if (num_outputs == 1) {
    // Word
    return_type = word_type;
  } else {
    // Struct members: all are words.
    std::vector<ll::Type *> members(num_outputs, word_type);
    return_type = ll::StructType::get(ctx.ctx(), members);
  }

  // Create the function call type
  // The parameters are the input registers.
  // -> all parameters are "word"
  std::vector<ll::Type *> input_types(num_inputs, word_type);
  auto f_type = ll::FunctionType::get(return_type, input_types, false);

  // Start building the constraints string, the output vector (for struct
  // unpacking), etc.
  std::string constraints;
  // Again, not 100 % sure how to deal with labels here.
  // This pre-allocation is to just reduce allocations -> register names have
  // different sizes.
  // - this is * 2 because they have to be comma separated.
  // -> the final constraint string will have the comma chopped off,
  //    since it's unknown (without parsing), how many constraints there are.
  constraints.reserve((num_outputs * 2 + num_inputs + m_clob_regs.size() * 3) *
                      2);

  // These store -addresses-
  std::vector<ll::Value *> results;
  results.reserve(num_outputs);

  for (auto &op : m_out_ops) {
    // Try and get the address of the output values.
    // If this fails, bail out.
    auto &identifier = op->identifier();
    auto name = identifier.name();
    // Use this for lookup.
    auto id{name};
    eh_mangle::mangle_name(id);
    auto addr = lookup_addr(ctx, id);
    // If the address lookup fails.
    if (!addr.first || addr.second == ExprKind::Unknown) {
      // This is a "failed to find the output variable"
      auto msg = "Invalid use of missing identifier: " + name;
      auto err =
          make_error(identifier.line(), identifier.col(),
                     errors::CompilerError::MissingIdentifier, std::move(msg));
      return StatResult::Err(std::move(err));
    }

    // Otherwise, we have a valid address.
    // -- don't bother with validating the constraint, just push it.
    constraints += op->constraint();
    constraints.push_back(',');
    // Push the address to the results vector.
    results.push_back(addr.first);
  }

  // Inputs: evaluate (codegen) the variable to get its loaded value and push it
  // into a vector for the call.
  std::vector<ll::Value *> args;
  for (auto &op : m_in_ops) {
    auto &identifier = op->identifier();
    auto try_val = identifier.codegen(ctx);
    // If we fail to load the identifier, then it doesn't exist; bail out.
    if (try_val.is_err()) {
      return StatResult::Err(std::move(try_val).err());
    }
    // Otherwise, assume it's valid.
    constraints += op->constraint();
    constraints.push_back(',');
    auto val = std::move(try_val).unwrap();
    args.push_back(val.val);
  }

  // Labels:
  std::vector<ll::BasicBlock *> labels;
  for (auto &label : m_goto_labels) {
    // Look up the label; if there's no BB, it hasn't been created yet.
    auto block = ctx.get_goto_block(label);
    if (!block) {
      // Create one: if the label doesn't end up getting defined,
      // the program will be malformed, since the BB won't have a terminator.
      auto parent_fn = ctx.builder().GetInsertBlock()->getParent();
      assert(parent_fn && "Twit exists outside of a function.");
      block = ll::BasicBlock::Create(ctx.ctx(), label, parent_fn);

      // This shouldn't ever collide, since we only hit this path if the label
      // hasn't been defined yet.
      ctx.add_goto_label(label, block->getName().str(), block, line(), col());
    }

    // Push the block to the labels vector and append the constraint
    labels.push_back(block);

    // !i won't consume the BB and tells llvm "don't consume this."

    // I'm not 100% sure whether some additional care is required to
    // handle label names and whatnot.
    constraints += "!i";
    constraints.push_back(',');
  }

  // Clobbered registers: these need to be in the form: ~{reg} for the IRbuilder
  // string.
  // --> These have to be evaluated last, or llvm will get mad about the
  // constraint string.
  for (auto reg : m_clob_regs) {
    // Start off the string
    std::string clob{"~{"};
    clob.reserve(reg.size());
    for (auto ch : reg) {
      // Skip appending % if it was accidentally typed.
      if (ch == '%')
        continue;

      clob.push_back(ch);
    }
    // Push the closing brace:
    // -> I don't know if it's completely necessary:
    //    I think the parser only validates the opening brace,
    //    but just in case.
    clob.push_back('}');

    // Add it to the constraints string.
    constraints += clob;
    constraints.push_back(',');
  }

  // Pop the final comma off the constraints string (if it's there);
  if (!constraints.empty()) {
    // These asserts both have to hold for the impl to be correct.
    assert(constraints.back() == ',' &&
           "Non-empty constraints string doesn't end with a comma.");
    constraints.pop_back();
    assert(!constraints.empty() &&
           "Constraints string only had a single comma.");
  }

  // Create the inline asm (function):
  // NOTE: I believe this might hard-assert if the assembly is wrong.
  // ** Assert will get stripped out if NDEBUG is defined.
  // --> forking instead of a thread should isolate the process
  //     but it should crash anyway; it'd just be nicer to handle it with the
  //     internal errors api to keep things consistent..

  // Validate the assembly operand to hopefully avoid crashing the inline asm.
  // (it will hard abort on the string being wrong.)
  // --basically, I assume here, that it parses the constraints string
  //   and verifies that the operands match up.
  //
  // --This can be looked up in the source code to confirm.
  auto err = ll::InlineAsm::verify(f_type, constraints);
  if (err) {
    // err -should- coerce into EhError, but if not,
    // just do it here.
    auto loc = errors::EhErrorLocated(std::move(err), line(), col());
    // -> The llvm error itself is likely to have a better message than I could
    //    write here about what's going on.
    // -> Just pass in and return it.
    return StatResult::Err(std::move(loc));
  }

  auto ia = ll::InlineAsm::get(f_type, asm_string, constraints, true);

  // The call diverges from here:
  // If we have labels, set up a callbr.
  // Otherwise, set up a call and unpack the arguments.
  if (jumps) {
    // Set up the callbr.
    // Create a basic block to default jump into
    auto parent = ctx.builder().GetInsertBlock()->getParent();
    assert(parent && "Twit exists outside of function.");
    auto dd = ll::BasicBlock::Create(ctx.ctx(), "asm_fallthrough", parent);

    // Don't cache the result of this; Jumping is mutually exclusive with
    // outputs (like GCC)
    ctx.builder().CreateCallBr(ia, dd, labels, args);

    // Check whether there's a terminator (unlikely to be one, but who knows).
    auto cur_block = ctx.builder().GetInsertBlock();
    // NOTE: this should never be null; if it segfaults, something's wrong with
    // the implementation.
    if (!cur_block->getTerminator()) {
      // Branch always into the dd.
      ctx.builder().CreateBr(dd);
    }

    // Set the cursor to the dd
    ctx.builder().SetInsertPoint(dd);
  } else {
    // Otherwise, create a function call and unpack if there are arguments
    auto call = ctx.builder().CreateCall(ia, args, "asm_call");
    // Handle unpacking the arguments (if any)

    // 1 arg: word type, basic store.
    if (num_outputs == 1) {
      assert(results.size() == 1 &&
             "Result vector should have 1 address but doesn't.");

      // The result here is the CallInst:
      // Emit the store.
      ctx.builder().CreateStore(call, results[0]);

      // More than one arg, struct, unpack.
    } else if (num_outputs > 0) {
      assert(num_outputs == results.size() && "Result vector doesn't match the "
                                              "number of output "
                                              "operands.");
      for (size_t i = 0; i < num_outputs; ++i) {
        // Pull the value out of the struct.
        auto val = ctx.builder().CreateExtractValue(call, i, "asm_result");
        // Store it.
        ctx.builder().CreateStore(val, results[i]);
      }
    }
  }

  // Voila.
  return StatResult::Ok();
}

// This needs to just directly call into a void library function
// (will be written in C, is still TODO).
// The going implementation is just going to signal disable/enable.
Result<void, errors::EhErrorLocated> ASTInterruptControl::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  // Get the "void" type
  auto type = ll::Type::getVoidTy(ctx.ctx());
  ll::FunctionCallee callee;
  // Branch on the type of interrupt control.
  if (m_delta == InterruptDelta::Enable) {
    callee = ctx.mod().getOrInsertFunction(enable_name(), type);
  } else {
    callee = ctx.mod().getOrInsertFunction(disable_name(), type);
  }

  // There are no arguments to send to this function
  ctx.builder().CreateCall(callee);
  return StatResult::Ok();
}

// This is an abstraction over individual statments
// ** -don't- emit location here, because it doesn't technically exist.
Result<void, errors::EhErrorLocated> ASTStatementList::codegen(Llctx &ctx) {
  for (auto &stmt : m_statements) {
    // If there's an error, bail out of the codegen and propagate up.
    auto stat_res = stmt->codegen(ctx);
    if (stat_res.is_err())
      return stat_res;
  }
  return StatResult::Ok();
}

// I'm not sure whether to emit a specific kind of "NOP" here or
// just skip codegen.
// The only "NOP"s in this language are empty statements.
// If that changes, set this to emit something like 0 xor 0
Result<void, errors::EhErrorLocated> ASTNop::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  return StatResult::Ok();
}

Result<void, errors::EhErrorLocated>
ASTExpressionStatement::codegen(Llctx &ctx) {
  ctx.debug_emit_location(get_location());
  auto expr_res = m_expr->codegen(ctx);
  if (expr_res.is_err())
    return StatResult::Err(std::move(expr_res).err());
  return StatResult::Ok();
}
