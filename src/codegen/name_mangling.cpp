#include "codegen/name_mangling.hpp"
#include <algorithm>
#include <unordered_map>

namespace eh_mangle {

const char *nargs = "__EhNargs";
const char *arg = "__EhArg";
const char *equal = "__EhEqual";
const char *enable = "__EhEnable";
const char *disable = "__EhDisable";

// Per the current mangling scheme, "main" is going to end up looking like this
const char *main = "_Ehmain";
const char *nargs_name() { return nargs; }
const char *arg_name() { return arg; }
const char *equal_name() { return equal; }
const char *enable_name() { return enable; }
const char *disable_name() { return disable; }
const char *main_name() { return main; }

// For now, all stdlib identifiers are just going to be dundered.
static std::unordered_map<std::string, std::string> std_ids{
    // NOTE: these need to map with whatever exists in the C stdlib.
    {".equal", equal},
    {"putchar", "__Ehputchar"},
    {"getchar", "__Ehgetchar"},
    {"printf", "__Ehprintf"},
    {".nargs", nargs},
    {".arg", arg}
    // Any additional known \.Prefixed identifiers, e.g. ".TimeVec"
};

// I'm not quite sure if this function had much use other than in the lexer to
// avoid pre-casing identifiers. If that's the case, just remove this function.

// "In-stdlib => either in known std_ids,
// or it's got a dot prefix.
// ** if someone writes their own ".Function"
// it's going to be treated as though it were in the stdlib.
bool in_stdlib(const std::string &identifier) {
  if (std_ids.find(identifier) != std_ids.end())
    return true;

  // This is technically not necessarily true, but it's assumed to be since
  // Eh and Thoth both dot-prefixed any system/stdlib identifiers.
  if (identifier.size() > 1 && identifier[0] == '.') {
    return true;
  }

  return false;
}

bool strip_ffi_prefix(std::string &identifier) {
  // c_a is the smallest "no mangle" prefix.
  if (identifier.size() < 3) {
    return false;
  }

  if (identifier[0] == 'c' && identifier[1] == '_') {
    // Delete the first two characters.
    identifier.erase(0, 2);
    return true;
  }

  return false;
}

// i.e. look it up in the map.
bool swap_if_stdlib(std::string &identifier) {
  auto it = std_ids.find(identifier);
  if (it != std_ids.end()) {
    identifier = it->second;
    return true;
  }
  return false;
}

// Dot prefixed identifiers need an additional underscore in-front.
bool swap_dot_prefix(std::string &identifier) {
  // .A is the smallest Thoth/Eh stdlib prefix.
  if (identifier.size() < 2) {
    return false;
  }
  if (identifier[0] == '.') {
    identifier.erase(0, 1);
    identifier = "__Eh" + identifier;
    return true;
  }

  return false;
}

void mangle_name(std::string &identifier) {

  // First, make the identifier lowercase;
  // all eh identifiers are case-insensitive.
  std::transform(identifier.begin(), identifier.end(), identifier.begin(),
                 [](unsigned char c) { return std::tolower(c); });

  // If identifiers contain additional dots, they need to be replaced with a
  // dunder to prevent issues with linking.
  if (identifier.size() > 2) {
    std::string tmp;
    tmp.reserve(identifier.size());
    tmp.push_back(identifier[0]);
    for (auto it = identifier.begin() + 1; it != identifier.end(); it++) {
      auto c = *it;
      if (c == '.') {
        tmp.push_back('_');
        tmp.push_back('_');
      } else {
        tmp.push_back(c);
      }
    }
    identifier = tmp;
  }

  // If it's a known stdlib identifier
  // swap and return early.
  if (swap_if_stdlib(identifier)) {
    return;
  }
  if (strip_ffi_prefix(identifier)) {
    return;
  }
  if (swap_dot_prefix(identifier)) {
    return;
  }

  // Just prefix the identifier with _Eh
  identifier = "_Eh" + identifier;
}

// TODO: grep all of these uses in codegen and parsing to make sure the updated
// uses are correct. .Nargs/.nargs/.nArGs, etc.
bool is_nargs(const std::string &identifier) {
  return case_insensitive_string_compare(identifier, ".nargs");
}
bool is_arg(const std::string &identifier) {
  return case_insensitive_string_compare(identifier, ".arg");
}

bool is_main(const std::string &identifier) {
  return case_insensitive_string_compare(identifier, "main");
}

bool is_ptr_cast(const std::string &identifier) {
  return case_insensitive_string_compare(identifier, ".ptr");
}
bool is_word_cast(const std::string &identifier) {
  return case_insensitive_string_compare(identifier, ".wrd");
}
bool is_byte_cast(const std::string &identifier) {
  return case_insensitive_string_compare(identifier, ".byt");
}

bool case_insensitive_string_compare(const std::string &s1,
                                     const std::string &s2) {
  if (!(s1.size() == s2.size())) {
    return false;
  }
  for (size_t i = 0; i < s1.size(); ++i) {
    if (std::tolower(s1[i]) != std::tolower(s2[i])) {
      return false;
    }
  }

  return true;
}

} // namespace eh_mangle
