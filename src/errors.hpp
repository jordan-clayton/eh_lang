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

// We have Rust at home <3
// ** This can also be used to escape walking the tree.
template <typename T, typename E> class Result {
  std::variant<T, E> m_result;

  Result(T t) : m_result{t} {}
  Result(E e) : m_result{e} {}

public:
  Result() = delete;
  static Result Ok(T t) { return Result(t); }
  static Result Err(E e) { return Result(e); }
  bool is_ok() { return std::holds_alternative<T>(m_result); }
  bool is_err() { return std::holds_alternative<E>(m_result); }

  // These throw exceptions/crash if m_result isn't the correct type.
  // i.e. check before unwrapping.
  // Unwrapping consumes the result.
  T unwrap() & = delete;
  T unwrap() && { return std::move(std::get<T>(m_result)); }
  E err() & = delete;
  E err() && { return std::move(std::get<E>(m_result)); }

  // These will not throw and instead return nullptr.
  // These also do not consume the result.
  T *try_unwrap() { return std::get_if<T>(m_result); }
  E *try_err() { return std::get_if<E>(m_result); }
};

// TODO: look at moving SourceLocation out into common
// so that debug-specific stuff doesn't get pulled in here or in ast.
namespace errors {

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

enum class CompilerError {
  Syntax,
  NotFound,
  IllegalAssignment,
  IllegalLvalue,
};

// It may be too much to add the file-path in here.
// ** similarly location data
// ** consider a product type that holds both EhError and
//    the file path itself.
class EhError {
  ErrorTag m_tag;
  std::variant<CompilerError, llvm::Error, std::error_code> m_error;
  std::string m_message;

public:
  EhError(CompilerError e)
      : m_tag{ErrorTag::Compiler}, m_error{e}, m_message{} {}

  // These consume error string messages.
  // --> if a location isn't provided, it's most likely the error's
  //     happened before anything done with the file.
  EhError(CompilerError e, std::string msg)
      : m_tag{ErrorTag::Compiler}, m_error{e}, m_message{std::move(msg)} {}

  // Llvm errors don't have a copy constructor
  // but they do have a move one.
  EhError(llvm::Error e)
      : m_tag{ErrorTag::Llvm}, m_error{std::move(e)}, m_message{} {}

  EhError(llvm::Error e, std::string msg)
      : m_tag{ErrorTag::Llvm}, m_error{std::move(e)},
        m_message{std::move(msg)} {}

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
  void dump_error(std::ostream &o_out) const;
  void dump_error(llvm::raw_ostream &ll_out) const;
};

// Lol, this is a terrible name.
// But it's a product type that holds both location and error data.
// ** The AST is somewhat agnostic to files--it just holds the
//    relative line and column.
//
// ** If that changes, then this product can take in the filename
// ** But it's a little easier to control what happens wrt. error propagation
//    by keeping things fairly separated.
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

  EhError error() && { return std::move(m_err); }
  EhError error() & = delete;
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
  // This consumes an error with location and the accompanying
  // filename.
  EhCompilationError(EhErrorLocated err, std::string file_name)
      : m_file{std::move(file_name)}, m_line{err.line()}, m_col{err.col()},
        m_err{std::move(err).error()} {}

  EhCompilationError(EhError err, std::string file_name)
      : m_file{std::move(file_name)}, m_line{0}, m_col{0},
        m_err{std::move(err)} {}

  auto line() const & -> const size_t & { return m_line; }
  auto col() const & -> const size_t & { return m_col; }
  auto file_name() const & -> const std::string & { return m_file; }
  // i.e. read/write errors.
  bool happened_out_of_file() const { return m_line == 0 && m_col == 0; }
  auto err() const & -> const EhError & { return m_err; }
};

// These may be able to be one function that branches on an enum.
// I don't really think they'll be all that different when it comes
// to the implementation.
// -- Or just call a unified static function and leave these two
//    as exposed callables.
void emit_warning(const std::string &file_name, size_t line, size_t col,
                  const std::string &message);

// TODO: add additional overloads to reduce the amount of
// in-code refactoring needed.

// EhCompilationError has location and file data within it.
// It will also recognize when an error is constructed without
// location data and dispatch to the proper function.
void emit_error(const EhCompilationError &err);
void emit_error(const std::string &file_name, size_t line, size_t col,
                const EhError &err);

void emit_error(const std::string &file_name, const EhError &err);

// I'm not sure if this will end up being called or not;
// most likely during parsing.
void emit_error(const std::string &file_name, size_t line, size_t col,
                const std::string &message);
void emit_error(llvm::Error err);
void emit_error(const std::string &message, llvm::Error err);
void emit_error(const char *message, llvm::Error err);

} // namespace errors
