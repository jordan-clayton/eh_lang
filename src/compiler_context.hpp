#pragma once
#include <iostream>
#include <string>
#include <vector>

// Future TODO: tack-args for warnings.
// ** add a tack to suppress warnings:
//  - Warnings by default is something I prefer, and with a difficult language
//    such as this one, I think it might be appreciated.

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

  bool m_print_version = false;
  bool m_print_help = false;
  bool m_debug_symbols = false;
  // TODO: Refactor the filtering logic from main here
  // - Use two vectors: one for link/cc and one for compilation units.
  std::vector<std::string> m_input_files{};
  std::string m_output_file_name{};
  // TODO: look at refactoring this to two separate size args (like clang)
  // (Or don't if mimicking g++ interface).
  OptLevel m_optimization_level = OptLevel::Three;

  std::vector<std::string> m_tack_args{};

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
  auto debug_symbols() const & -> const bool & { return m_debug_symbols; }
  auto print_version() const & -> const bool & { return m_print_version; }
  auto print_help() const & -> const bool & { return m_print_help; }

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
  auto tack_args() const & -> const std::vector<std::string> & {
    return m_tack_args;
  }

  // These should be explict '\n' instead of std::endl;
  // Apparently std::endl flushes the buffer.
  friend std::ostream &operator<<(std::ostream &out,
                                  CompilerContext const &ctx) {
    out << "init_success: " << ctx.init_success() << '\n';
    out << "debug_symbols: " << ctx.debug_symbols() << '\n';
    out << "emit_asm: " << ctx.emit_asm() << '\n';
    out << "emit_llvm: " << ctx.emit_llvm() << '\n';
    out << "dump_ast: " << ctx.dump_ast() << '\n';
    out << "compile_only: " << ctx.compile_only() << '\n';
    out << "optimization_level: " << ctx.optimization_level() << '\n';
    out << "output_file_name: " << ctx.output_file_name_view() << '\n';
    out << "input_files: ";
    for (auto file : ctx.input_files()) {
      out << file << "  ";
    }
    out << "\n";
    out << "tack_args: ";
    for (auto arg : ctx.tack_args()) {
      out << arg << " ";
    }
    return out;
  }
};
