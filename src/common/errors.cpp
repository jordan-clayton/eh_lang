#include "common/errors.hpp"
#include <cassert>
#include <cerrno>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/Support/WithColor.h>
#pragma GCC diagnostic pop

namespace errors {

static const char *compiler_error_reason(CompilerError err) {
  switch (err) {
  case CompilerError::Syntax:
    return "Syntax Error";
  case CompilerError::MissingIdentifier:
    return "Missing Identifier";
  case CompilerError::IllegalAssignment:
    return "Illegal Assignment Expression";
  case CompilerError::IllegalLvalue:
    return "Invalid Lvalue Reference";
  case CompilerError::InvalidAsm:
    return "Invalid Inline Assembly";
  case CompilerError::Unspecified:
    return "Unspecified:";
    // Hopefully this gets scrubbed out,
    // g++ control flow analysis doesn't seem to see that all members of the
    // enum have cases so this warns unnecessarily.
  default:
    assert(false && "Unreachable");
  }
}

EhCompilationError
EhErrorLocated::to_compilation_error(std::string file_name) && {
  return EhCompilationError(std::move(m_err), m_line, m_col,
                            std::move(file_name));
}

void EhError::dump_error(std::ostream &o_out) {
  switch (m_tag) {
  case ErrorTag::System: {
    auto ec = std::get<std::error_code>(std::move(m_error));
    o_out << ec.message();
    break;
  }
  case ErrorTag::Llvm: {
    auto ec = std::get<llvm::Error>(std::move(m_error));
    o_out << toString(std::move(ec));
    break;
  }
  case ErrorTag::Compiler: {
    // Enum class members are trivially copyable.
    // But the behavior shouldn't diverge from variant members who
    // are not trivially copyable (llvm::Error)
    auto ec = std::get<CompilerError>(std::move(m_error));
    o_out << std::string{compiler_error_reason(ec)};
    break;
  }
  }

  auto message = std::move(m_message);
  if (!message.empty()) {
    o_out << std::string{"Message: "} << message << std::string{'\n'};
  } else {
    o_out << std::string{'\n'};
  }
}

void EhError::dump_error(llvm::raw_ostream &ll_out) {
  switch (m_tag) {
  case ErrorTag::System: {
    auto ec = std::get<std::error_code>(std::move(m_error));
    ll_out << ec.message();
    break;
  }
  case ErrorTag::Llvm: {
    auto ec = std::get<llvm::Error>(std::move(m_error));
    ll_out << ec;
    break;
  }
  case ErrorTag::Compiler: {
    auto ec = std::get<CompilerError>(std::move(m_error));
    ll_out << compiler_error_reason(ec) << ".";
    break;
  }
  }
  auto message = std::move(m_message);
  if (!message.empty()) {
    ll_out << " Message: " << message << '\n';
  } else {
    ll_out << '\n';
  }
}

void emit_warning(const std::string &file_name, const std::string &message) {
  auto with = llvm::WithColor(llvm::errs(), llvm::raw_ostream::YELLOW, true);
  with << file_name << " warning: ";
  llvm::errs() << message << '\n';
}

void emit_warning(const std::string &file_name, size_t line, size_t col,
                  const std::string &message) {
  auto with = llvm::WithColor(llvm::errs(), llvm::raw_ostream::YELLOW, true);

  with << file_name << ":" << line << ":" << col << " warning: ";
  llvm::errs() << message << '\n';
}

void emit_error(EhCompilationError err) {
  if (err.happened_out_of_file()) {
    // This has to copy the file name even if it gets moved,
    // since emitting the error is going to have to consume the object
    // regardless.
    emit_error(std::move(err.file_name()), std::move(err).err());
    return;
  }

  emit_error(std::move(err.file_name()), std::move(err.line()),
             std::move(err.col()), std::move(err).err());
}

void emit_error(const std::string &file_name, size_t line, size_t col,
                EhError err) {

  auto with = llvm::WithColor(llvm::errs(), llvm::raw_ostream::RED, true);
  with << file_name << ":" << line << ":" << col << " error: ";
  // Double-check that this is the correct overload.
  err.dump_error(llvm::errs());
}

void emit_error(const std::string &file_name, EhError err) {

  auto with = llvm::WithColor(llvm::errs(), llvm::raw_ostream::RED, true);
  with << file_name << " error: ";
  // Double-check that this is the correct overload.
  err.dump_error(llvm::errs());
}

// It is anticipated that this method will be the one that gets called
// during parsing problems.
// If not, and this can get removed, then do so.
void emit_error(const std::string &file_name, size_t line, size_t col,
                const std::string &message) {

  auto with = llvm::WithColor(llvm::errs(), llvm::raw_ostream::RED, true);
  with << file_name << ":" << line << ":" << col << " error: ";
  llvm::errs() << message << '\n';
}

void emit_error(llvm::Error err) {
  auto with = llvm::WithColor(llvm::errs(), llvm::raw_ostream::RED, true);
  with << " error: ";
  llvm::errs() << err << '\n';
}

void emit_error(const std::string &message, llvm::Error err) {
  auto with = llvm::WithColor(llvm::errs(), llvm::raw_ostream::RED, true);
  with << " error: ";
  llvm::errs() << message << err << '\n';
}

void emit_error(const char *message, llvm::Error err) {
  auto with = llvm::WithColor(llvm::errs(), llvm::raw_ostream::RED, true);
  with << " error: ";
  llvm::errs() << message << err << '\n';
}

std::error_code ec_from_errno() {
  return std::make_error_code(static_cast<std::errc>(errno));
}
} // namespace errors
