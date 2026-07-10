#include "ast.hpp"
#include "compiler_context.hpp"
#include "link.hpp"
#include <cassert>
#include <filesystem>
#include <iostream>
#include <vector>

namespace fs = std::filesystem;

static const auto VERSION = "0.0.1";

void print_help();
void cleanup();
bool ends_with(std::string_view target, std::string_view suffix);

// NOTE: tmp_path is only used when emitting object code.
// -> if ever needing this function elsewhere and not emitting object code
// just supply nullptr
void process_file(const CompilerContext &ctx, std::string_view file,
                  const fs::path *const tmp_path);

extern int yyparse(void);

extern ASTProgram *program;

int main(int argc, char **argv) {
  // This will automatically parse the arguments passed into the compiler.
  auto c_ctx = CompilerContext(argc, argv);

  if (!c_ctx.init_success()) {
    print_help();
    return 1;
  }

  // Dump the compiler context to make sure things get set properly.
  std::cout << c_ctx << std::endl;

  std::vector<fs::path> o_files;

  // If this fails, the compiler will crash -> this is, unfortunately, desired,
  // as it cannot compile intermediate object code without access to the
  // system's temporary folder.
  auto path = fs::temp_directory_path();

  // TODO: initialize llvm.
  // TODO: this predicates on the llvm stuff to be implemented, first, lol.

  // In the future, this should be run in parallel, but for now it's fine.
  // (and flex/bison need to be dealt with to handle rentrant/threading)
  for (auto file : c_ctx.input_files()) {
    if (ends_with(file, ".eh")) {
      // Compile the file under the assumption we're emitting
      // relocatable object code -> the compiler will be compiling everything it
      // needs to, to "TMP_FOLDER/src_file_name.o"

      // The division operator is overloaded to "join paths"
      auto o_file = path / file;
      // Replace the file extension to ".o"
      o_file.replace_extension("o");

      // Process the file
      process_file(c_ctx, file, &o_file);

      // Push the path of the temporary file so it can be retrieved for linking.
      o_files.push_back(o_file);
    } else {
      o_files.push_back(file);
    }
  }

  // If we're only emitting assembly/llvm ir,
  // they're going to be emitted into the pwd when the compiler is called.
  if (c_ctx.emit_asm() || c_ctx.emit_llvm()) {
    return 0;
  }

  // Otherwise, we have ofiles
  // -> send the ofiles off to the linker and make a prayer
  // (In effect, this function just calls cc with all the o files)
  return link_program(c_ctx, o_files);
}

void print_help() {
  std::cout << "HELLO WORLD" << std::endl;
  assert(false && "TODO: implement print-help message");
}

// TODO: this should probably return an error code/result.
void process_file(CompilerContext const &ctx, std::string_view file,
                  const fs::path *const tmp_path) {
  // Open the file

  // Set yyin
  // TODO: implement preprocessor
  yyparse();

  // TODO: read up on how to check for errors from the parser.
  // (or if it just crashes, lol)
  // Avoid the crashes where possible -> and try to recover.
  // Bail out if it's an issue, since bison will also probably have to delete
  // the pointer. We don't want to delete it twice.

  // TODO: generate llvm ir

  // TODO: optimization pass

  // TODO: REMOVE ALL THE CALLS TO CLEANUP EXCEPT FOR THE LAST.
  // Check the error state and jump to bail if there's a problem.
  if (ctx.dump_ast()) {
    cleanup();
    assert(false && "TODO: implement dumping ast");
  }
  // emitting llvm vs asm vs binary should be mutually exclusive.
  else if (ctx.emit_llvm()) {
    cleanup();
    assert(false && "TODO: implement dumping llvm");
  } else if (ctx.emit_asm()) {
    cleanup();
    assert(false && "TODO: implement dumping asm");
  } else {
    if (!tmp_path) {
      // This should do something along the lines of setting an error code and
      // then bail out..
      cleanup();
      assert(false && "TODO: implement error path for nullptr in tmp_path for "
                      "object code compilation");
    }
    cleanup();
    // Otherwise, emit binary.
    assert(false && "TODO: implement emitting the object binary");
  }

bail:
  cleanup();
}

void cleanup() {
  // Clear the ASTProgram pointer.
  delete program;
  program = nullptr;
}

// Utility fn for "ends_with" in case of no c++ 20.
bool ends_with(std::string_view target, std::string_view suffix) {
  auto len = suffix.length();
  auto cmp_start = target.length() - len;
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
