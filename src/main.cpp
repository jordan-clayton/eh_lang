#include "ast.hpp"
#include "compiler_context.hpp"
#include "driver.hpp"
#include "link.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <vector>

// NOTE: Since this results in a crash anyway, the OS will just clean everything
// up It's not particularly necessary to call cleanup.
#define CLEANUP_TODO(X)                                                        \
  cleanup();                                                                   \
  assert(false && "TODO: " X);

#define TODO(X) assert(false && "TODO: " X);

namespace fs = std::filesystem;

static const auto VERSION = "0.0.1";

void print_help();
void cleanup();
// TODO: consider just handling this using fs path methods.
// TODO: -just remove- path handles this tersely.
bool ends_with(std::string_view target, std::string_view suffix);

// Decide whether to encapsulate these within a Compiler class.
// Or, move processing functions over to driver.cpp
void process_file(const CompilerContext &ctx, const fs::path &file);
void collect_translation_units(const std::vector<fs::path> &o_files);

// TODO: remove this yy* stuff - using the C++ api instead now so it's
// got class instances.
extern int yyparse(void);
// I -assume- this is an integer.
// This will get fixed later, but yydebug needs to be set for runtime parse
// debugging
extern int yydebug;
// TODO: remove this after swapping to C++ api.
extern void yyrestart(FILE *);

// ASTProgram is functionally identical to ASTStatementList
// This will now be in a unique_ptr in ParserDriver after parsing.
//
// TODO: this needs to be deleted -> parser.y has been moved over to C++ api
// A ParserDriver encapsulates the parsing so construct appropriately
// and call its parse method.
ASTStatementList *program;

// This is the path to the system's tmp into which all compilation units are
// compiled. Should this be in the global scope? Probably not.
// At some point after the compiler is up and working, this should be refactored
// into a namespace.
fs::path temp_directory;

int main(int argc, char **argv) {
  // This will automatically parse the arguments passed into the compiler.
  auto c_ctx = CompilerContext(argc, argv);

  if (!c_ctx.init_success()) {
    print_help();
    return 1;
  }

  // Dump the compiler context to make sure things get set properly.
  std::cout << c_ctx << std::endl;

  // Use two vectors: one for translation units that are compiled,
  // And one for translation units that are already compiled.
  std::vector<fs::path> o_files;
  std::vector<fs::path> precompiled;

  // If this fails, the compiler will crash -> this is, unfortunately, desired,
  // as it cannot compile intermediate object code without access to the
  // system's temporary folder.
  temp_directory = fs::temp_directory_path();

  // Debug mode during parsing
  // yydebug = 1;

  // TODO: initialize llvm.
  // TODO: this predicates on the llvm stuff to be implemented, first, lol.

  // Set up the extension based on the compiler context.
  // Assume we're emitting binary, only change if we don't.
  auto ext = "o";

  if (c_ctx.dump_ast()) {
    // TODO: once dumping the ast is implemented, look at how to
    // represent this
    // If there's a gcc/llvm format specification and the specification is
    // implemented, then it should use the same extension.
    ext = "ast";
  } else if (c_ctx.emit_llvm()) {
    ext = "bc";
  } else if (c_ctx.emit_asm()) {
    ext = "s";
  }
  // In the future, this should be run in parallel, but for now it's fine.
  // (and flex/bison need to be dealt with to handle rentrant/threading)
  for (auto file : c_ctx.input_files()) {
    auto path = fs::path(file);
    std::cout << path.extension() << std::endl;
    if (path.extension() == ".eh") {
      // Compile the file under the assumption we're emitting
      // relocatable object code -> the compiler will be compiling everything it
      // needs to, to "TMP_FOLDER/src_file_name.o"

      // The division operator is overloaded to "join paths"
      auto o_file = temp_directory / path;
      // Replace the file extension to ".o"
      o_file.replace_extension(ext);

      // Process the file
      process_file(c_ctx, path);

      // Push the path of the temporary file so it can be retrieved for linking.
      o_files.push_back(o_file);
    } else {
      precompiled.push_back(file);
    }
  }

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

void print_help() {
  std::cout << "HELLO WORLD" << std::endl;
  assert(false && "TODO: implement print-help message");
}

// TODO: this should probably return an error code/result.
// TODO: This needs to use the Driver classes ->
// It's undecided whether the entire compiler state will be encapsulated
// yet, but this driver code could live in driver.hpp.
void process_file(CompilerContext const &ctx, const fs::path &file) {
  // Create the temporary file stub (it still has .eh)
  // This will get replaced depending on what exactly we're doing with it.
  //
  // The division operator is overloaded to "join paths"
  auto o_file = temp_directory / file;

  // Open the eh file
  // TODO: swap bison/flex to C++ and use the member class to take the ifstream.
  // For now and for testing the parser, just use std::fopen
  // auto in_file = std::ifstream(file, std::ios::in);
  // if (!in_file.is_open()) {
  //   // .. error code to here pls.
  //   std::cerr << "Could not open file: " << file << std::endl;
  //   return;
  // }

  auto fp = std::fopen(file.c_str(), "r");
  if (!fp) {
    std::cerr << "Could not open file: " << file << std::endl;
    return;
  }

  yyrestart(fp);
  yyparse();
  std::fclose(fp);
  // TODO: read up on how to check for errors from the parser.
  // (or if it just crashes, lol)
  // Avoid the crashes where possible -> and try to recover.
  // Bail out if it's an issue, since bison will also probably have to delete
  // the pointer. We don't want to delete it twice.

  // NOTE: technically, since asserts crash the program, the OS will just delete
  // the pointer and free up the memory anyway.
  // It's not particularly prudent to deconstruct everything.
  CLEANUP_TODO("Generate llvm ir from the AST.");

  CLEANUP_TODO("Handle llvm optimization.");

  // Check the error state and jump to bail if there's a problem.
  // At the moment, lol, there is no error reporting
  // This is TODO, but not absolutely necssary to implement just yet.
  if (ctx.dump_ast()) {
    // NOTE TO SELF: Look into how GCC/LLVM do this.

    CLEANUP_TODO("Implement dumping ast");
  } else if (ctx.emit_llvm()) {
    // LLVM uses .bc for bytecode.
    o_file.replace_extension("bc");

    CLEANUP_TODO("Implement dumping llvm")
  } else if (ctx.emit_asm()) {
    // I believe .s is what most assemblers expect.
    o_file.replace_extension("s");
    CLEANUP_TODO("Implement dumping asm")
  } else {
    // Replace the file extension to ".o"
    o_file.replace_extension("o");

    // Otherwise, emit binary.
    CLEANUP_TODO("Implement emitting the object binary.");
  }

bail:
  cleanup();
}

void cleanup() {
  if (!program) {
    return;
  }
  // Clear the ASTProgram pointer.
  delete program;
  program = nullptr;
}

// Utility fn for "ends_with" in case of no c++ 20.
bool ends_with(std::string_view target, std::string_view suffix) {
  auto len = suffix.length();
  int cmp_start = target.length() - len;
  if (cmp_start < 0)
    return false;

  // Truncate the stringview
  target.remove_prefix(cmp_start);

  assert(target.length() == suffix.length() &&
         "BUG: ends_with truncated target stringview does not match suffix "
         "length.");

  for (size_t i = 0; i < target.length(); ++i) {
    if (target[i] != suffix[i])
      return false;
  }

  return true;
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
