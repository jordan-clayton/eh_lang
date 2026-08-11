#pragma once
#include <string>
#include <system_error>
#include <variant>

// NOTE: when moving to pch, try and remove all this.
// It's annoying to have to bring in so much for an llvm specific error.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/Support/Error.h>
#pragma GCC diagnostic pop

// TODO: look at moving SourceLocation out into common
// so that debug-specific stuff doesn't get pulled in here or in ast.
namespace errors {
// This forward declaration is in support of a transformation method on
// EhErrorLocated to produce EhCompilationError (composes it with file_name)
//
// The transformation method can be used at the call site, or the syntactical
// crustiness can be buried by just calling the
// EhCompilationError::from_located(...) factory method.
class EhCompilationError;

enum class ErrorTag {
  // This tag is for all "error_code"-able errors.
  // **map errno values into std::error code with the constructor:
  // std::error_code(errno, std::generic_category());
  System,
  // This is for llvm specific errors.
  Llvm,
  // This tag is for compiler-specific codes that may end up colliding
  // with the system ones.
  Compiler,
};

// TODO: add to this as necessary
enum class CompilerError {
  Syntax,
  MissingIdentifier,
  IllegalAssignment,
  IllegalLvalue,
  Unspecified
};

// A basic error class for holding relevant information for emission to stderr.
class EhError {
  ErrorTag m_tag;
  std::variant<CompilerError, llvm::Error, std::error_code> m_error;
  std::string m_message;

public:
  EhError(CompilerError e)
      : m_tag{ErrorTag::Compiler}, m_error{e}, m_message{} {}

  // Overloads with string messages consume them.
  EhError(CompilerError e, std::string msg)
      : m_tag{ErrorTag::Compiler}, m_error{e}, m_message{std::move(msg)} {}

  // Llvm errors don't have a copy constructor
  // but they do have a move one.
  EhError(llvm::Error e)
      : m_tag{ErrorTag::Llvm}, m_error{std::move(e)}, m_message{} {}

  EhError(llvm::Error e, std::string msg)
      : m_tag{ErrorTag::Llvm}, m_error{std::move(e)}, m_message{
                                                          std::move(msg)} {}

  EhError(std::error_code e)
      : m_tag{ErrorTag::System}, m_error{e}, m_message{} {}

  EhError(std::error_code e, std::string msg)
      : m_tag{ErrorTag::System}, m_error{e}, m_message{std::move(msg)} {}

  // It's easier to just take -in- the ostream and print out accordingly
  // than it is to unpack the variant into its type.
  //
  // ** std::ostream may not actually end up being implemented in favour of
  // llvm's raw_ostream for all
  // ** if that's the case, remove the method overload.
  // NOTE: These methods are both TODO.
  void dump_error(std::ostream &o_out);
  void dump_error(llvm::raw_ostream &ll_out);
};

// Lol, this is a terrible name.
// But it's a product type that holds both location and error data.
// ** The AST is somewhat agnostic to files--it just holds the
//    relative line and column.
//
// ** If that changes, then this product can take in the filename
// ** But it's a little easier to control what happens wrt. error propagation
//    by keeping things fairly separated.
//
// ** Consider making it a struct instead if its only use is
//    as a DTO (e.g. codegen return type, to be composed into
//    EhCompilationError by the driver)
class EhErrorLocated {
  EhError m_err;
  // TODO: swap to source location struct if it gets moved to common.
  size_t m_line{};
  size_t m_col{};

public:
  EhErrorLocated() = delete;
  EhErrorLocated(EhError err, size_t line, size_t col)
      : m_err{std::move(err)}, m_line{line}, m_col{col} {}

  // It is expected that these are only going
  // to be called when unpacking this product
  // to create a CompilationError in the pipeline.
  // If that changes, refactor and add additional get/set.
  size_t line() { return m_line; }
  size_t col() { return m_col; }

  // Consider using DI and instead take in a file_path here
  // and return an EhCompilationError
  EhError error() && { return std::move(m_err); }
  EhError error() & = delete;
  EhCompilationError to_compilation_error(std::string file_name) &&;
  EhCompilationError to_compilation_error(std::string file_name) & = delete;
};

// ** Product type that holds EhError, location, and
// filename.
//
// This is intended to be produced by driver classes if
// any of their computation ends up resulting in an error.
// ** It is expected that their internal error member gets
//    returned as part of the computation.
//
// ** If line and column are zero, it's assumed that
//    the error happened outside of actual file processing.
class EhCompilationError {
  std::string m_file;
  size_t m_line{};
  size_t m_col{};
  EhError m_err;

public:
  EhCompilationError() = delete;

  // This is fine, but fragile
  // Prefer the factory method that injects the filename into an
  // EhErrorLocated instance.
  //
  // (Or directly transform the error at the call site with
  // to_compilation_error)
  EhCompilationError(EhErrorLocated err, std::string file_name)
      : m_file{std::move(file_name)}, m_line{err.line()}, m_col{err.col()},
        m_err{std::move(err).error()} {}

  EhCompilationError(EhError err, std::string file_name)
      : m_file{std::move(file_name)}, m_line{0}, m_col{0}, m_err{std::move(
                                                               err)} {}

  EhCompilationError(EhError err, size_t line, size_t col,
                     std::string file_name)
      : m_file{std::move(file_name)}, m_line{line}, m_col{col}, m_err{std::move(
                                                                    err)} {}

  static EhCompilationError from_located(EhErrorLocated err,
                                         std::string file_name) {
    return std::move(err).to_compilation_error(std::move(file_name));
  }

  // ** Emitting the error has consume the error itself.
  // ** Line, col, and file_name all have a valid
  //    null representation (0/empty string), so the memory
  //    should be fine to move.
  auto line() const & -> const size_t & { return m_line; }
  auto line() && -> size_t && { return std::move(m_line); }
  auto col() const & -> const size_t & { return m_col; }
  auto col() && -> size_t && { return std::move(m_col); }
  auto file_name() const & -> const std::string & { return m_file; }
  auto file_name() && -> std::string && { return std::move(m_file); }

  EhError err() & = delete;
  EhError err() && { return std::move(m_err); }

  // i.e. read/write errors.
  // ** The truth of this method hinges on it being called before being
  //    consumed.
  // i.e., don't call this method on the object after it's been consumed.
  // ** Yes, this is bad class design. No, I don't really care.
  bool happened_out_of_file() const { return m_line == 0 && m_col == 0; }
};

// If small string copying ever becomes a bottleneck, swap these
// file_name parameters from const-ref to std::string and move the
// string into the call at the call site.
// ** Error objects have to be consumed when they're emitted to the
//    error console--after which point, they no longer need to exist
//    and so they don't
//    (the program is also expected to crash on an error, so it's moot).

// These may be able to be one function that branches on an enum.
// I don't really think they'll be all that different when it comes
// to the implementation.
// -- Or just call a unified static function and leave these two
//    as exposed callables.
void emit_warning(const std::string &file_name, size_t line, size_t col,
                  const std::string &message);
void emit_warning(const std::string &file_name, const std::string &message);

// TODO: add additional overloads to reduce the amount of
// in-code refactoring needed.

// EhCompilationError has location and file data within it.
// It will also recognize when an error is constructed without
// location data and dispatch to the proper function.
// NOTE: these have to consume the error
void emit_error(EhCompilationError err);
void emit_error(const std::string &file_name, size_t line, size_t col,
                EhError err);

void emit_error(const std::string &file_name, EhError err);

// I'm not sure if this will end up being called or not;
// most likely during parsing.
void emit_error(const std::string &file_name, size_t line, size_t col,
                const std::string &message);
void emit_error(llvm::Error err);
void emit_error(const std::string &message, llvm::Error err);
void emit_error(const char *message, llvm::Error err);

std::error_code ec_from_errno();

} // namespace errors
