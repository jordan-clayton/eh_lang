#pragma once
#include "ast.hpp"
#include "compiler_context.hpp"
// Note: this brings in a lot of llvm stuff :<
// (The optimize->finalize step of the pipeline will also bring in a
//  bunch of llvm stuff).
// -- I'm not quite sure where to bury the implementations stuff
//
// -- It -might- be best to set up a CompilerDriver class or functions
//    to keep all pipeline stuff in here
//    ** at least for now.
//
//    --> i.e. just import "driver.hpp" in main and let that be the
//        source of all program includes.
//
// -- Or: factor it out into an llvm-specific module.
#include "llvm_codegen_ctx.hpp"
#include "location.hh"
#include <cassert>
#include <filesystem>
#include <memory>
#include <optional>
#include <variant>

namespace fs = std::filesystem;
// Forward-declare the generated bison/flex classes to avoid circular imports.
namespace yy {
class Parser;
} // namespace yy

// *** TODO twice: remove this struct and refactor driver classes
//     to use the templated one.
// *** TODO: move to an errors.hpp with the errors namespace.
//     These can be generic "CompilationSuccess/Error/Result".
//
// I don't know where to put this yet.
// --> it could be factored into a templated result monad
//
// TODO: write a public method on the finalizer
// to consume it and put the outfile path -in-
// the LlvmSuccess cls.
//
// --> if it's not as crusty as I think it'll be,
//     consider doing the same consume-to-result
//     on the other driver classes.
//
// --> if bringing this monad to the other driver classes,
//     make generic during cleanup.
//
class LlvmSuccess {};
// Similarly this should hold an error code.
class LlvmError {};

// Truly, the "We have Rust at home" of classes.
class LlvmResult {
  std::variant<LlvmSuccess, LlvmError> m_result;

public:
  // NOTE: this -will- throw if it's LlvmError.
  // --> std::get_if returns ptr or null, but
  //     is_ok/is_err take care of the machinery.
  //
  // --> consider this to be more like "unwrap/expect".
  LlvmSuccess get_success() && {
    return std::move(std::get<LlvmSuccess>(m_result));
  }
  LlvmSuccess get_success() & = delete;

  LlvmError get_error() && { return std::move(std::get<LlvmError>(m_result)); }
  LlvmError get_error() & = delete;

  bool is_ok() { return std::holds_alternative<LlvmSuccess>(m_result); }
  bool is_err() { return std::holds_alternative<LlvmError>(m_result); }
};

// Reference:
// https://www.gnu.org/software/bison/manual/bison.html#A-Complete-C_002b_002b-Example

// This is a driver helper class to encapsulate the parsing
// and get global pointers out of the program.
// At the moment, this class definition is an expression of
//  - what - the architecture and implementation should look like
//    once it has been properly implemented.
//
// Since I don't know C++ very well, this should probably be expected to
// break. I'm aware of the existence of smart pointers/abstractions,
// but I don't know the quirks I have to work around to get what I want.
// (I miss Rust).
class ParserDriver {
  // The plan here is to expose a tack-arg to trace the parsing.
  // It is undecided whether to restructure the CC such that
  // a ParserDriver instance maps uniquely to anindex member of the input
  // files-->
  //    -CompilerContext may instead perform its own filtering over
  //    the input list and instead only expose compilation units to
  //    ParserDrivers.
  //    -Or, only the data that ParserDriver requires will be
  //     exposed--this is undecided.
  //    -(There are plans to make this compiler multithreaded,
  //      which complicates a tracing).
  fs::path m_file_path;
  bool m_trace_scanning = false;
  bool m_trace_parsing = false;
  std::unique_ptr<ASTStatementList> m_ast = nullptr;
  std::optional<int> m_scanner_res = std::nullopt;
  std::optional<int> m_parse_res = std::nullopt;
  yy::location m_location;
  // It's easier to just use the c flex api with a C++ bison parser
  // apparently.
  void *m_lexer;

  // I'm not sure whether these functions need to be public yet
  void scan_begin();
  void scan_end();

public:
  ParserDriver() = delete;
  // TODO: look at consuming at the call site instead of copying.
  // For now, this is fine and most likely required to get this to compile.
  ParserDriver(const fs::path &file_path, const bool &trace_scanning,
               const bool &trace_parsing)
      : m_file_path{file_path}, m_trace_scanning{trace_scanning},
        m_trace_parsing{trace_parsing}, m_location{} {}

  // This constructor may not survive.
  // The CompilerContext is a useful abstraction,
  // but until the input_files are properly filtered into
  // translation and execution units, this function will not behave as
  // expected.
  explicit ParserDriver(CompilerContext const &ctx, size_t idx) {
    auto infiles = ctx.input_files();
    assert(infiles.size() > idx && "Bad file index passed into parser.");
    m_file_path = infiles[idx];
  }

  void accept_ast_root(std::unique_ptr<ASTStatementList> root) {
    m_ast = std::move(root);
    // TODO: tracing/scanning flags.
  }

  void add_module(std::unique_ptr<ASTStatement> mod) {
    if (!m_ast) {
      m_ast = std::make_unique<ASTStatementList>(ASTStatementList({0, 0}));
    }
    m_ast->add_statement(std::move(mod));
  }

  // This function is to kickstart the parsing process
  // After parsing, should parsing go correctly,
  // the ParserDriver will have an AST and this returns true.
  //
  // Should the compilation fail, this returns false,
  // and the error code + location data will be stored in the parser.
  //
  // -- I believe the lexer can be cleaned up with:
  //    yy_delete_buffer(...)
  //    yylex_destroy(lexer/scanner/whatever I call the yy::lexer)
  //    or similar.
  bool parse();

  // TODO: Swap this to a DTO for the interim (and fix LlvmIRDriver)
  // I -think- this is how you express consume semantics
  // a la a rust (self) -> other function.
  // If not--this will need to be managed carefully.
  //
  // ** if the -name- needs to follow the AST, write a proxy object.
  // ** TODO: this should probably throw if the AST is null.
  // ** Still not sure-->the path could be taken in as an argument and
  //    be moved into different DTO proxies to follow the pipeline.
  std::unique_ptr<ASTStatement> consume_ast() && { return std::move(m_ast); }
  std::unique_ptr<ASTStatement> consume_ast() & = delete;

  auto scanner_error() const & -> const std::optional<int> {
    return m_scanner_res;
  }
  auto parser_error() const & -> const std::optional<int> {
    return m_parse_res;
  }
};

// TODO: look at factoring the remaining driver code into driver objects
// to hide the cruft. Something like a
// CodegenDriver interface and an LLVM implementation that
// takes the AST + the compiler-context to continue the compilation
// pipeline (and optimization).
//
// Similarly, think about classes for:
// Tree dumping, ASM/LLVM/Object Code emission
// -TreeDumper : base_class -> dump_tree()
// -Emitter : base_class -> emit()
// --- The don't necessarily need to be classes,
//     but it'll make future implementations easier.
// Linking can just remain a single function.
//
// Most of the driver code in main.cpp (which has yet to actually be
// implemented) can just be implemented in these classes, so that main can just
// be a series of object constructions and method calls
// that describe the pipeline.

class LlvmIrDriver {

  // This holds all of the relevant symbol tables and LLVM stuff
  // for driving the IR builder.
  LlvmCodegenCtx m_llvm_ctx;
  std::unique_ptr<ASTStatement> m_ast;

  // This mightn't remain, but this is a simple flag, in addition to error
  // codes, to prevent accidental IR re-generation and consumption without IR
  // generating.
  bool m_generated = false;

  bool generate_main();

  // TODO: error codes
public:
  LlvmIrDriver() = delete;
  // ** see above comments re: consuming the path and passing it around
  //    via DTO proxies.
  // --> These classes could be viewed as "transformers" that take in
  //     the DTO, process it accordingly and in-effect transform the DTO into
  //     a form required for the next stage of the pipeline.
  //     (This seems most easiest to follow, so consider this heavily pls).
  // ** debugging info should also be in the DTO if not using the
  // CompilerContext
  //
  // ** TODO: factory that takes in a DTO that holds both the AST and the file
  // path
  //
  // ** take the file path in and consume it instead of copying implicitly via
  // const ref.
  LlvmIrDriver(const fs::path &mod_name, std::unique_ptr<ASTStatement> ast,
               bool debug_symbols = false)
      : m_llvm_ctx{mod_name, debug_symbols}, m_ast{std::move(ast)} {
    // TODO: this has to check for null and bail out accordingly.
    // This class should -never- be constructed with a null ast;
    // so this can be an exception.
    //
    // Enforcing non-null with unique_ptr requires a lot of boilerplate.
  }

  // This should walk the tree and generate all the llvm codegen.
  // --> return true if it was successful.
  // --> false if not.
  // ** maybe don't use m_generated as a flag.
  bool generate_ir();

  LlvmIr extract_ir() & = delete;
  // Calling this will consume the LlvmIrDriver
  // and return the proxy object required for the next stage in the pipeline.
  //
  // Whoever owns the LlvmIrDriver should not try to touch it after it's
  // been moved.
  LlvmIr extract_ir() && {
    if (!m_generated) {
      // TODO: throw an actual exception--or decide on what to do.
      // --> this is just a stub.
      assert(false && "Tried to extract ir without generating it");
    }
    return std::move(m_llvm_ctx).extract_ir();
  };
};

class LlvmOptimizerDriver {
  LlvmIr m_ir;
  // For now this is all that's grabbed from the CompilerContext.
  // -- That may change once the CompilerContext gets more features added.
  OptLevel m_opt_lvl;

  bool m_optimized;

public:
  LlvmOptimizerDriver() = delete;
  LlvmOptimizerDriver(LlvmIr ir, CompilerContext ctx)
      : m_ir{std::move(ir)}, m_opt_lvl{ctx.optimization_level()} {}

  // Again, not sure if optimizing returns any error codes.
  // -- this has not yet been fully fleshed out.
  bool optimize();

  LlvmIr extract_ir() && {
    // again, this is mainly stub code so that I do not
    // forget to call the driver to do its job.
    // Proper error handling is TODO.
    if (!m_optimized) {
      assert(false && "Tried to extract ir without optimizing it.");
    }
    return std::move(m_ir);
  }
  LlvmIr extract_ir() & = delete;
};

// ** not sure yet--> maybe add std::err_code
// as a member.
// Right now, errors/warnings are shoved out right when they happen.
// --That's fine for now, but really difficult to manage.
// --> TODO: come back to this and clean up.
class BinExporter {
  LlvmIr m_ir;
  fs::path m_out_path;

public:
  BinExporter() = delete;
  BinExporter(LlvmIr ir, fs::path in_path)
      : m_ir{std::move(ir)}, m_out_path{std::move(in_path)} {
    m_out_path.replace_extension("o");
  }

  bool finalize();
};

// *** This isn't part of the finalizer.
// *** The tree needs to be dumped before consuming and generating IR.
class TreeDumper {
  std::unique_ptr<ASTStatement> m_ast;
  fs::path m_out_path;

public:
  TreeDumper() = delete;
  TreeDumper(std::unique_ptr<ASTStatement> ast, fs::path in_path)
      : m_ast{std::move(ast)}, m_out_path{std::move(in_path)} {
    // TODO: check what llvm uses for it's ast-dump.
    m_out_path.replace_extension("ast");
  }
  bool finalize();
};

class LlExporter {
  LlvmIr m_ir;
  fs::path m_out_path;

public:
  LlExporter() = delete;
  LlExporter(LlvmIr ir, fs::path in_path)
      : m_ir{std::move(ir)}, m_out_path{std::move(in_path)} {
    m_out_path.replace_extension("ll");
  }
  bool finalize();
};

// TODO: add this to the std::variant once the CompilerContext has been
// refactored. -c -emit-llvm combo is how to emit llvm bitcode.

class BitcodeExporter {
  LlvmIr m_ir;
  fs::path m_out_path;

public:
  BitcodeExporter() = delete;
  BitcodeExporter(LlvmIr ir, fs::path in_path)
      : m_ir{std::move(ir)}, m_out_path{std::move(in_path)} {
    m_out_path.replace_extension("bc");
  }
  bool finalize();
};

class AsmExporter {
  LlvmIr m_ir;
  fs::path m_out_path;

public:
  AsmExporter() = delete;
  AsmExporter(LlvmIr ir, fs::path in_path)
      : m_ir{std::move(ir)}, m_out_path{std::move(in_path)} {
    m_out_path.replace_extension("s");
  }

  bool finalize();
};

// *** TODO: if none of the classes in the std::variant union
//     actually meaningfully return true/false based on
//     the emission itself (and not file issues),
//     swap the signature to void
//     -OR-
//
//     ** We have Rust at home <3.
//     have the LlvmFinalizer return the Result class based
//     on the path taken in variant::finalize();
//
//
//
// Sum-type wrapper for Finalizing classes.
// -> because I am not keen on using another pointer for this.
// **concepts would be nice, but I believe they're in C++23.
// It doesn't really matter.
class LlvmFinalizer {
  std::variant<BinExporter, LlExporter, AsmExporter, BitcodeExporter>
      m_finalizer;

public:
  LlvmFinalizer(BinExporter b) : m_finalizer{std::move(b)} {}
  LlvmFinalizer(LlExporter l) : m_finalizer{std::move(l)} {}
  LlvmFinalizer(AsmExporter a) : m_finalizer{std::move(a)} {}
  LlvmFinalizer(BitcodeExporter b) : m_finalizer{std::move(b)} {}
  bool finalize();
  // TODO: add these methods on each of the classes in the variant.
  // Then implement here using std::visit.
  LlvmResult extract_result() &&;
  LlvmResult extract_result() & = delete;
};
