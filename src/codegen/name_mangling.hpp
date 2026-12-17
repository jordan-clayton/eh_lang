#pragma once
#include <string>

// Since some of Eh's stdlib identifiers overlap with libc, a small amount of
// name mangling has been adopted to avoid any name conflicts on a host machine.
//
// In addition, dots in identifiers are generally pretty gnarly with modern
// systems, and all identifiers (including system/stdlib) are case-insensitive.
// It's easiest to just mangle everything with a simple scheme.
namespace eh_mangle {

const char *nargs_name();
const char *arg_name();
const char *equal_name();
const char *enable_name();
const char *disable_name();
const char *main_name();

// The going mangling scheme is __EhFn for stdlib functions.
// For regular fns, I'm not sure, maybe single underscore?
void mangle_name(std::string &identifier);
bool in_stdlib(const std::string &identifier);

// TODO: these need to do case-insensitive string compare over non mangled
// names.
// ** For the most part, these are used during parsing to catch reserved
// identifiers
// ** Mangling is no longer to be done lazily in parsing and is pushed back to
// codegen.
bool is_nargs(const std::string &identifier);
bool is_arg(const std::string &identifier);
bool is_main(const std::string &identifier);
bool is_ptr_cast(const std::string &identifier);
bool is_word_cast(const std::string &identifier);
bool is_byte_cast(const std::string &identifier);
// This can probably be buried; I don't think it really needs to be public.
bool case_insensitive_string_compare(const std::string &s1,
                                     const std::string &s2);
} // namespace eh_mangle
