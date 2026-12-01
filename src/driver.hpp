#pragma once
#include "ast.hpp"
// This transitively brings in OptimizationLevel
// ** if that changes in some fashion, just bring in optimization_level.hpp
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
#include "errors.hpp"
#include "llvm_codegen_ctx.hpp"
#include "location.hh"
#include "result.hpp"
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

// The ParseInput should be passed into
// LlvmIrDriver.
class ParseOutput {
  fs::path m_file_path;
  std::unique_ptr<ASTStatementList> m_ast;

public:
  // This shouldn't be default constructible.
  ParseOutput() = delete;
  ParseOutput(fs::path path, std::unique_ptr<ASTStatementList> ast)
      : m_file_path{std::move(path)}, m_ast{std::move(ast)} {}

  // Ideally this would be a case where I'd unpack a tuple, but
  // lol... that's not really a thing that's easy to spell out in C++.
  // ** i.e. just don't misuse these methods.
  auto consume_file_path() -> fs::path && { return std::move(m_file_path); }
  auto consume_ast() -> std::unique_ptr<ASTStatement> {
    return std::move(m_ast);
  }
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
  fs::path m_file_path;
  bool m_emit_warnings;
  // These should only really be exposed in a single-threaded context;
  // Multithreading will just screw up the emission to stdout.
  bool m_trace_scanning;
  bool m_trace_parsing;
  bool m_recording_manifest;
  std::unordered_map<std::string, std::string> m_manifest_subs{};
  std::unique_ptr<ASTStatementList> m_ast = nullptr;
  std::optional<errors::EhErrorLocated> m_error;
  yy::location m_location;
  // It's easier to just use the c flex api with a C++ bison parser
  // apparently.
  void *m_lexer;

  // I'm not sure whether these functions need to be public yet
  // ** they shouldn't be, and the function parse()
  // ** should early return to propagate the error.
  void scan_begin();
  // Since fclose can also cause errors when there's already
  // the first (likely parse) error, this is an intermediate function
  // that can be safely ignored on erroring out.
  int release_resources();
  void scan_end();
  // This is only called when there are errors during parsing;
  // it's a pain to spell out consume semantics, so this isn't
  // going to internally require additional moves.
  Result<ParseOutput, errors::EhCompilationError> error_out();

public:
  ParserDriver() = delete;
  ParserDriver(fs::path file_path, bool emit_warnings = false,
               bool trace_scanning = false, bool trace_parsing = false)
      : m_file_path{std::move(file_path)}, m_emit_warnings{emit_warnings},
        m_trace_scanning{trace_scanning}, m_trace_parsing{trace_parsing},
        m_recording_manifest{false}, m_location{} {}

  // This is assumed to be called rarely -- for warning emission during parsing.
  // TODO: remove this and keep the file-path encapsulated
  // -> the parser-code gets too gnarly.
  auto file_name() const -> const std::string {
    return m_file_path.filename().string();
  }

  // TODO: this is going to need to be more sophisticated once
  // manifest/imports are implemented.
  void accept_ast_root(std::unique_ptr<ASTStatementList> root) {
    m_ast = std::move(root);
  }

  auto recording_macro() const -> const bool { return m_recording_manifest; }

  // TODO: look into making this more robust once macro substitutions
  // are hammered out.
  void start_manifest_record() { m_recording_manifest = true; }
  void add_manifest(const std::string &key, const std::string &val) {
    m_manifest_subs[key] = val;
  }
  // TODO: this should use clearer syntax, follow llctx.
  // For now, just return nullptr if the key's not in the mapping.
  std::string *get_manifest(const std::string &key) {
    if (m_manifest_subs.find(key) == m_manifest_subs.end()) {
      return nullptr;
    }
    return &m_manifest_subs[key];
  }
  void stop_manifest_record() { m_recording_manifest = false; }

  // If it gets gnarly to have error object construction in parser.y
  // bury this in the implementation file and instead take in
  // the line, column, and message
  void set_parse_error(size_t line, size_t col);
  // The message for this gets consumed and passed -into- the error object to
  // own.
  void set_parse_error(size_t line, size_t col, std::string message);
  void set_semantic_error(size_t line, size_t col, errors::CompilerError type);
  void set_semantic_error(size_t line, size_t col, errors::CompilerError type,
                          std::string message);

  // Warnings just borrow messages.
  void emit_parse_warning(size_t line, size_t col,
                          const std::string &message) const;

  void add_module(std::unique_ptr<ASTStatement> mod) {
    if (!m_ast) {
      m_ast = std::make_unique<ASTStatementList>(ASTStatementList({0, 0}));
    }
    m_ast->add_statement(std::move(mod));
  }

  // Calling parse now produces the result directly,
  // consuming the ParserDriver to perform the computation.
  Result<ParseOutput, errors::EhCompilationError> parse() & = delete;
  // See implementation file.
  Result<ParseOutput, errors::EhCompilationError> parse() &&;
};

class LlvmIrDriver {
  // This holds all of the relevant symbol tables and LLVM stuff
  // for driving the IR builder.
  LlvmCodegenCtx m_llvm_ctx;
  std::unique_ptr<ASTStatement> m_ast;

  // This is only called internally as part of generate_ir()
  // so the driver ends up being consumed as a result.
  Result<LlvmIr, errors::EhCompilationError> generate_main();

  // This is also only called internally as part of generate_ir,
  // so the driver ends up being consumed as a result.
  Result<LlvmIr, errors::EhCompilationError>
  compose_error(errors::EhErrorLocated err);

public:
  LlvmIrDriver() = delete;
  LlvmIrDriver(fs::path mod_name, std::unique_ptr<ASTStatement> ast,
               bool debug_symbols = false, bool emit_warnings = false,
               SizeOpt size_opt = SizeOpt::None)
      : m_llvm_ctx{std::move(mod_name), debug_symbols, emit_warnings, size_opt},
        m_ast{std::move(ast)} {
    // It should never be possible to construct this with a null AST.
    assert(m_ast && "Invalid AST passed into LlvmIrDriver");
  }

  LlvmIrDriver(ParseOutput out, bool debug_symbols = false,
               bool emit_warnings = false, SizeOpt size_opt = SizeOpt::None)
      : m_llvm_ctx{std::move(out.consume_file_path()), debug_symbols,
                   emit_warnings, size_opt},
        m_ast{std::move(out.consume_ast())} {
    // Take ownership of the ParseOutput and drop it
    // at the end of the constructor.
    auto o = std::move(out);
    assert(m_ast && "Invalid AST passed into LlvmIrDriver");
  };

  // These perform the codegen and propagate any possible errors.
  Result<LlvmIr, errors::EhCompilationError> generate_ir() & = delete;
  Result<LlvmIr, errors::EhCompilationError> generate_ir() &&;
};

class LlvmOptimizerDriver {
  LlvmIr m_ir;
  // For now this is all that's grabbed from the CompilerContext.
  // -- That may change once the CompilerContext gets more features added.
  OptLevel m_opt_lvl;

public:
  LlvmOptimizerDriver() = delete;
  // Maybe just take in the compiler context.
  LlvmOptimizerDriver(LlvmIr ir, CompilerContext ctx)
      : m_ir{std::move(ir)}, m_opt_lvl{ctx.optimization_level()} {}

  Result<LlvmIr, errors::EhCompilationError> optimize() & = delete;
  Result<LlvmIr, errors::EhCompilationError> optimize() &&;
};

// Since this compiler is more of an artifact than a serious production
// tool, it's not really appropriate to vendor a linker with it.

class BinExporter {
  // Ir now holds the file path
  // ** modify it in-place in the constructor.
  LlvmIr m_ir;
  fs::path m_out_path;
  bool m_flto;

public:
  BinExporter() = delete;
  // TODO: not sure whether to use
  // user tmp directory for the output.
  // ** if so, that's probably better to construct in here
  // Otherwise, take the path in as an arg.
  BinExporter(LlvmIr ir, bool flto = false)
      : m_ir{std::move(ir)}, m_flto{flto} {
    // Copy the infile path and replace the extension to create the outfile
    // path.
    m_out_path = fs::path(m_ir.in_file());
    m_out_path.replace_extension("o");
  }

  BinExporter(LlvmIr ir, fs::path out_path, bool flto = false)
      : m_ir{std::move(ir)}, m_out_path{std::move(out_path)}, m_flto{flto} {
    // Replace the extension for the output
    m_out_path.replace_extension("o");
  }

  Result<fs::path, errors::EhCompilationError> finalize() & = delete;
  Result<fs::path, errors::EhCompilationError> finalize() &&;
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
    // Replace the extension for the output
    m_out_path.replace_extension("ast");
  }

  // TODO: determine what to do about temporary output folders and such
  // ** the file path taken in is the source location and not the out location
  // TreeDumper(ParseOutput out)
  //     : m_ast{std::move(out.consume_ast())}, m_out_path{std::move(
  //                                                out.consume_file_path())} {
  //   // Consume the output -This will get dropped at the end
  //   // of the constructor.
  //   auto o = std::move(out);
  //   // Set the file path
  //   m_out_path.replace_extension("ast");
  // }

  Result<fs::path, errors::EhCompilationError> finalize() & = delete;
  Result<fs::path, errors::EhCompilationError> finalize() &&;
};

class LlExporter {
  LlvmIr m_ir;
  fs::path m_out_path;

public:
  LlExporter() = delete;
  LlExporter(LlvmIr ir) : m_ir{std::move(ir)} {
    // Copy the infile's path.
    m_out_path = fs::path(m_ir.in_file());
    // Then replace its output path
    m_out_path.replace_extension("ll");
  }

  LlExporter(LlvmIr ir, fs::path out_path)
      : m_ir{std::move(ir)}, m_out_path{std::move(out_path)} {
    // Replace the extension for the output
    m_out_path.replace_extension("ll");
  }

  Result<fs::path, errors::EhCompilationError> finalize() & = delete;
  Result<fs::path, errors::EhCompilationError> finalize() &&;
};

class BitcodeExporter {
  LlvmIr m_ir;
  fs::path m_out_path;

public:
  BitcodeExporter() = delete;
  BitcodeExporter(LlvmIr ir) : m_ir{std::move(ir)} {
    // Copy the file path.
    m_out_path = fs::path(m_ir.in_file());
    m_out_path.replace_extension("bc");
  }

  BitcodeExporter(LlvmIr ir, fs::path out_path)
      : m_ir{std::move(ir)}, m_out_path{std::move(out_path)} {
    // Replace the extension for the output
    m_out_path.replace_extension("bc");
  }

  Result<fs::path, errors::EhCompilationError> finalize() & = delete;
  Result<fs::path, errors::EhCompilationError> finalize() &&;
};

class AsmExporter {
  LlvmIr m_ir;
  fs::path m_out_path;

public:
  AsmExporter() = delete;
  AsmExporter(LlvmIr ir) : m_ir{std::move(ir)} {
    m_out_path = fs::path(m_ir.in_file());
    m_out_path.replace_extension("s");
  }

  AsmExporter(LlvmIr ir, fs::path out_path)
      : m_ir{std::move(ir)}, m_out_path{std::move(out_path)} {
    // Replace the extension for the output
    m_out_path.replace_extension("s");
  }

  Result<fs::path, errors::EhCompilationError> finalize() & = delete;
  Result<fs::path, errors::EhCompilationError> finalize() &&;
};

// Treedumper gets finalized earlier than the rest of these;
// they all operate on llvm IR.
class LlvmFinalizer {
  std::variant<BinExporter, LlExporter, AsmExporter, BitcodeExporter>
      m_finalizer;

public:
  LlvmFinalizer(BinExporter b) : m_finalizer{std::move(b)} {}
  LlvmFinalizer(LlExporter l) : m_finalizer{std::move(l)} {}
  LlvmFinalizer(AsmExporter a) : m_finalizer{std::move(a)} {}
  LlvmFinalizer(BitcodeExporter b) : m_finalizer{std::move(b)} {}
  Result<fs::path, errors::EhCompilationError> finalize() & = delete;
  Result<fs::path, errors::EhCompilationError> finalize() &&;
};
