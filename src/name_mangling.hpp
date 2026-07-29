#pragma once
#include <cassert>
#include <string>
namespace eh_mangle {

const char *nargs_name();
const char *arg_name();
const char *equal_name();
const char *enable_name();
const char *disable_name();
const char *main_name();
// TODO: remove static FFI_PREFIXes from Lexing/ast.hpp
// Stick them here.

// ** Most of these functions can probably just remain
// in the implementation file.
// TODO: bury if not used elsehwere.

// The going mangling scheme is __EhFn for stdlib functions.
// For regular fns, I'm not sure, maybe single underscore?
void mangle_name(std::string &identifier);
bool in_stdlib(const std::string &identifier);

// --These are helper functions for the parser
// --> I am not sure whether this should handle -both- cases
//     (pre and post mangled).
//
// --> I think it's wiser to mangle at the parse/lexing site (i.e. recognized an
// identifier).
bool is_nargs(const std::string &identifier);
bool is_arg(const std::string &identifier);
bool is_main(const std::string &identifier);
} // namespace eh_mangle
