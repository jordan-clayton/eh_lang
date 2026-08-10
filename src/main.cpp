#include "ast.hpp"
#include "cli_common.hpp"
#include "compiler_context.hpp"
#include "driver.hpp"
#include "link.hpp"
#include "llvm_output.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <vector>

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
  // This will automatically parse the arguments passed into the compiler.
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
      //
      // -> NOTE: when this function returns nonzero exit codes,
      //    it mustn't push the filename to the o_files, or the linker will get
      //    mad.
      //
      // ** This is going to be refactored to return LlvmResult or similar
      // --> or perhaps -just- the filename (and crash on error)
      // --> if a module doesn't compile successfully, then this really should
      // not continue.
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
  // If successful, the Driver will have the ast stored.
  // Otherwise, an error code will be set, and scanner_error()
  // or parser_error() will not be std::nullopt;
  //
  // ParserDriver::parse() returns a boolean: true = success.
  // trace_scanning and trace_parsing (in that order)
  // can be set to true to output all of the analysis code.
  auto parser_driver = ParserDriver(file, false, false);

  bool res = parser_driver.parse();
  // NOTE: right now this only stores one error code -per- error.
  // If there is another error that happens
  // before the parse, then perror gets called to print to stderr.
  // For now, I'm just dumping everything to stdout for debugging.
  if (!res) {
    if (parser_driver.scanner_error() != std::nullopt) {
      std::cerr << "Error during scanning. Code: "
                << parser_driver.scanner_error().value() << std::endl;
    }

    if (parser_driver.parser_error() != std::nullopt) {
      std::cerr << "Error during parsing. Code: "
                << parser_driver.parser_error().value() << std::endl;
    }
    TODO("Implement genuine error handling.");
  }

  // Otherwise, we consume the AST from the ParserDriver and
  // pass it onto the next stage of the pipeline.
  std::unique_ptr<ASTStatement> program =
      std::move(parser_driver).consume_ast();

  // parser_driver -should not be touched from this point onward-
  // but there's no way to access the ast from the class;
  // at the worst, it's member is now nullptr, but
  // just don't touch it and pretend it's "consumed"

  // Check and make sure the program pointer is the actual proper type.
  // This will be removed/buried once the implementation is settled
  // -- asserts are helpful.
  assert(program->type() == ASTType::ASTStatementList &&
         "Parsing type invariant broken.");

  // TODO: write a way to print the tree to make sure it's the proper shape.
  // (It will make codegen much less of a headache if the tree is known to
  //  -mostly- be correct)

  // This dumps the tree (poorly).
  // If there are any null nodes, this will segfault, so brace for impact.
  //
  // There -shouldn't- be any infinite recursion, but I've yet to
  // test that claim, so there could be bugs.
  // TODO: remove this later -- for now, debugging is handy.
  // --- ** uncomment this when needing to compare asts.
  // program->print_node(0);
  //
  // ---> print_node() needs to be refactored to take in an ostream.
  // ---> Emit to the file instead of std::cout.
  if (ctx.dump_ast()) {
    auto td = TreeDumper(std::move(program), std::move(o_file));

    // This should, instead just return the result.
    if (!td.finalize()) {
      std::cerr << "Could not dump tree." << std::endl;
    }
    return;
  }

  // ---
  // Construct an llvm Ir driver and give it the ast.
  // At this point the ast gets consumed
  // --> i.e. if the original AST (not llvm's ast) is required,
  // --> do whatever needs to be done -first-
  // --> It's assumed to be no longer needed after IR.
  auto ir_driver =
      LlvmIrDriver(file.string(), std::move(program), ctx.debug_symbols());
  res = ir_driver.generate_ir();

  // -> these should return the LlvmResult (holding error).
  if (!res) {
    std::cerr << "Malformed Ir." << std::endl;
    TODO("Implement llvm error stuff.");
  }

  // Strip out the llvm ir.
  // --> ir_driver is dead after this point.
  // --> don't attempt to call any of its methods
  // (it's job is done anyway).
  auto llvm_ir = std::move(ir_driver).extract_ir();

  // Move onto the optimization stage.
  auto opt_driver = LlvmOptimizerDriver(std::move(llvm_ir), ctx);

  res = opt_driver.optimize();

  if (!res) {
    std::cerr << "Optimization resulted in malformed IR" << std::endl;
    TODO("Implement proper error handling.");
  }

  // Consume the opt_driver and pull out the optimized ir and put it back.
  llvm_ir = std::move(opt_driver).extract_ir();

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
      auto bm = BinExporter(std::move(llvm_ir), std::move(o_file));
      return LlvmFinalizer(std::move(bm));
    }
  }();

  // The LlvmFinalizer::BinExporter is completed
  // and -should- be expected to emit a binary for a well-formed program.
  res = fin.finalize();

  if (!res) {
    std::cerr << "Error in finalization pipeline." << std::endl;
    TODO("Implement proper error handling.");
  }
}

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
    fs::rename(file, file_name);
  }
}
