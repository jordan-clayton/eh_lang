#pragma once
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
