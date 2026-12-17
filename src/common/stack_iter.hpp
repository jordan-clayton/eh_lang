#pragma once

#include <optional>
#include <vector>

template <typename T, typename C = std::vector<T>> class IterStack {

  C m_data;

  // I'm not sure if this is correct or idiomatic,
  // but count-constructors do not make sense to me.
  IterStack(size_t capacity) : m_data{} { m_data.reserve(capacity); }

public:
  IterStack() : m_data{} {}
  IterStack<T, C> with_capacity(size_t capacity) { return IterStack(capacity); }
  auto top() & -> T & { return m_data.back(); }
  auto top() const & -> const T & { return m_data.back(); }
  auto empty() -> bool { return m_data.empty(); }
  auto size() -> const size_t { return m_data.size(); }
  auto begin() const { return m_data.crbegin(); }
  auto end() const { return m_data.crend(); }

  void push(T t) { m_data.push_back(std::move(t)); }
  // Popping -returns- the popped item instead of just popping off the backing
  // collection.
  auto pop() -> std::optional<T> {
    if (m_data.empty()) {
      return std::nullopt;
    }

    T t = std::move(m_data.back());
    m_data.pop_back();
    return t;
  }
};
