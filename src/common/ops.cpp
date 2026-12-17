#include "common/ops.hpp"

// This can't be constexpr I don't think.
// This probably -should- go in an implementation file.
Result<Binop, void> to_non_assign(Binop b) {
  Binop op;
  switch (b) {
  case Binop::Assign:
  case Binop::Eq:
  case Binop::Neq:
  case Binop::Gt:
  case Binop::GtEq:
  case Binop::Lt:
  case Binop::LtEq:
    return Result<Binop, void>::Err();
  case Binop::Plus:
  case Binop::PlusEq: {
    op = Binop::Plus;
    break;
  }
  case Binop::Minus:
  case Binop::MinusEq: {
    op = Binop::Minus;
    break;
  }
  case Binop::Mul:
  case Binop::TimesEq: {
    op = Binop::Mul;
    break;
  }
  case Binop::Div:
  case Binop::DivEq: {
    op = Binop::Div;
    break;
  }
  case Binop::Mod:
  case Binop::ModEq: {
    op = Binop::Mod;
    break;
  }

  case Binop::Rshift:
  case Binop::RshiftEq: {
    op = Binop::Rshift;
    break;
  }

  case Binop::Lshift:
  case Binop::LshiftEq: {
    op = Binop::Lshift;
    break;
  }
  case Binop::AndEq:
  case Binop::Bitand: {
    op = Binop::Bitand;
    break;
  }
  case Binop::XorEq:
  case Binop::Xor: {
    op = Binop::Xor;
    break;
  }
  case Binop::OrEq:
  case Binop::Bitor: {
    op = Binop::Bitor;
    break;
  }
    // Logical or and and are both already expr operators.
  default: {
    op = b;
    break;
  }
  }
  return Result<Binop, void>::Ok(op);
}
