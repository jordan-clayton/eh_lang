#include "name_mangling.hpp"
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
    {".Equal", equal},
    {"putchar", "__Ehputchar"},
    {"getchar", "__Ehgetchar"},
    {"printf", "__Ehprintf"},
    {".Nargs", nargs},
    {".Arg", arg}
    // Any additional known \.Prefixed identifiers, e.g. ".TimeVec"
};

// "In-stdlib => either in known std_ids,
// or it's got a dot prefix.
// ** if someone writes their own ".Function"
// it's going to be treated as though it were in the stdlib.
bool in_stdlib(const std::string &identifier) {
  if (std_ids.find(identifier) != std_ids.end())
    return true;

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

// Dot prefixed identifiers need an additional underscore.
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

// For now, these are going to work on the mangled names.
bool is_nargs(const std::string &identifier) { return identifier == nargs; }
bool is_arg(const std::string &identifier) { return identifier == arg; }
bool is_main(const std::string &identifier) { return identifier == main; }

} // namespace eh_mangle
