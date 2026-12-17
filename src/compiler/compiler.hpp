#pragma once
#include "common/errors.hpp"
#include "common/ns_aliases.hpp"
#include "common/result.hpp"
#include "compiler/compiler_context.hpp"
#include <filesystem>
#include <mutex>
using CompilerResult = Result<::fs::path, errors::EhCompilationError>;

using namespace errors;
// TODO: factor out common free-functions (help, version) into methods here.
// ** If at some point this compiler supports different (non-llvm) targets,
//    make either this class an interface, or make the second half of the
//    pipeline a set of interfaces.

// Main driver object for the compiler pipeline.
class Compiler {
  CompilerContext m_ctx;
  fs::path m_tmp;
  std::mutex m_file_mutex;
  std::mutex m_stderr_mutex;
  std::vector<fs::path> m_ofiles{};

  // MAIN -> these only get called as part of "run".
  int print_version();
  int print_help(int code = 0);
  int compile();
  // INTERNAL DRIVER.
  Result<fs::path, EhCompilationError> process(fs::path in);
  int collect_translation_units();

public:
  Compiler() = delete;
  // This will fail to compile if the tmp directory path can't be constructed.
  Compiler(int argc, char **argv)
      : m_ctx{argc, argv}, m_tmp{fs::temp_directory_path()} {};
  // This delegates down to one of the above, main, private methods.
  // returns 0 on complete success.
  int run() &&;
  int run() & = delete;
};
