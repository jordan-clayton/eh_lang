#include "cli_common.hpp"
#include "compiler.hpp"

int main(int argc, char **argv) {

  Compiler compiler(argc, argv);
  return std::move(compiler).run();
}
