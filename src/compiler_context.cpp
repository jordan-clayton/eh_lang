#include "compiler_context.hpp"
#include <string>

std::ostream &operator<<(std::ostream &out, OptLevel const &level) {
  switch (level) {
  case OptLevel::Zero:
    out << "O0";
    break;
  case OptLevel::One:
    out << "O1";
    break;
  case OptLevel::Two:
    out << "02";
    break;
  case OptLevel::Three:
    out << "O3";
    break;
  case OptLevel::S:
    out << "Os";
    break;
  case OptLevel::Z:
    out << "Oz";
    break;
  default:
    break;
  }
  return out;
}

// TODO: additional tack-args
// -> this needs to handle arbitrary CC tack-args for the linker for linking
//    with libraries such as math.
CompilerContext::CompilerContext(int argc, char **argv) {

  // If there's nothing provided at all, we have an initialization failure.
  if (argc == 1) {
    m_init_success = false;
    return;
  }

  // Assume there are no tack args, reserve a vector that's the same size as
  // argv.
  m_input_files.reserve(argc);

  for (size_t i = 1; i < (size_t)abs(argc); ++i) {
    std::string arg = std::string{argv[i]};

    if (arg == "-O0") {
      m_optimization_level = OptLevel::Zero;
    } else if (arg == "-01") {
      m_optimization_level = OptLevel::One;

    } else if (arg == "-02") {
      m_optimization_level = OptLevel::Two;
    } else if (arg == "-03") {
      m_optimization_level = OptLevel::Three;
    } else if (arg == "-Os") {
      m_optimization_level = OptLevel::S;
    } else if (arg == "-Oz") {
      m_optimization_level = OptLevel::Z;
    } else if (arg == "-emit-llvm") {
      m_emit_llvm = true;
    } else if (arg == "-dump-ast") {
      m_dump_ast = true;
    }
    // -S is clang's "emit assembly" tack arg.
    else if (arg == "-S") {
      m_emit_asm = true;
    }
    // The next argument -has- to be the output filename.
    // If there are no more args, break the loop and deal with the rest of init.
    else if (arg == "-o") {
      if (i + 1 >= (size_t)abs(argc))
        break;

      m_output_file_name = std::string(argv[i + 1]);
      i++;

    } else if (arg == "-c") {
      m_compile_only = true;

      // A bootleg "starts_with".
      // This may be more cleanly expressed in another way, but for now it's
      // fine.
      //
      // If anything is tack-prefixed, it's assumed to be an arbitrary tack-arg
      // for the linker, (or -fPIC), e.g. -lfm, etc.
      //
      // ** libffi is already automatically linked in due to its use in Eh's
      // printf.
    } else if (arg.size() > 1 && arg[0] == '-') {
      m_tack_args.push_back(std::move(arg));
    }
    // Otherwise, it's a filename, and it should be appended to the files
    // vector.
    else {
      m_input_files.emplace_back(std::move(arg));
    }
  }

  // The initialization is considered successfull if there's at least one input
  // file.
  m_init_success = !m_input_files.empty();
  // --and-- there's only one of: emit assembly/emit_asm/dump_tree/compile_only
  // if they're set.
  m_init_success &=
      (m_emit_llvm ^ m_emit_asm ^ m_dump_ast ^ m_compile_only) ||
      (!m_emit_llvm && !m_emit_asm && !m_dump_ast && !m_compile_only);
}
