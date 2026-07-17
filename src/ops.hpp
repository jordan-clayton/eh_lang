#pragma once
#include <string_view>
enum class Binop {
  // These should have the same names as the
  // tokens (Uppercase) in the grammar, in (r)value productions.
  Assign,
  PlusEq,
  MinusEq,
  TimesEq,
  DivEq,
  ModEq,
  RshiftEq,
  LshiftEq,
  AndEq,
  XorEq,
  OrEq,
  Lor,
  Land,
  Eq,
  Neq,
  Gt,
  GtEq,
  Lt,
  LtEq,
  Plus,
  Minus,
  Mul,
  Div,
  Mod,
  Lshift,
  Rshift,
  Bitand,
  Bitor,
  Xor,

};

constexpr std::string_view to_string(Binop b) {
  switch (b) {
  case Binop::Assign:
    return "=";
  case Binop::PlusEq:
    return "+=";
  case Binop::MinusEq:
    return "-=";
  case Binop::TimesEq:
    return "*=";
  case Binop::DivEq:
    return "/=";
  case Binop::ModEq:
    return "%=";
  case Binop::RshiftEq:
    return ">>=";
  case Binop::LshiftEq:
    return "<<=";
  case Binop::AndEq:
    return "&=";
  case Binop::XorEq:
    return "^=";
  case Binop::OrEq:
    return "|=";
  case Binop::Lor:
    return "||";
  case Binop::Land:
    return "&&";
  case Binop::Eq:
    return "==";
  case Binop::Neq:
    return "!=";
  case Binop::Gt:
    return ">";
  case Binop::GtEq:
    return ">=";
  case Binop::Lt:
    return "<";
  case Binop::LtEq:
    return "<=";
  case Binop::Plus:
    return "+";
  case Binop::Minus:
    return "-";
  case Binop::Mul:
    return "*";
  case Binop::Div:
    return "/";
  case Binop::Mod:
    return "%";
  case Binop::Lshift:
    return "<<";
  case Binop::Rshift:
    return ">>";
  case Binop::Bitand:
    return "&";
  case Binop::Bitor:
    return "|";
  case Binop::Xor:
    return "^";
  default:
    return "Unknown";
  }
}

enum class Unop {
  Addr,
  Deref,
  Neg,
  // Bang operator !, logical not.
  Lnot,
  // ~ Bit complement, one's complement.
  Bitnot,
  // Pre/Post Inc/Dec. There are AST nodes for Pre/Post, but
  // it will need to branch on this operand.
  Inc,
  Dec,
};

constexpr std::string_view to_string(Unop u) {
  switch (u) {
  case Unop::Addr:
    return "&";
  case Unop::Deref:
    return "*";
  case Unop::Neg:
    return "-";
  case Unop::Lnot:
    return "!";
  case Unop::Bitnot:
    return "~";
  case Unop::Inc:
    return "++";
  case Unop::Dec:
    return "--";
  default:
    return "Unknown";
  }
}
