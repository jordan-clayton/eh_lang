#include "ast.hpp"
#include "ops.hpp"
#include <iostream>

// This is probably going to look gnarly. Fix accordingly.
void print_branch_chars(size_t depth) {
  auto max = (depth > 0) ? depth - 1 : depth;
  for (size_t i = 0; i < max; ++i) {
    // This is 2 spaces and is intentional--tabs can render weirdly.
    std::cout << "  ";
  }

  if (depth == 0) {
    return;
  }

  std::cout << "|-->";
}

// TODO: printing.
// I can't quite remember if all of these are never nullptr.
// But expect a segfault or two at nodes I've forgotten
// until things are proper.
// ** For now, the nullptr segfaults are helpful for sussing out goof-ups in
//    parsing, so these will remain as they are.
//
// ** Some nullchecks -are- done (ASTTwit):
//  - these should probably be removed when fuzz-testing
//    the twit-ops parsing.
void ASTFnDefn::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTFnDefn: " << std::endl;
  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
  print_branch_chars(depth);
  std::cout << "block: " << std::endl;
  m_block->print_node(depth + 1);
}
void ASTGlobalIdentifier::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTGlobalIdentifier: " << std::endl;
  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
}
void ASTGlobalNumber::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTGlobalNumber: " << std::endl;
  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
  print_branch_chars(depth);
  std::cout << "init_val: " << std::endl;
  m_initial_value->print_node(depth + 1);
}
void ASTGlobalArray::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTGlobalArray: " << std::endl;
  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
  print_branch_chars(depth);
  std::cout << "size: " << m_size << std::endl;
  print_branch_chars(depth);
  std::cout << "init_list : " << std::endl;
  for (auto &val : m_initial_values) {
    val->print_node(depth + 1);
  }
}
void ASTGlobalString::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTGlobalString: " << std::endl;
  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
  print_branch_chars(depth);
  std::cout << "size: " << m_size << std::endl;
  print_branch_chars(depth);
  std::cout << "init_string: " << std::endl;
  m_initial_string->print_node(depth + 1);
}
/* This is always a leaf node. */
void ASTVariableExpr::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTVariableExpr: " << std::endl;
  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
}
void ASTExprList::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTExprList: " << std::endl;
  print_branch_chars(depth);
  std::cout << "Exprs: " << std::endl;
  for (auto &val : m_exprs) {
    val->print_node(depth + 1);
  }
}
void ASTBinop::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTBinop: " << std::endl;
  print_branch_chars(depth);
  std::cout << "Op: " << to_string(m_op) << std::endl;

  print_branch_chars(depth);
  std::cout << "LHS: " << std::endl;
  m_lhs->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "RHS: " << std::endl;
  m_rhs->print_node(depth + 1);
}
void ASTUnaryop::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTUnaryop: " << std::endl;
  print_branch_chars(depth);
  std::cout << "Op: " << to_string(m_op) << std::endl;
  print_branch_chars(depth);
  std::cout << "Expr: " << std::endl;
  m_expr->print_node(depth + 1);
}
void ASTWordDeref::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTWordDeref: " << std::endl;

  print_branch_chars(depth);
  std::cout << "LHS: " << std::endl;
  m_lhs->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "RHS: " << std::endl;
  m_rhs->print_node(depth + 1);
}
void ASTStringDeref::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTStringDeref: " << std::endl;

  print_branch_chars(depth);
  std::cout << "LHS: " << std::endl;
  m_lhs->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "RHS: " << std::endl;
  m_rhs->print_node(depth + 1);
}
void ASTPreIncDec::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTPreIncDec: " << std::endl;

  print_branch_chars(depth);
  std::cout << "op : "
            << (m_inc_type == IncrementType::Increment ? "Increment"
                                                       : "Decrement")
            << std::endl;
  print_branch_chars(depth);
  std::cout << "var: " << std::endl;
  m_variable->print_node(depth + 1);
}
void ASTPostIncDec::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTPostIncDec: " << std::endl;

  print_branch_chars(depth);
  std::cout << "op : "
            << (m_inc_type == IncrementType::Increment ? "Increment"
                                                       : "Decrement")
            << std::endl;

  print_branch_chars(depth);
  std::cout << "var: " << std::endl;
  m_variable->print_node(depth + 1);
}
void ASTFnCall::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTFnCall" << std::endl;

  print_branch_chars(depth);
  std::cout << "lvalue: " << std::endl;
  m_lvalue->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "args: " << std::endl;
  for (auto &arg : m_args) {
    arg->print_node(depth + 1);
  }
}

// Since arithmetic is all signed,
// this should print out signed arithmetic.
void ASTNumber::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTNumber: " << std::endl;
  print_branch_chars(depth);
  std::cout << "val: " << static_cast<std::ptrdiff_t>(m_val) << std::endl;
}
void ASTByte::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTByte: " << std::endl;
  print_branch_chars(depth);
  std::cout << "byte_val: " << m_byte << std::endl;
}
void ASTStringConst::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTStringConst: " << std::endl;

  print_branch_chars(depth);
  std::cout << "str: " << m_value << std::endl;
}
void ASTTwitOp::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTTwitOp: " << std::endl;

  print_branch_chars(depth);
  std::cout << "constraint: " << std::endl;
  m_constraint->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "identifier: " << std::endl;
  m_identifier->print_node(depth + 1);
}

void ASTTernary::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTTernary: " << std::endl;

  print_branch_chars(depth);
  std::cout << "cond: " << std::endl;
  m_test->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "then: " << std::endl;
  m_then->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "else: " << std::endl;
  m_else->print_node(depth + 1);
}
void ASTAuto::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTAuto: " << std::endl;

  print_branch_chars(depth);
  std::cout << "names: " << m_names.size() << std::endl;
  for (auto &name : m_names) {
    name->print_node(depth + 1);
  }
}
void ASTExtern::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTExtern: " << std::endl;
  // NOTE: ASTExtern right now is just a list of string-lookup id's
  // That is effectively all they need to really be,
  // and I don't know whether globbing on an additional inheritance abstraction
  // is particularly useful.
  print_branch_chars(depth);
  std::cout << "names: " << std::endl;
  for (auto &name : m_names) {
    print_branch_chars(depth + 1);
    std::cout << name << std::endl;
  }
}
void ASTScalarVariable::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTScalarVariable: " << std::endl;
  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
}
void ASTArrayVariable::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTArrayVariable: " << std::endl;

  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
  print_branch_chars(depth);
  std::cout << "size: " << m_size << std::endl;
}
void ASTStringVariable::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTStringVariable: " << std::endl;
  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
  print_branch_chars(depth);
  std::cout << "size: " << m_size << std::endl;
}
void ASTGoto::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTGoto: " << std::endl;

  print_branch_chars(depth);
  std::cout << "label: " << m_label << std::endl;
}
void ASTLabel::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTLabel: " << std::endl;
  print_branch_chars(depth);
  std::cout << "name: " << m_name << std::endl;
  print_branch_chars(depth);
  std::cout << "block: " << std::endl;
  m_block->print_node(depth + 1);
}
void ASTReturn::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTReturn: " << std::endl;

  print_branch_chars(depth);
  std::cout << "retval: " << std::endl;
  if (m_retval) {
    m_retval->print_node(depth);
  } else {
    print_branch_chars(depth + 1);
    std::cout << "NULL" << std::endl;
  }
}
void ASTIf::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTIf: " << std::endl;

  print_branch_chars(depth);
  std::cout << "cond: " << std::endl;
  m_cond->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "then: " << std::endl;
  m_then->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "else: " << std::endl;
  m_else->print_node(depth + 1);
}
void ASTFor::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTFor: " << std::endl;

  print_branch_chars(depth);
  std::cout << "init: " << std::endl;
  if (m_start) {
    m_start->print_node(depth + 1);
  } else {
    print_branch_chars(depth + 1);
    std::cout << "NULL" << std::endl;
  }

  print_branch_chars(depth);
  std::cout << "end: " << std::endl;
  m_test->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "step: " << std::endl;
  if (m_step) {
    m_start->print_node(depth + 1);
  } else {
    print_branch_chars(depth + 1);
    std::cout << "NULL" << std::endl;
  }

  print_branch_chars(depth);
  std::cout << "body: " << std::endl;
  m_body->print_node(depth + 1);
}
void ASTWhile::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTWhile: " << std::endl;

  print_branch_chars(depth);
  std::cout << "cond: " << std::endl;
  m_cond->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "body: " << std::endl;
  m_body->print_node(depth + 1);
}
void ASTRepeat::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTRepeat: " << std::endl;

  print_branch_chars(depth);
  std::cout << "body: " << std::endl;
  m_body->print_node(depth + 1);
}
void ASTLoopControl::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTLoopControl: " << std::endl;

  print_branch_chars(depth);
  std::cout << "control: "
            << (m_control == LoopControl::Break ? "Break" : "Continue")
            << std::endl;
}
void ASTWordSelect::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTWordSelect: " << std::endl;

  print_branch_chars(depth);
  std::cout << "select: " << std::endl;
  m_select->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "cases: " << std::endl;
  for (auto &c : m_cases) {
    c->print_node(depth + 1);
  }
}
void ASTWordCase::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTWordCase: " << std::endl;

  print_branch_chars(depth);
  std::cout << "holds_default: " << m_holds_default << std::endl;

  print_branch_chars(depth);
  std::cout << "cmps: " << std::endl;
  for (auto &cmp : m_cmps) {
    print_branch_chars(depth + 1);
    std::cout << "LHS: " << std::endl;
    cmp.first->print_node(depth + 1);

    print_branch_chars(depth + 1);
    std::cout << "RHS: " << std::endl;
    cmp.second->print_node(depth + 1);
  }

  print_branch_chars(depth);
  std::cout << "body: " << std::endl;
  m_block->print_node(depth + 1);
}
void ASTStringSelect::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTStringSelect: " << std::endl;

  print_branch_chars(depth);
  std::cout << "select: " << std::endl;
  m_select->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "cases: " << std::endl;
  for (auto &c : m_cases) {
    c->print_node(depth + 1);
  }
}
void ASTStringCase::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTStringCase: " << std::endl;

  print_branch_chars(depth);
  std::cout << "holds_default: " << m_holds_default << std::endl;

  print_branch_chars(depth);
  std::cout << "cmps: " << std::endl;
  for (auto &cmp : m_cmps) {
    cmp->print_node(depth + 1);
  }

  print_branch_chars(depth);
  std::cout << "body: " << std::endl;
  m_block->print_node(depth + 1);
}
void ASTDefaultCase::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTDefaultCase: " << std::endl;

  print_branch_chars(depth);
  std::cout << "body: " << std::endl;
  m_block->print_node(depth + 1);
}
void ASTTwit::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTTwit: " << std::endl;

  print_branch_chars(depth);
  std::cout << "template: " << std::endl;
  m_asm_template->print_node(depth + 1);

  print_branch_chars(depth);
  std::cout << "out_ops: " << std::endl;
  for (auto &op : m_out_ops) {
    op->print_node(depth + 1);
  }

  print_branch_chars(depth);
  std::cout << "in_ops: " << std::endl;
  for (auto &op : m_in_ops) {
    op->print_node(depth + 1);
  }

  print_branch_chars(depth);
  std::cout << "clob_regs: " << std::endl;
  for (auto &reg : m_clob_regs) {
    reg->print_node(depth + 1);
  }
}
void ASTInterruptControl::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTInterruptControl: " << std::endl;

  print_branch_chars(depth);
  std::cout << "delta: "
            << (m_delta == InterruptDelta::Enable ? "Enable" : "Disable")
            << std::endl;
}
void ASTStatementList::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTStatementList: " << std::endl;

  print_branch_chars(depth);
  std::cout << "statements: " << m_statements.size() << std::endl;
  for (auto &stmt : m_statements) {
    stmt->print_node(depth + 1);
  }
}
void ASTNop::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTNop" << std::endl;
}
void ASTExpressionStatement::print_node(size_t depth) {
  print_branch_chars(depth);
  std::cout << "ASTExpressionStatement: " << std::endl;

  print_branch_chars(depth);
  std::cout << "expr: " << std::endl;
  m_expr->print_node(depth + 1);
}
