#pragma once
// NOTE: at this time it is undecided whether to just use a namespace
// of hashmaps, or to use a proper symbol-stack.
// This language is simple enough that a namespace is the better choice.
// (less so if lexical scoping ever appears as a feature).

#include <string>
#include <unordered_map>

namespace tables {
enum class StorageKind { Value, WordPointer, BytePointer };

template <typename T>
inline std::unordered_map<std::string, T> named_auto_values{};

template <typename T> inline std::unordered_map<std::string, T> named_extern{};

template <typename F>
inline std::unordered_map<std::string, F> named_functions{};

// For keeping track of what type is what (value/pointer).
// So that pointer-arithmetic can be done for Array derferencing.
// For the moment these are concrete on the enum, since making this generic
// would be silly.
inline std::unordered_map<std::string, StorageKind> auto_storage_kind{};
inline std::unordered_map<std::string, StorageKind> extern_storage_kind{};
} // namespace tables
