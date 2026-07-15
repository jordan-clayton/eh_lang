#include "driver.hpp"
// If it can at-all be avoided to avoid the lexer, this should.
// If not, then, well, womp. Bison/Flex is circular-dependency mecca.
#include "parser.hpp"

#define FILE_ERROR -128

// Generated Flex types.
extern FILE *yyin;
extern int yy_flex_debug;
extern int yylex_init(void *lexer);
extern int yylex_destroy(void *lexer);
extern void yyset_in(FILE *in, void *lexer);

bool ParserDriver::parse() {
  // Open up the input file and set up the scanner.
  // Sets m_scanner_res if there's a nonzero exit code.
  scan_begin();
  // If scanner initialization fails, then just
  // bail out early.
  if (m_scanner_res) {
    return false;
  }

  m_location.initialize(m_file_path);
  yy::parser parser(m_lexer, m_location, *this);
  // NOTE: this stub code -will not work- until the lexing and parsing
  // has been fully swapped over to the C++ api.
  parser.set_debug_level(m_trace_parsing);
  // Upon successfully parsing, the AST will exist within
  // this class instance.
  m_result_code = parser.parse();
  scan_end();
  return m_parse_res == 0 && m_scanner_res == 0;
}

void ParserDriver::scan_begin() {
  yy_flex_debug = m_trace_scanning;
  yylex_init(&m_lexer);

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

  yyset_in(file, &m_lexer);
}

void ParserDriver::scan_end() {
  m_scanner_res = yylex_destroy(m_lexer);

  if (m_scanner_res) {
    std::perror("Failed to deconstruct lexer.");
  }

  // TODO: clobbering isn't ideal
  // --If this ends up being a genuine issue, consider a message queue.
  m_scanner_res = std::fclose(yyin);
  if (m_scanner_res) {

    std::string err_str{"Failed to open file:"};
    err_str += m_file_path.string() + "\n";
    std::perror(err_str.c_str());
  }
}
