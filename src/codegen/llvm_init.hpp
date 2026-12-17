#pragma once
#include "common/ns_aliases.hpp"

// It is not exactly my cup of tea to use an entire file for function
// declaration, but this is to avoid multiple includes in main or otherwise.
//
// Perhaps this can be a "common" or similar to hold additional functions which
// do not require forward type declarations.

// Forward decl.
namespace llvm {
class Triple;
class Target;
} // namespace llvm

namespace llvm_init {
// TODO: whence it is the case that machine targets can be added to
// the CompilerContext,
// let the initialize_llvm() function take the context in to extract the
// machine target.

// There will be an internal namepsace data member that holds the target
// machine triple.
// Grab it with get_target_triple.
void initialize_llvm();
const ll::Triple &get_target_triple();
const ll::Target &get_target();
} // namespace llvm_init
