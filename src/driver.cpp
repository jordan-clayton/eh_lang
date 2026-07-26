#include "driver.hpp"
#include "lexer.h"
#include "location.hh"
#include "parser.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/IR/Verifier.h>
#pragma GCC diagnostic pop

// This is highly unlikely to remain.
#define FILE_ERROR -128

using namespace llvm;

bool ParserDriver::parse() {
  // Open up the input file and set up the scanner.
  // Sets m_scanner_res if there's a nonzero exit code.
  scan_begin();
  // If scanner initialization fails, then just
  // bail out early.
  if (m_scanner_res && m_scanner_res != 0) {
    return false;
  }

  auto fp = m_file_path.string();
  m_location.initialize(&fp);
  yy::Parser parser(m_lexer, m_location, *this);
  // NOTE: this stub code -will not work- until the lexing and parsing
  // has been fully swapped over to the C++ api.
  parser.set_debug_level(m_trace_parsing);
  // Upon successfully parsing, the AST will exist within
  // this class instance.
  m_parse_res = parser.parse();
  scan_end();
  return m_parse_res == 0 && m_scanner_res == 0;
}

void ParserDriver::scan_begin() {
  yylex_init(&m_lexer);
  yyset_debug(m_trace_scanning, m_lexer);

  auto file = std::fopen(m_file_path.c_str(), "r");
  if (!file) {
    // TODO: clean up later.
    std::string err_str{"Failed to open file:"};
    err_str += m_file_path.string() + "\n";
    // Perror here so that errno doesn't get clobbered.
    std::perror(err_str.c_str());
    m_scanner_res = FILE_ERROR;
    return;
  }

  yyset_in(file, m_lexer);
}

void ParserDriver::scan_end() {
  FILE *fp = yyget_in(m_lexer);
  // TODO: clobbering isn't ideal
  // --If this ends up being a genuine issue, consider a message queue.
  m_scanner_res = std::fclose(fp);
  if (m_scanner_res != 0) {
    std::string err_str{"Failed to close file:"};
    err_str += m_file_path.string() + "\n";
    std::perror(err_str.c_str());
  }

  m_scanner_res = yylex_destroy(m_lexer);
  if (m_scanner_res && m_scanner_res != 0) {
    std::perror("Failed to deconstruct lexer.");
  }
}

bool LlvmIrDriver::generate_ir() {
  // Right now, there -are- no explicit error/warning codes implemented.
  // The codegen just crashes/fails with malformed programs and bugs.
  // --These are TODO, along with debug information.
  m_ast->codegen(m_llvm_ctx);
  // verifyModule returns -true- on a malformed module.
  return !verifyModule(m_llvm_ctx.mod(), &errs());
}
