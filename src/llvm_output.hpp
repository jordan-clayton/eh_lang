#pragma once

// It is not exactly my cup of tea to use an entire file for function
// declaration, but this is to avoid multiple includes in main or otherwise.
//
// Perhaps this can be a "common" or similar to hold additional functions which
// do not require forward type declarations.
void initialize_llvm();
