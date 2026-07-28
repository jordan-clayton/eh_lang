#pragma once
#include <iostream>
#include <string>
#include <vector>

// ** llvm's own OptimizationLevel enum will conflict with this one
// so it's easiest to just call the enum something different.
enum class OptLevel { Zero, One, Two, Three, S, Z };
// See compiler_context.cpp for implementation.
std::ostream &operator<<(std::ostream &out, OptLevel const &level);

// TODO: expose a -c for "don't link, output .o only"
class CompilerContext {
  // Sentinel value -> ideally would prefer this to be a result monad, but this
  // will do the same thing more quickly than I can look into std::result.
  bool m_init_success = false;

  bool m_emit_asm = false;
  bool m_emit_llvm = false;
  bool m_dump_ast = false;
  // -c
  bool m_compile_only = false;
  std::vector<std::string> m_input_files{};
  std::string m_output_file_name{};
  OptLevel m_optimization_level = OptLevel::Three;

public:
  CompilerContext() = delete;
  // See compiler_context.cpp for implementation.
  CompilerContext(int argc, char **argv);

  auto init_success() const & -> const bool & { return m_init_success; }

  // Getters
  auto emit_asm() const & -> const bool & { return m_emit_asm; }
  auto emit_llvm() const & -> const bool & { return m_emit_llvm; }
  auto dump_ast() const & -> const bool & { return m_dump_ast; }
  auto compile_only() const & -> const bool & { return m_compile_only; }

  auto optimization_level() const & -> const OptLevel & {
    return m_optimization_level;
  }

  // NOTE: this string_view's lifetime is that of the context from which this is
  // called.
  std::string_view output_file_name_view() const {
    return std::string_view{m_output_file_name};
  }

  auto output_file_name() const & -> const std::string & {
    return m_output_file_name;
  }

  auto input_files() const & -> const std::vector<std::string> & {
    return m_input_files;
  }

  friend std::ostream &operator<<(std::ostream &out,
                                  CompilerContext const &ctx) {
    out << "init_success: " << ctx.init_success() << std::endl;
    out << "emit_asm: " << ctx.emit_asm() << std::endl;
    out << "emit_llvm: " << ctx.emit_llvm() << std::endl;
    out << "dump_ast: " << ctx.dump_ast() << std::endl;
    out << "compile_only: " << ctx.compile_only() << std::endl;
    out << "optimization_level: " << ctx.optimization_level() << std::endl;
    out << "output_file_name: " << ctx.output_file_name_view() << std::endl;
    out << "input_files: ";
    for (auto file : ctx.input_files()) {
      out << file << "  ";
    }
    return out;
  }
};
