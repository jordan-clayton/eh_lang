#include "compiler.hpp"
#include "driver.hpp"
#include "link.hpp"
// TODO: change this - it's a terrible name.
#include "llvm_output.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <iostream>
#include <thread>
// This should probably go in some sort of semver module.
// *** Maybe the compiler class itself.
static const auto VERSION = "0.0.1";

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/TargetParser/Host.h>
#pragma GCC diagnostic pop

using namespace llvm;
using namespace llvm::sys;

static const char *eh_ext = ".eh";
static const char *lib = ".a";

static void bad_alloc() {
  std::fprintf(stderr, "Bad Alloc");
  std::abort();
}

int Compiler::print_version() {
  auto triple = getDefaultTargetTriple();
  std::cout << "ehlang version " << VERSION << '\n'
            << "Default Target: " << triple << std::endl;
  // Might want to put licensing information at some point.
  // ** ideally unlicense or MIT
  return 0;
}

// TODO: return to this -> there are more arguments that need to be printed.
int Compiler::print_help(int code) {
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
            << "-g\t\t Generate debug symbols."
            << "\n\n"
            << "Other (valid) CC options, starting with -f, -l etc. are "
               "automatically passed onto the linker."
            << "\n\n"
            << "For bug reporting, please see: <TODO>" << std::endl;
  return code;
}

int Compiler::collect_translation_units() {

  int ret = 0;

  // The -only- way for this to fail is if there's bad-alloc.
  std::set_terminate(bad_alloc);
  auto out = [&](auto file) noexcept {
    auto file_name = file.filename();
    std::error_code ec;

    // This will not throw.
    ::fs::rename(file.c_str(), file_name, ec);
    if (!ec)
      return; // Success, jump out!

    // Otherwise, assume it's a cross-device link problem
    // Perform fs::copy
    // This throws on bad-alloc.
    ::fs::copy(file, file_name, ::fs::copy_options::overwrite_existing, ec);

    if (ec) {
      std::lock_guard<std::mutex> guard{m_stderr_mutex};
      auto msg = std::string("Failed to write to: ") + file_name.string();
      std::perror(msg.c_str());
      ret = errno;
    }
  };

  // Spawning a worker group for a single file will be slower than
  // just doing this on the main thread.
  if (m_ofiles.size() == 1) {
    out(m_ofiles[0]);
    return ret;
  }

  size_t n_threads = std::max(1u, std::thread::hardware_concurrency());
  size_t chunk =
      std::max(static_cast<size_t>(1), (m_ofiles.size() / n_threads));
  size_t i = 0;
  size_t j = 0;

  // Spawn a worker pool.
  std::vector<std::thread> pool;
  while (i < m_ofiles.size()) {
    pool.emplace_back([&, i] {
      for (j = 0; j < chunk; ++j) {
        if (i + j >= m_ofiles.size()) {
          break;
        }
        out(m_ofiles[i + j]);
      }
    });
    i += chunk;
  }

  // Join the threads.
  for (auto &h : pool)
    h.join();

  return ret;
}

CompilerResult Compiler::process(::fs::path in_path) {
  // This is the output path for the ofile.
  // -> ** consider putting both the in and out paths into the
  //    pipeline object to make it less likely that I forget and
  //    do something silly.
  auto tmp_path = m_tmp / in_path.filename();
  // Parsing
  ParserDriver p_driver(std::move(in_path), m_ctx.emit_warnings());
  auto p_res = std::move(p_driver).parse();
  if (p_res.is_err())
    return CompilerResult::Err(std::move(p_res).err());

  // AST
  if (m_ctx.dump_ast()) {
    TreeDumper td{std::move(p_res).unwrap().consume_ast(), std::move(tmp_path)};
    return std::move(td).finalize();
  }

  // IR generation
  LlvmIrDriver ir(std::move(p_res).unwrap(), m_ctx.debug_symbols(),
                  m_ctx.emit_warnings(),
                  to_size_opt(m_ctx.optimization_level()));
  auto ir_res = std::move(ir).generate_ir();
  if (ir_res.is_err())
    return CompilerResult::Err(std::move(ir_res).err());

  // Optimization
  LlvmOptimizerDriver op(std::move(ir_res).unwrap(), m_ctx);
  ir_res = std::move(op).optimize();
  if (ir_res.is_err())
    return CompilerResult::Err(std::move(ir_res).err());

  LlvmFinalizer fin = [&]() {
    if (m_ctx.compile_only() && m_ctx.emit_llvm()) {
      return LlvmFinalizer(
          BitcodeExporter(std::move(ir_res).unwrap(), std::move(tmp_path)));
    } else if (m_ctx.emit_llvm()) {
      return LlvmFinalizer(
          LlExporter(std::move(ir_res).unwrap(), std::move(tmp_path)));
    } else if (m_ctx.emit_asm()) {
      return LlvmFinalizer(
          AsmExporter(std::move(ir_res).unwrap(), std::move(tmp_path)));
    } else {
      // Otherwise, we have a binexporter.
      return LlvmFinalizer(BinExporter(std::move(ir_res).unwrap(),
                                       std::move(tmp_path), m_ctx.flto()));
    }
  }();

  // This encapsulates the final output path within its result.
  return std::move(fin).finalize();
}

int Compiler::compile() {
  // TODO: review this function -> check to see whether it
  // can instead return result.
  //
  // ** this gets deferred to the point where actual compilation takes place;
  //    it's nonsense to do all the llvm stuff if the program isn't set up
  //    right.
  llvm_init::initialize_llvm();
  m_ofiles.reserve(m_ctx.input_files().size());

  bool linking = !(m_ctx.compile_only() || m_ctx.dump_ast() ||
                   m_ctx.emit_asm() || m_ctx.emit_llvm());

  // TODO: come back to this -> this is just to avoid linking if there's an
  // error.
  bool successful = true;

  // TODO: Consider using a dequeue; .a files have to be last.
  auto worker = [&](auto path) {
    if (path.extension() == eh_ext) {
      auto try_ofile = process(std::move(path));
      if (try_ofile.is_err()) {
        std::lock_guard<std::mutex> guard{m_stderr_mutex};
        emit_error(std::move(try_ofile).err());
        // This should -probably- be atomic, but
        // since there's only one state change, it does not
        // really matter.

        // Basically: try to compile as much as possible
        // And propagate all of the errors.
        successful = false;
      } else {
        auto ofile = std::move(try_ofile).unwrap();
        std::lock_guard<std::mutex> guard{m_file_mutex};
        m_ofiles.push_back(std::move(ofile));
      }
      // Linking, or multi-compile.
    } else if (linking || path.extension() != lib) {
      std::lock_guard<std::mutex> guard{m_file_mutex};
      m_ofiles.push_back(std::move(path));
    }
  };

  const auto &infiles = m_ctx.input_files();
  if (infiles.size() == 1) {
    worker(::fs::path(infiles[0]));
  } else {
    size_t n_threads = std::max(1u, std::thread::hardware_concurrency());
    size_t chunk = std::max(static_cast<size_t>(1), infiles.size() / n_threads);
    size_t i = 0;
    size_t j = 0;

    std::vector<std::thread> pool;
    while (i < infiles.size()) {

      pool.emplace_back([&, i] {
        for (j = 0; j < chunk; ++j) {
          if (i + j >= infiles.size()) {
            break;
          }
          worker(::fs::path(infiles[i + j]));
        }
      });
      i += chunk;
    }

    for (auto &h : pool)
      h.join();
  }

  // Sort the ofiles so that .a is at the end.
  // ** This needs to be the case for all linked files
  //    -> splitting this into precompiled/passthrough and main ofiles
  //       -may- be faster than just sorting afterward.
  std::sort(m_ofiles.begin(), m_ofiles.end(), [](auto &p1, auto &_p2) {
    (void)_p2;
    return p1.extension() != lib;
  });

  if (!linking)
    return collect_translation_units();

  if (!successful)
    return -1;

  // TODO: remove this.
  return link_program(std::move(m_ctx), std::move(m_ofiles));
}

int Compiler::run() && {
  // TODO: see note in CompilerContext => this should instead return a result.
  if (!m_ctx.init_success())
    return print_help(1);

  if (m_ctx.print_help())
    return print_help(0);

  if (m_ctx.print_version())
    return print_version();

  // Otherwise, dispatch to compile
  return compile();
}
