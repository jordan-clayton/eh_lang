#include "compiler_context.hpp"
#include <cassert>
#include <iostream>

static const auto VERSION = "0.0.1";

void print_help();

int main(int argc, char **argv) {
  // This will automatically parse the arguments passed into the compiler.
  auto c_ctx = CompilerContext(argc, argv);

  if (!c_ctx.init_success()) {
    print_help();
    return 1;
  }

  // Dump the compiler context to make sure things get set properly.
  std::cout << c_ctx << std::endl;
  return 0;
}

void print_help() {
  std::cout << "HELLO WORLD" << std::endl;
  assert(false && "TODO: implement print-help message");
}
