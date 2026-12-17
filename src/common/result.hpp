#pragma once
#include <cassert>
#include <variant>

// We have Rust at home <3
//
// ** If it becomes desirable/necessary to implement additional
//    transformation methods on this class, do so.
//    (But really don't, since it'll be
//     a syntactical nightmare to spell out -any- sort of functional
//     style transformations)
//
// ** It's a lot more difficult to get pattern matching here,
//    so just check and unwrap appropriately.
template <typename T, typename E> class Result {
  std::variant<T, E> m_result;

  // See below: move semantics by default; the result takes ownership
  Result(T t) : m_result{std::move(t)} {}
  Result(E e) : m_result{std::move(e)} {}

public:
  Result() = delete;
  // These have to take in the objects and consume them
  // to avoid accidental copy construction.
  // ** The Result monad takes ownership of its data anyway, so
  //    this has implicit move semantics.
  static Result Ok(T t) { return Result(std::move(t)); }
  static Result Err(E e) { return Result(std::move(e)); }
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

template <typename E> class Result<void, E> {
  std::variant<std::monostate, E> m_result;
  Result(E e) : m_result{std::move(e)} {}
  Result(std::monostate) : m_result{} {}

public:
  Result() = delete;
  // These have to take in the objects and consume them
  // to avoid accidental copy construction.
  // ** The Result monad takes ownership of its data anyway, so
  //    this has implicit move semantics.
  static Result Ok() { return Result(std::monostate{}); }
  static Result Err(E e) { return Result(std::move(e)); }
  bool is_ok() { return m_result.index() == 0; }
  bool is_err() { return std::holds_alternative<E>(m_result); }

  // These throw exceptions/crash if m_result isn't the correct type.
  // i.e. check before unwrapping.
  // Unwrapping consumes the result.
  void unwrap() & = delete;
  // This could be handled better, but I'm not keen on exceptions.
  void unwrap() && { assert(is_ok() && "Unwrapped an error."); }
  E err() & = delete;
  E err() && { return std::move(std::get<E>(m_result)); }

  // These will not throw and instead return nullptr.
  // These also do not consume the result.
  //
  // This kinda breaks the interface a little bit.
  void *try_unwrap() { return nullptr; }
  E *try_err() { return std::get_if<E>(m_result); }
};

template <typename T> class Result<T, void> {
  std::variant<T, std::monostate> m_result;
  Result(T t) : m_result{std::move(t)} {}
  Result(std::monostate) : m_result{} {}

public:
  Result() = delete;
  // These have to take in the objects and consume them
  // to avoid accidental copy construction.
  // ** The Result monad takes ownership of its data anyway, so
  //    this has implicit move semantics.
  static Result Ok(T t) { return Result(std::move(t)); }
  static Result Err() { return Result(std::monostate{}); }
  bool is_ok() { return std::holds_alternative<T>(m_result); }
  bool is_err() { return m_result.index() == 1; }

  // These throw exceptions/crash if m_result isn't the correct type.
  // i.e. check before unwrapping.
  // Unwrapping consumes the result.
  void unwrap() & = delete;
  T unwrap() && { return std::move(std::get<T>(m_result)); }
  void err() & = delete;
  void err() && { assert(is_err() && "Unwrapped err when was ok."); }

  // These will not throw and instead return nullptr.
  // These also do not consume the result.
  //
  // This kinda breaks the interface a little bit.
  T *try_unwrap() { return std::get_if<T>(m_result); }
  void *try_err() { return nullptr; }
};
