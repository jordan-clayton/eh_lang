#pragma once
#include "compiler/optimization_level.hpp"
#include <iostream>
#include <string>
#include <vector>

class CompilerContext {
  // TODO: swap to result monad and remove this
  bool m_init_success = false;
  // -S
  bool m_emit_asm = false;
  // -emit-llvm => human-readable
  // -emit-llvm -c => bytecode
  bool m_emit_llvm = false;
  // -dump-ast
  bool m_dump_ast = false;
  // -c
  bool m_compile_only = false;
  // --version
  bool m_print_version = false;
  // --help
  bool m_print_help = false;
  // -g
  bool m_debug_symbols = false;
  // -W
  //  - warnings are turned off by default.
  // -TODO: this still needs to be hooked in.
  //  Right now it doesn't do anything.
  bool m_emit_warnings = false;
  // -nostdlib
  //  -prevents linking with libeh & libffi
  // -TODO: this still needs to be hooked in.
  //  Right now it doesn't do anything.
  bool m_no_stdlib = false;

  // -flto, -flto=thin, -flto=full
  // default is thin
  // NOTE: if -flto is enabled, the output will be an llvm
  // bitcode file (wrapped as .o).
  // ** The system cc -must- be clang, or the compiler will fail.
  // ** The system linker must be able to read llvm bitcode to do lto.
  bool m_flto = false;

  // NOTE: this is an idea--work it out once the driver code and
  // file-paths/etc are worked out.
  // size_t m_codegen_units = min(available::parallelism, 8);

  // TODO: Refactor the filtering logic from main here
  // - Use two vectors: one for link/cc and one for compilation units.
  std::vector<std::string> m_input_files{};
  std::string m_output_file_name{};
  // -O1, -O2, -Oz,...
  // For now, this won't do what clang is going to, when it comes to -Oz, -Os
  //  -it's going to continue to use -Oz = -O2 + size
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
  auto emit_warnings() const & -> const bool & { return m_emit_warnings; }
  auto no_std() const & -> const bool & { return m_no_stdlib; }
  auto flto() const & -> const bool & { return m_flto; }

  auto optimization_level() const & -> const OptLevel & {
    return m_optimization_level;
  }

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
  // TODO: update this with the remaining information
  // and remove the print call from main.cpp unless debugging.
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
    out << "print_warnings: " << ctx.emit_warnings() << '\n';
    // The tack-args has -which- flto is there if any,
    // This is to indicate whether is any lto being performed
    // resulting in the bitcode being embedded into the
    // object file.
    out << "flto: " << ctx.flto() << "\n";
    out << "no-std: " << ctx.no_std() << '\n';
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
