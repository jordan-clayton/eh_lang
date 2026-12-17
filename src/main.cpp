#include "ast/build.hpp"
#include "codegen/build.hpp"
#include "common/build.hpp"
#include "compiler/build.hpp"
#include "parser/build.hpp"
#include <utility>

// #include "cli_common.hpp"
// #include "compiler.hpp"

int main(int argc, char **argv) {

  Compiler compiler(argc, argv);
  return std::move(compiler).run();
}
