#include "cli_common.hpp"
#include <cassert>
#include <iostream>

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/TargetParser/Host.h>
#pragma GCC diagnostic pop

// TODO: get rid of this.
#define TODO(X) assert(false && "TODO: " X);

using namespace llvm;
using namespace llvm::sys;

void print_help() {
  std::cout << "Usage: ehlang [options] file..."
            << "\n\n"
            << "Options:\n"
            << "--help\t\tDisplay this information." << '\n'
            << "--version\tDisplay version information." << '\n'
            << "-S\t\tCompile (to asm), do not assemble or link." << '\n'
            << "-c\t\tCompile and assemble, but don't link." << '\n'
            << "-o <file>\tPlace the output into <file>." << '\n'
            << "-emit-llvm\tEmit llvm IR for source inputs. Combine with -c "
               "for llvm bitcode."
            << '\n'
            << "-dump-ast\tEmit Ehlang AST files for source inputs." << '\n'
            << "-g\t\t(NOT YET SUPPORTED) Generate debug symbols."
            << "\n\n"
            << "Other (valid) CC options, starting with -f, -l etc. are "
               "automatically passed onto the linker."
            << "\n\n"
            << "For bug reporting, please see: <TODO>" << std::endl;
}

void print_version() {
  auto triple = getDefaultTargetTriple();
  std::cout << "ehlang version " << VERSION << '\n'
            << "Default Target: " << triple << std::endl;
  // Might want to put licensing information at some point.
  // ** ideally unlicense or MIT
}
