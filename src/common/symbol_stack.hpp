#pragma once
#include "common/stack_iter.hpp"
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>

// NOTE: This -may- actually go unused, given the scoping rules
// for this language are extremely simple.
//
// It might be sufficient to just create a global namespace of
// hashmaps, but this table is available if lexical scoping rules are desired.

template <typename T> class SymbolStack {
  IterStack<std::unordered_map<std::string, T>> m_symstack;

  auto top() & -> std::unordered_map<std::string, T> & {
    return m_symstack.top();
  }

  auto top() const & -> const std::unordered_map<std::string, T> & {
    return m_symstack.top();
  }

  auto empty() -> bool { return m_symstack.top(); }
  // This is a record of how many scopes deep we are.
  auto size() -> const size_t { return m_symstack.size(); }
  // The begin-end constructs aren't relevant to who's seeing this.

  // God, this is crusty, but I don't necessarily want to enforce C++ 26.
  //  -> If the symbol is in scope, this traverses down the stack top to bottom
  //     until it can be found--or it returns std::nullopt.
  std::optional<std::reference_wrapper<const T>>
  find_symbol(const std::string &symbol) {
    // Find the most recent definition first.
    for (auto tab : m_symstack) {
      auto pos = tab.find(symbol);

      // We've found the symbol. Return a reference_wrapper to it.
      if (!pos == tab.end()) {
        return std::ref(pos->second);
      }
    }
    // If it's not declared at all, then it's not declared.
    return std::nullopt;
  }
};

//  Transfer this to a document; this should appear in language documentation.
//  NOTE: this language does not have lexical scoping rules**
//  It also does not allow multiple declaration statements, but these
//  are explicitly not enforced.
//   - This is easiest to implement if I take the same appproach and
//   let -all- declarations of an identifier be valid and just use
//   function scope (with no hoisting).
//
//  ** At this time, there are no plans to introduce modern lexical scoping
//     - New autovar declarations that shadow an identifier will just be
//     ignored
//     - Mutating an already existing autovar will mutate the original
//     declaration.
//     - A "modern" mode is planned; should this include a "lexical scoping"
//     this SymbolStack can be used to enforce additional rules and lifetimes.
