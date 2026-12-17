#pragma once

// Since ast.hpp is gigantic (mostly because of my notes), the enum for exposing
// class information exists here.

// This enum is to make it much faster and cheaper to interrogate the
// concrete classes in the hierarchy
// - At this moment this is to solve the issue that a Sum type would
//   do a much better job of solving.
//   but tagged unions/std::variant introduce a lot of headaches
//   and gruesomeness in C++ that I'd prefer not to bother with:
//   - ASTWordDeref is
//     both commutative and are equivalent to writing:
//     *(arr + x) and *(str + y)
//     HOWEVER, that assumes that a machine is strictly word addressable
//     (I assume the string byte indexing was actually
//        hand-assembled to do a masking routine for word-addressable hardware)
//
//     When this language existed, that most-likely -was- the case for most
//     hardware, and hence why its abstract machine design is done that way.
//
//   - Modern machines are not word-addressable, and so this cannot
//     be a simple decay--there does have to be some pointer
//     arithmetic involved.
//   -- And thus there needs to be a way to interrogate which
//      node is a pointer.
//      -- at codegen time, symbol table only return a value
//         it's difficult to expose the -name- for looking up
//         in an additional pointer table.
//
//      -- The alternative is to stick a symbol table into ASTFnDefn
//      -- if this were a typed language, that would be a reasonable
//         and sensible thing to do-->
//          - maintain a symbol table stack during parsing and pop
//            the symbol table into the AST node.
//
//   -- Or: just stick a type tag in the class hierarchy to check as
//      needed (I think this is a lot simpler, for what can be solved simply).
//
//
enum class ASTType {
  // GLOBAL
  ASTFnDefn,
  ASTGlobalNumber,
  ASTGlobalArray,
  ASTGlobalString,
  ASTGlobalIdentifier,
  // EXPRESSIONS
  // NOTE: the grammar allows compile-time list literals of arbitrary size and
  // nesting. This node should appear in the global declarations -only-
  ASTExprList,
  //
  ASTVariableExpr,
  ASTBinop,
  ASTUnaryop,
  ASTWordDeref,
  ASTStringDeref,
  ASTPreIncDec,
  ASTPostIncDec,
  ASTFnCall,
  ASTNumber,
  ASTByte,
  ASTStringConst,
  ASTTwitOp,
  ASTTernary,
  // CASTING EXTENSIONS
  ASTCast,
  // STATEMENTS
  ASTAuto,
  ASTExtern,
  ASTScalarVariable,
  ASTArrayVariable,
  ASTStringVariable,
  ASTGoto,
  ASTLabel,
  ASTReturn,
  ASTIf,
  ASTFor,
  ASTWhile,
  ASTRepeat,
  ASTLoopControl,
  ASTWordSelect,
  ASTWordCase,
  ASTStringSelect,
  ASTStringCase,
  ASTDefaultCase,
  ASTTwit,
  ASTInterruptControl,
  ASTStatementList,
  ASTNop,
  ASTExpressionStatement,
};
