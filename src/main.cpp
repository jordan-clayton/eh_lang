#include "cli_common.hpp"
#include "compiler.hpp"
#include "compiler_context.hpp"
#include "driver.hpp"
#include "errors.hpp"
#include "link.hpp"
#include "llvm_output.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <vector>

// TODO: move most of this out of main.
// It's all now part of the Compiler Class.

#define TODO(X) assert(false && "TODO: " X);

namespace fs = std::filesystem;

// Decide whether to encapsulate these within a Compiler class.
// Or, move processing functions over to driver.cpp
void process_file(const CompilerContext &ctx, const fs::path &file);
void collect_translation_units(const std::vector<fs::path> &o_files);

// This is the path to the system's tmp into which all compilation units are
// compiled. Should this be in the global scope? Probably not.
// At some point after the compiler is up and working, this should be refactored
// into a namespace (or the compiler context).
fs::path temp_directory;

// TODO: look into factoring this out into a class/namespace
// --> it's getting a little unwieldy to read what's going on.
int main(int argc, char **argv) {

  Compiler compiler(argc, argv);
  return std::move(compiler).run();

  // TODO: delete this code once the compiler object is done.
  // This will automatically parse the arguments passed into the compiler.
  // -> the rest of this is dead code.
  auto c_ctx = CompilerContext(argc, argv);

  if (!c_ctx.init_success()) {
    print_help();
    return 1;
  }

  if (c_ctx.print_help()) {
    print_help();
    return 0;
  }

  if (c_ctx.print_version()) {
    print_version();
    return 0;
  }

  // Dump the compiler context to make sure things get set properly.
  // TODO: remove this before releasing.
  std::cout << c_ctx << std::endl;

  // TODO: factor this out of main -> this can be done in the CompilerContext.
  // Similarly for all of the extensions and watnot -- get this code out of
  // main.

  // Use two vectors: one for translation units that are compiled, And
  // one for translation units that are already compiled.
  std::vector<fs::path> o_files;
  std::vector<fs::path> precompiled;

  // If this fails, the compiler will crash -> this is, unfortunately, desired,
  // as it cannot compile intermediate object code without access to the
  // system's temporary folder.

  // ** This might be better to set up its -own- temporary file path for caching
  // object files.
  // --As of this moment, I am unsure.
  temp_directory = fs::temp_directory_path();

  // ** this is expected to change and take in the CompilerContext to pull
  // machine target information (once implemented).
  llvm_init::initialize_llvm();

  // TODO: remove this additional synchronization.
  // --> use the LlvmResult class and Finalizer classes
  //     to propagate the file path.
  //
  // --> the loop below is a little fragile.
  //
  // Set up the extension based on the compiler context.
  // Assume we're emitting binary, only change if we don't.
  auto ext = "o";

  if (c_ctx.dump_ast()) {
    // TODO: once dumping the ast is implemented, look at how to
    // represent this
    // If there's a gcc/llvm format specification and the specification is
    // implemented, then it should use the same extension.
    ext = "ast";
  } else if (c_ctx.compile_only() && c_ctx.emit_llvm()) {
    ext = "bc";
  } else if (c_ctx.emit_llvm()) {
    // ** llvm's bytecode can be emitted with -c -emit-llvm
    // Add this to the compiler context and handle here.
    // --ll is the plaintext assembly to read for debugging.
    ext = "ll";
  } else if (c_ctx.emit_asm()) {
    ext = "s";
  }

  // In the future, this should be run in parallel, but for now it's fine.
  // (and flex/bison need to be dealt with to handle rentrant/threading)
  for (auto file : c_ctx.input_files()) {
    auto path = fs::path(file);
    if (path.extension() == ".eh") {
      // Compile the file under the assumption we're emitting
      // relocatable object code -> the compiler will be compiling everything it
      // needs to, to "TMP_FOLDER/src_file_name.o"

      // The division operator is overloaded to "join paths"
      // --> NOTE: this has to extract the -filename-,
      //     otherwise finalization is going to crash out pretty badly, since it
      //     won't be able to access the file.
      auto o_file = temp_directory / path.filename();
      // Replace the file extension to ".o"
      o_file.replace_extension(ext);

      // Process the file
      // TODO: set o_file from the Ok value if this returns Ok
      // Otherwise, consume the error, avoid placing it in o_files,
      // and decide what to do--> if this eventually runs in parallel,
      // the other files will emit errors accordingly, but
      // the program itself should probably crash
      // (at the very least, not link)
      process_file(c_ctx, path);
      // Push the path of the temporary file so it can be retrieved for linking.
      o_files.push_back(o_file);
    } else if (path.extension() == ".a") {

      // Skip static libraries.
      // ** Linking hasn't been fully hammered out.
      // Right now, the stdlib is passed in as an argument versus explicit
      // linking -at- the link phase of the pipeline.
      // * This is obviously not desired, but for now, it's fine.
      if (c_ctx.compile_only() || c_ctx.dump_ast() || c_ctx.emit_asm() ||
          c_ctx.emit_llvm())
        continue;

      // If we're -linking- with the static file, send it off to precompiled
      // so that the linker has access to the static lib.
      precompiled.push_back(file);
    } else {
      precompiled.push_back(file);
    }
  }

  // -JOIN- o_files with precompiled.
  o_files.reserve(o_files.size() + precompiled.size());
  // Then append precompiled to o_files.
  // --> dump_ast/emit_asm/emit_llvm should never really -have-
  // precompiled files, but collecting the translation units brings them all
  // into the PWD.
  //
  // --Otherwise these all get fed off to the linker.
  o_files.insert(o_files.end(), std::make_move_iterator(precompiled.begin()),
                 std::make_move_iterator(precompiled.end()));

  if (c_ctx.dump_ast() || c_ctx.emit_asm() || c_ctx.emit_llvm() ||
      c_ctx.compile_only()) {

    // Since the o_files already have the proper fully qualified path to the
    // temporary-- and the correct extension, we can just send the o_files to
    // this collection function to do the move.
    collect_translation_units(o_files);
    return 0;
  }

  // Otherwise, we have ofiles
  // -> send the ofiles off to the linker and make a prayer
  // (This feeds everything off to cc to handle all the linking)
  return link_program(c_ctx, o_files);
}

// TODO: make this function return LlvmResult
// -> I'm not -quite- sold on refactoring all of the drivers
//    to return result classes yet.
//
// TODO: bury this driver code in another class file.
// ** TODO take the path in by value and consume it.
void process_file(CompilerContext const &ctx, const fs::path &file) {
  // Create the temporary file stub (it still has .eh)
  // This will get replaced depending on what exactly we're doing with it.
  //
  // The division operator is overloaded to "join paths"
  // --> this needs to -extract- the filename, otherwise it'll try and create a
  //     file with the full qualified path
  //
  // NOTE: CLEAN THIS UP WHEN FACTORING OUT MAIN.CPP DRIVER CODE
  // It'll be a lot easier to just encapsulate this in a namespace
  // or a class.
  auto o_file = temp_directory / file.filename();

  // Construct a ParserDriver instance to run the parsing.
  auto parser_driver = ParserDriver(file, ctx.emit_warnings());

  // This consumes the parser driver and returns its result.
  // Invariants are asserted during parsing.
  auto res = std::move(parser_driver).parse();
  // If it's an error, propagate it now
  // TODO: fix the signature to return the error itself.
  if (res.is_err()) {
    // Emit the error and return.
    errors::emit_error(std::move(res).err());
    assert(false && "TODO: Fix main signature and return the error.");
  }

  // Otherwise, unwrap the result to get the ParseOutput
  // (infile path + ast)
  auto program = std::move(res).unwrap();

  // If we're dumping the AST, construct a TreeDumper and
  // process (and then return)
  if (ctx.dump_ast()) {
    auto td = TreeDumper(std::move(program).consume_ast(), std::move(o_file));

    // TODO: return this instead once signature fixed
    auto res = std::move(td).finalize();
    if (res.is_err()) {
      errors::emit_error(std::move(res).err());
      assert(false && "TODO: Fix main signature and return the error.");
    }
    // For now, just return early.
    return;
  }

  // Construct an IR driver to perform the codegen.
  // ** Move the ParseOutput (infile + ast) into the constructor.
  auto ir_driver =
      LlvmIrDriver(std::move(program), ctx.debug_symbols(), ctx.emit_warnings(),
                   to_size_opt(ctx.optimization_level()));

  // It'd be lovely if C++ had shadowing, but
  // this is fine.
  // Most of these labels end up being moved/consumed, etx.
  // Expect the C++ optimizer to make this more efficient.
  auto ir_res = std::move(ir_driver).generate_ir();

  if (ir_res.is_err()) {
    // TODO: this should actually return the error
    // for now, just pass it over to the errors module.
    errors::emit_error(std::move(ir_res).err());
    assert(false && "TODO: Fix main signature and return the error.");
  }

  // Otherwise, unwrap it and move onto the next stage of the pipeline
  auto llvm_ir = std::move(ir_res).unwrap();

  // Move onto the optimization stage.
  auto opt_driver = LlvmOptimizerDriver(std::move(llvm_ir), ctx);

  // ir_res can be re-used here, since it has the same type.
  ir_res = std::move(opt_driver).optimize();

  if (ir_res.is_err()) {
    // TODO: this should actually return the error
    // for now, just pass it over to the errors module.
    errors::emit_error(std::move(res).err());
    assert(false && "TODO: Fix main signature and return the error.");
  }

  // Otherwise, we're Ok; unwrap back into llvm_ir and finalize.
  llvm_ir = std::move(ir_res).unwrap();

  LlvmFinalizer fin = [&]() {
    if (ctx.compile_only() && ctx.emit_llvm()) {
      auto bc = BitcodeExporter(std::move(llvm_ir), std::move(o_file));
      return LlvmFinalizer(std::move(bc));
    } else if (ctx.emit_llvm()) {
      auto ll = LlExporter(std::move(llvm_ir), std::move(o_file));
      return LlvmFinalizer(std::move(ll));
    } else if (ctx.emit_asm()) {
      auto am = AsmExporter(std::move(llvm_ir), std::move(o_file));
      return LlvmFinalizer(std::move(am));
    } else {
      auto bm = BinExporter(std::move(llvm_ir), std::move(o_file), ctx.flto());
      return LlvmFinalizer(std::move(bm));
    }
  }();

  // TODO: just directly return the result of finalize once
  // signature fixed up.
  auto fin_res = std::move(fin).finalize();

  if (fin_res.is_err()) {
    // For now, just emit the error.
    errors::emit_error(std::move(fin_res).err());
    assert(false && "TODO: Fix main signature and return the error.");
  }
}

// TODO: this can use the result type to return
// Result<void*, EhCompilationError> or similar.
// or just return an integer and cast an error code.
void collect_translation_units(const std::vector<fs::path> &o_files) {
  for (const auto &file : o_files) {
    // We want to "rename" the fully qualified file path
    // to just the filename, which, in essence will just end up in the PWD.
    auto file_name = file.filename();

    // rename (from, to) -> this throws.
    // rename (from, to, &ec) -> this doesn't.
    // TODO: decide on how best to handle this-->
    //  - if renaming fails, but compiling into the temporary succeeds,
    //    we've got a very weird situation, but not one that necessarily needs
    //    dealing with.
    //  - The OS is expected to clean out its own tmp folder on a reboot, is is
    //  par for the course
    //    for a modern OS
    //
    //  - I think the best course of action is to propagate the error code and
    //    emit a message to the user based on said code.
    //  - For now, throwing is fine, but this will need to change by first
    //  release.

    // *** NOTE: this will fail on any system where /tmp is in RAM and not on
    //     disk. fs::rename can't be used to move files across drives/partitions
    // ** TODO: remove this later when new system is set up pls.
    // fs::rename(file, file_name);

    // TODO: set this up more nicely pls.
    std::error_code ec;

    // Try an atomic rename first.
    fs::rename(file, file_name, ec);
    if (!ec)
      return; // Success, jump out!

    // Otherwise, assume it's a cross-device link problem
    // Perform fs::copy
    // TODO: add error codes so this won't throw.
    // src, dest, copy-type (clobber)
    fs::copy(file, file_name, fs::copy_options::overwrite_existing);
  }
}
