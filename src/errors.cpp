#include "errors.hpp"
#include <cassert>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/Support/WithColor.h>
#pragma GCC diagnostic pop

using namespace llvm;

namespace errors {

void EhError::dump_error(std::ostream &o_out) const {
  assert(false && "TODO: implement dump error.");
}
void EhError::dump_error(raw_ostream &ll_out) const {
  assert(false && "TODO: implement raw_ostream dump error.");
}

void emit_warning(const std::string &file_name, size_t line, size_t col,
                  const std::string &message) {
  auto with = WithColor(errs(), raw_ostream::YELLOW, true);

  with << file_name << ":" << line << ":" << col << " warning: ";
  errs() << message << '\n';
}

void emit_error(const EhCompilationError &err) {
  if (err.happened_out_of_file()) {
    emit_error(err.file_name(), err.err());
    return;
  }

  emit_error(err.file_name(), err.line(), err.col(), err.err());
}

void emit_error(const std::string &file_name, size_t line, size_t col,
                const EhError &err) {

  auto with = WithColor(errs(), raw_ostream::RED, true);
  with << file_name << ":" << line << ":" << col << " error: ";
  // Double-check that this is the correct overload.
  err.dump_error(errs());
}

void emit_error(const std::string &file_name, const EhError &err) {

  auto with = WithColor(errs(), raw_ostream::RED, true);
  with << file_name << " error: ";
  // Double-check that this is the correct overload.
  err.dump_error(errs());
}

// It is anticipated that this method will be the one that gets called
// during parsing problems.
// If not, and this can get removed, then do so.
void emit_error(const std::string &file_name, size_t line, size_t col,
                const std::string &message) {

  auto with = WithColor(errs(), raw_ostream::RED, true);
  with << file_name << ":" << line << ":" << col << " error: ";
  errs() << message << '\n';
}

void emit_error(Error err) {
  auto with = WithColor(errs(), raw_ostream::RED, true);
  with << " error: ";
  errs() << err << '\n';
}

void emit_error(const std::string &message, llvm::Error err) {
  auto with = WithColor(errs(), raw_ostream::RED, true);
  with << " error: ";
  errs() << message << err << '\n';
}

void emit_error(const char *message, llvm::Error err) {
  auto with = WithColor(errs(), raw_ostream::RED, true);
  with << " error: ";
  errs() << message << err << '\n';
}
} // namespace errors
