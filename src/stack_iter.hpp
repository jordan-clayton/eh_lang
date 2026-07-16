#pragma once

#include <optional>
#include <vector>

template <typename T, typename C = std::vector<T>> class IterStack {

  C m_data;

  void push(T t) { m_data.push_back(std::move(t)); }
  // Popping -returns- the popped item instead of just popping off the backing
  // collection.
  auto pop() -> std::optional<T> {
    if (m_data.empty()) {
      return std::nullopt;
    }

    T t = std::move(m_data.back());
    m_data.pop();
    return t;
  }

  auto top() & -> T & { return m_data.back(); }
  auto top() const & -> const T & { return m_data.back(); }
  auto empty() -> bool { return m_data.empty(); }
  auto size() -> const size_t { return m_data.size(); }
  auto begin() const { return m_data.crbegin(); }
  auto end() const { return m_data.crend(); }
};
