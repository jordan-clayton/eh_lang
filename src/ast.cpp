#include "ast.hpp"
#include "ops.hpp"
#include <iostream>

// This is probably going to look gnarly. Fix accordingly.
void print_branch_chars(size_t depth, std::ostream &out) {
  auto max = (depth > 0) ? depth - 1 : depth;
  for (size_t i = 0; i < max; ++i) {
    // This is 2 spaces and is intentional--tabs can render weirdly.
    out << "  ";
  }

  if (depth == 0) {
    return;
  }

  out << "|-->";
}

static inline void print_location(SourceLocation *loc, std::ostream &out) {
  out << "Line: " << loc->line << " Col: " << loc->col << '\n';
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
void ASTFnDefn::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTFnDefn: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
  print_branch_chars(depth, out);
  out << "block: " << '\n';
  m_block->print_node(depth + 1, out);
}
void ASTFnDefn::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTGlobalIdentifier::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTGlobalIdentifier: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
}

void ASTGlobalIdentifier::print_node(size_t depth) {
  print_node(depth, std::cout);
}

void ASTGlobalNumber::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTGlobalNumber: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
  print_branch_chars(depth, out);
  out << "init_val: " << '\n';
  m_initial_value->print_node(depth + 1, out);
}

void ASTGlobalNumber::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTGlobalArray::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTGlobalArray: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
  print_branch_chars(depth, out);
  out << "size: " << m_size << '\n';
  print_branch_chars(depth, out);
  out << "init_list : " << '\n';
  for (auto &val : m_initial_values) {
    val->print_node(depth + 1, out);
  }
}
void ASTGlobalArray::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTGlobalString::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTGlobalString: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
  print_branch_chars(depth, out);
  out << "size: " << m_size << '\n';
  print_branch_chars(depth, out);
  out << "init_string: " << '\n';
  print_branch_chars(depth + 1, out);
  out << m_initial_string << '\n';
}

void ASTGlobalString::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTCast::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTCast: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "Type: " << ((m_type == CastType::Pointer) ? "Pointer" : "Word")
      << '\n';
  print_branch_chars(depth, out);
  out << "Expr: " << '\n';
  // This should -never- be null; expect this to be trapped in parsing
  // if someone tries to write an empty cast.
  m_expr->print_node(depth + 1, out);
}
void ASTCast::print_node(size_t depth) { print_node(depth, std::cout); }

/* This is always a leaf node. */
void ASTVariableExpr::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTVariableExpr: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
}

void ASTVariableExpr::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTExprList::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTExprList: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "Exprs: " << '\n';
  for (auto &val : m_exprs) {
    val->print_node(depth + 1, out);
  }
}

void ASTExprList::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTBinop::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTBinop: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "Op: " << to_string(m_op) << '\n';

  print_branch_chars(depth, out);
  out << "LHS: " << '\n';
  m_lhs->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "RHS: " << '\n';
  m_rhs->print_node(depth + 1, out);
}

void ASTBinop::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTUnaryop::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTUnaryop: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "Op: " << to_string(m_op) << '\n';
  print_branch_chars(depth, out);
  out << "Expr: " << '\n';
  m_expr->print_node(depth + 1, out);
}
void ASTUnaryop::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTWordDeref::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTWordDeref: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "LHS: " << '\n';
  m_lhs->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "RHS: " << '\n';
  m_rhs->print_node(depth + 1, out);
}

void ASTWordDeref::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTStringDeref::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTStringDeref: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "LHS: " << '\n';
  m_lhs->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "RHS: " << '\n';
  m_rhs->print_node(depth + 1, out);
}

void ASTStringDeref::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTPreIncDec::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTPreIncDec: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "op : "
      << (m_inc_type == IncrementType::Increment ? "Increment" : "Decrement")
      << '\n';
  print_branch_chars(depth, out);
  out << "var: " << '\n';
  m_variable->print_node(depth + 1, out);
}

void ASTPreIncDec::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTPostIncDec::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTPostIncDec: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "op : "
      << (m_inc_type == IncrementType::Increment ? "Increment" : "Decrement")
      << '\n';

  print_branch_chars(depth, out);
  out << "var: " << '\n';
  m_variable->print_node(depth + 1, out);
}

void ASTPostIncDec::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTFnCall::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTFnCall" << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "lvalue: " << '\n';
  m_lvalue->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "args: " << '\n';
  for (auto &arg : m_args) {
    arg->print_node(depth + 1, out);
  }
}

void ASTFnCall::print_node(size_t depth) { print_node(depth, std::cout); }

// Since arithmetic is all signed,
// this should print out signed arithmetic.
void ASTNumber::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTNumber: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "val: " << static_cast<std::ptrdiff_t>(m_val) << '\n';
}

void ASTNumber::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTByte::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTByte: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "byte_val: " << m_byte << '\n';
}

void ASTByte::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTStringConst::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTStringConst: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "str: " << m_value << '\n';
}

void ASTStringConst::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTTwitOp::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTTwitOp: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "constraint: " << '\n';
  m_constraint->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "identifier: " << '\n';
  m_identifier->print_node(depth + 1, out);
}
void ASTTwitOp::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTTernary::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTTernary: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "cond: " << '\n';
  m_test->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "then: " << '\n';
  m_then->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "else: " << '\n';
  m_else->print_node(depth + 1, out);
}

void ASTTernary::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTAuto::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTAuto: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "names: " << m_names.size() << '\n';
  for (auto &name : m_names) {
    name->print_node(depth + 1, out);
  }
}

void ASTAuto::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTExtern::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTExtern: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  // NOTE: ASTExtern right now is just a list of string-lookup id's
  // That is effectively all they need to really be,
  // and I don't know whether globbing on an additional inheritance
  // abstraction is particularly useful.
  print_branch_chars(depth, out);
  out << "names: " << '\n';
  for (auto &name : m_names) {
    print_branch_chars(depth + 1, out);
    out << name << '\n';
  }
}

void ASTExtern::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTScalarVariable::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTScalarVariable: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
}

void ASTScalarVariable::print_node(size_t depth) {
  print_node(depth, std::cout);
}

void ASTArrayVariable::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTArrayVariable: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
  print_branch_chars(depth, out);
  out << "size: " << m_size << '\n';
}

void ASTArrayVariable::print_node(size_t depth) {
  print_node(depth, std::cout);
}

void ASTStringVariable::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTStringVariable: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
  print_branch_chars(depth, out);
  out << "size: " << m_size << '\n';
}

void ASTStringVariable::print_node(size_t depth) {
  print_node(depth, std::cout);
}

void ASTGoto::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTGoto: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "label: " << m_label << '\n';
}

void ASTGoto::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTLabel::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTLabel: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
  print_branch_chars(depth, out);
  out << "name: " << m_name << '\n';
  print_branch_chars(depth, out);
  out << "block: " << '\n';
  m_block->print_node(depth + 1, out);
}

void ASTLabel::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTReturn::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTReturn: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "retval: " << '\n';
  if (m_retval) {
    m_retval->print_node(depth, out);
  } else {
    print_branch_chars(depth + 1, out);
    out << "NULL" << '\n';
  }
}

void ASTReturn::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTIf::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTIf: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "cond: " << '\n';
  m_cond->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "then: " << '\n';
  m_then->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "else: " << '\n';
  if (m_else)
    m_else->print_node(depth + 1, out);
  else {
    print_branch_chars(depth + 1, out);
    out << "NULL" << '\n';
  }
}

void ASTIf::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTFor::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTFor: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "init: " << '\n';
  if (m_start) {
    m_start->print_node(depth + 1, out);
  } else {
    print_branch_chars(depth + 1, out);
    out << "NULL" << '\n';
  }

  print_branch_chars(depth, out);
  out << "end: " << '\n';
  m_test->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "step: " << '\n';
  if (m_step) {
    m_start->print_node(depth + 1, out);
  } else {
    print_branch_chars(depth + 1, out);
    out << "NULL" << '\n';
  }

  print_branch_chars(depth, out);
  out << "body: " << '\n';
  m_body->print_node(depth + 1, out);
}

void ASTFor::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTWhile::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTWhile: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "cond: " << '\n';
  m_cond->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "body: " << '\n';
  m_body->print_node(depth + 1, out);
}

void ASTWhile::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTRepeat::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTRepeat: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "body: " << '\n';
  m_body->print_node(depth + 1, out);
}

void ASTRepeat::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTLoopControl::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTLoopControl: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "control: " << (m_control == LoopControl::Break ? "Break" : "Continue")
      << '\n';
}

void ASTLoopControl::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTWordSelect::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTWordSelect: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "select: " << '\n';
  m_select->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "cases: " << '\n';
  for (auto &c : m_cases) {
    c->print_node(depth + 1, out);
  }
}

void ASTWordSelect::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTWordCase::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTWordCase: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "holds_default: " << m_holds_default << '\n';

  print_branch_chars(depth, out);
  out << "cmps: " << '\n';
  for (auto &cmp : m_cmps) {
    print_branch_chars(depth + 1, out);
    out << "LHS: " << '\n';
    cmp.first->print_node(depth + 1, out);

    print_branch_chars(depth + 1, out);
    out << "RHS: " << '\n';
    cmp.second->print_node(depth + 1, out);
  }

  print_branch_chars(depth, out);
  out << "body: " << '\n';
  m_block->print_node(depth + 1, out);
}

void ASTWordCase::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTStringSelect::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTStringSelect: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "select: " << '\n';
  m_select->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "cases: " << '\n';
  for (auto &c : m_cases) {
    c->print_node(depth + 1, out);
  }
}
void ASTStringSelect::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTStringCase::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTStringCase: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "holds_default: " << m_holds_default << '\n';

  print_branch_chars(depth, out);
  out << "cmps: " << '\n';
  for (auto &cmp : m_cmps) {
    cmp->print_node(depth + 1, out);
  }

  print_branch_chars(depth, out);
  out << "body: " << '\n';
  m_block->print_node(depth + 1, out);
}

void ASTStringCase::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTDefaultCase::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTDefaultCase: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "body: " << '\n';
  m_block->print_node(depth + 1, out);
}

void ASTDefaultCase::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTTwit::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTTwit: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "template: " << '\n';
  m_asm_template->print_node(depth + 1, out);

  print_branch_chars(depth, out);
  out << "out_ops: " << '\n';
  for (auto &op : m_out_ops) {
    op->print_node(depth + 1, out);
  }

  print_branch_chars(depth, out);
  out << "in_ops: " << '\n';
  for (auto &op : m_in_ops) {
    op->print_node(depth + 1, out);
  }

  print_branch_chars(depth, out);
  out << "clob_regs: " << '\n';
  for (auto &reg : m_clob_regs) {
    reg->print_node(depth + 1, out);
  }
}

void ASTTwit::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTInterruptControl::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTInterruptControl: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "delta: " << (m_delta == InterruptDelta::Enable ? "Enable" : "Disable")
      << '\n';
}

void ASTInterruptControl::print_node(size_t depth) {
  print_node(depth, std::cout);
}

void ASTStatementList::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTStatementList: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "statements: " << m_statements.size() << '\n';
  for (auto &stmt : m_statements) {
    stmt->print_node(depth + 1, out);
  }
}

void ASTStatementList::print_node(size_t depth) {
  print_node(depth, std::cout);
}

void ASTNop::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTNop" << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);
}

void ASTNop::print_node(size_t depth) { print_node(depth, std::cout); }

void ASTExpressionStatement::print_node(size_t depth, std::ostream &out) {
  print_branch_chars(depth, out);
  out << "ASTExpressionStatement: " << '\n';
  print_branch_chars(depth, out);
  print_location(get_location(), out);

  print_branch_chars(depth, out);
  out << "expr: " << '\n';
  m_expr->print_node(depth + 1, out);
}

void ASTExpressionStatement::print_node(size_t depth) {
  print_node(depth, std::cout);
}
