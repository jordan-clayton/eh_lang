#include "compiler/driver.hpp"
#include "parser/lexer.h"
#include "parser/location.hh"
#include "parser/parser.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/LegacyPassManager.h>
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
// If ever it is required to expose machinery for callbacks (logging, etc.)
// uncomment this and set it up -> it's wiring for things like
// -print-before-all, etc. (apparently)
// -it needs to be hooked up with PassInstrumentationCallbacks.
// #include <llvm/Passes/StandardInstrumentations.h>
#pragma GCC diagnostic pop

// Using this for bad files
// Not sure how much additional fs information is needed to be useful when
// dumping the ast.
#include <fstream>

// This is highly unlikely to remain.
#define FILE_ERROR -128

using namespace llvm;
using namespace errors;

Result<ParseOutput, EhCompilationError> ParserDriver::error_out() {
  // Release resources first --
  // This is not 100% necessary since the OS -should- be cleaning up resources,
  // but in case it doesn't, this will prevent memory leaks.

  // If there's -also- a problem with fclose, it'll be hit after the user fixes
  // their program.
  release_resources();
  // Create the result here.
  auto err = EhCompilationError::from_located(std::move(m_error).value(),
                                              m_file_path.string());

  return Result<ParseOutput, EhCompilationError>::Err(std::move(err));
}

Result<ParseOutput, EhCompilationError> ParserDriver::parse() && {
  // Open up the input file and set up the scanner.
  // Sets m_scanner_res if there's a nonzero exit code.
  scan_begin();
  // If scanner initialization fails, then just
  // bail out early.
  if (m_error) {
    // Since the ParserDriver is already rvalue reference,
    // error_out hasn't been made to require std::moving(*this),
    // because that's... bananas.
    // ** it's a private member function, so if there are any problems,
    //    I've written something incorrectly.
    return error_out();
  }

  auto fp = m_file_path.string();
  m_location.initialize(&fp);
  yy::Parser parser(m_lexer, m_location, *this);
  // NOTE: this stub code -will not work- until the lexing and parsing
  // has been fully swapped over to the C++ api.
  parser.set_debug_level(m_trace_parsing);
  // Upon successfully parsing, the AST will exist within
  // this class instance.
  // ** it is assumed that the parser will have already
  //    set the error if there's an error.
  auto parse_res = parser.parse();

  if (m_error)
    return error_out();

  // This is an unspecified parsing error
  if (parse_res != 0) {
    auto eh_error = EhError(CompilerError::Unspecified);
    m_error = EhErrorLocated(std::move(eh_error), 0, 0);
    return error_out();
  }
  scan_end();
  // Handle any final errors with closing the file.

  if (m_error) {
    return error_out();
  }

  // Also, assert that the AST was set properly and that the invariant is upheld
  // A program root has to be ASTStatementlist.
  assert(m_ast && "AST not set during parsing.");
  assert(m_ast->type() == ASTType::ASTStatementList &&
         "Program type invariant broken, fix the grammar.");

  // SUCCESS, prepare the AST + file-path package and
  // return it as OK.
  auto out = ParseOutput(std::move(m_file_path), std::move(m_ast));
  return Result<ParseOutput, EhCompilationError>::Ok(std::move(out));
}

void ParserDriver::scan_begin() {
  yylex_init(&m_lexer);
  yyset_debug(m_trace_scanning, m_lexer);

  auto file = std::fopen(m_file_path.c_str(), "r");

  // The extra message may be unnecessary, but
  // keep it for now just in-case.
  if (!file) {
    std::string err_str{"Failed to open file:"};
    err_str += m_file_path.string() + "\n";

    // Get the error code from errno.
    auto eh_error = EhError(ec_from_errno(), std::move(err_str));
    // Move it into an EhErrorLocated; since the file's not open yet, set line
    // and col to 0, 0
    // ** this should generally be recognized by the program as "out of file"
    m_error = EhErrorLocated(std::move(eh_error), 0, 0);
    return;
  }

  yyset_in(file, m_lexer);
}

int ParserDriver::release_resources() {
  FILE *fp = yyget_in(m_lexer);

  auto closed = std::fclose(fp);

  // Thsis function always returns 0, so there's no point in trying to
  // guard against it.
  // It should always be deleted before checking fclose though.
  yylex_destroy(m_lexer);
  return closed;
}

void ParserDriver::scan_end() {
  auto closed = release_resources();
  // If the file wasn't closed properly for some reason,
  // set up the error code
  //
  // The parse routine will check the error code before propagating the result.
  // If the file itself does not close properly, there's a major issue
  // and the rest of the pipeline is highly unlikely to complete successfully.
  if (closed != 0) {
    std::string err_str{"Failed to close file:"};
    err_str += m_file_path.string() + "\n";

    // Get the error code from errno.
    auto eh_error = EhError(ec_from_errno(), std::move(err_str));
    // Move it into an EhErrorLocated; since the file's not open yet, set line
    // and col to 0, 0
    // ** this should generally be recognized by the program as "out of file"
    m_error = EhErrorLocated(std::move(eh_error), 0, 0);
  }
}

void ParserDriver::set_parse_error(size_t line, size_t col,
                                   std::string message) {
  auto eh_error = EhError(CompilerError::Syntax, std::move(message));
  m_error = EhErrorLocated(std::move(eh_error), line, col);
}

void ParserDriver::set_parse_error(size_t line, size_t col) {
  auto eh_error = EhError(CompilerError::Syntax);
  m_error = EhErrorLocated(std::move(eh_error), line, col);
}

void ParserDriver::set_semantic_error(size_t line, size_t col,
                                      errors::CompilerError type) {
  auto eh_error = EhError(std::move(type));
  m_error = EhErrorLocated(std::move(eh_error), line, col);
}

void ParserDriver::set_semantic_error(size_t line, size_t col,
                                      errors::CompilerError type,
                                      std::string message) {
  auto eh_error = EhError(std::move(type), std::move(message));
  m_error = EhErrorLocated(std::move(eh_error), line, col);
}

// There's too much information leaking to parser.y,
// so prefer using this delegate method.
void ParserDriver::emit_parse_warning(size_t line, size_t col,
                                      const std::string &message) const {
  if (!m_emit_warnings)
    return;
  emit_warning(m_file_path.filename().string(), line, col, message);
}

Result<LlvmIr, EhCompilationError> LlvmIrDriver::generate_main() {
  // The implementation for this is currently in ast_llvm.cpp
  // --> if targeting other build targets,
  //     factor the function signature into another header
  //     **to conditionally-compile based on other build
  //     targets/implementations.
  //
  // TODO: fix generate main entry point to return a proper error.
  // ** it's location is 0, 0, but it needs to have better error information to
  // propagate.
  auto ok = generate_main_entry_point(m_llvm_ctx);
  if (!ok) {
    assert(false && "TODO: Handle error on invalid main shim.");
  }

  // Finalize the debug information if it exists
  if (m_llvm_ctx.has_debug()) {
    m_llvm_ctx.finalize_debug();
  }

  // Then extract the IR.
  auto ir = std::move(m_llvm_ctx).extract_ir();

  return Result<LlvmIr, EhCompilationError>::Ok(std::move(ir));
}

Result<LlvmIr, errors::EhCompilationError>
LlvmIrDriver::compose_error(errors::EhErrorLocated err) {
  auto path = std::move(m_llvm_ctx).extract_path();
  auto full_err =
      EhCompilationError::from_located(std::move(err), path.filename());
  return Result<LlvmIr, errors::EhCompilationError>::Err(std::move(full_err));
}

Result<LlvmIr, EhCompilationError> LlvmIrDriver::generate_ir() && {
  auto res = m_ast->codegen(m_llvm_ctx);
  if (res.is_err()) {
    return compose_error(std::move(res).err());
  }

  // verifyModule returns -true- on a malformed module.
  // ** this also needs to do something if it's malformed.
  auto malformed = verifyModule(m_llvm_ctx.mod(), &errs());

  // If the IR was generated properly and there -is- a main function
  // There needs to be an additional tiny "main" shim
  // that follows (and translates) libc main-function conventions.
  if (!malformed && m_llvm_ctx.has_main()) {
    // This has to finalize the debug information after generating the main
    // entry point.
    return generate_main();
  }

  // If -g is supplied (generate debug symbols), assume that
  // debugging information has been generated and needs to be finalized
  // before emitting.
  if (m_llvm_ctx.has_debug()) {
    m_llvm_ctx.finalize_debug();
  }

  // I don't think it's possible to create malformed IR if the error
  // implementation and grammar have been implemented properly.

  if (malformed) {
    // I think this should technically be invariant/caught earlier, but
    // until that's verified, treat it like a possible error.
    auto err = EhErrorLocated(
        EhError(CompilerError::Unspecified, "Malformed IR."), 0, 0);
    return compose_error(std::move(err));
  }

  // SUCCESS, we've got properly generated code without a main function
  // Prepare the IR and return the result
  auto ir = std::move(m_llvm_ctx).extract_ir();
  return Result<LlvmIr, EhCompilationError>::Ok(std::move(ir));
}

Result<LlvmIr, EhCompilationError> LlvmOptimizerDriver::optimize() && {
  LoopAnalysisManager lam;
  FunctionAnalysisManager fam;
  // Call graph optimization
  CGSCCAnalysisManager cgam;
  ModuleAnalysisManager mam;

  // I'm not 100% sure I'm initializing the passbuilder correctly,
  // but it apparently can do more if it knows the targetmachine and data
  // layout.
  // --I think the remaining stuff can be left as default?
  // --There's an additional legacy pass manager that'll be used
  //   when emitting the binary.
  PassBuilder pb = PassBuilder(m_ir.target_machine_raw());

  // Register analysis passes
  pb.registerModuleAnalyses(mam);
  pb.registerCGSCCAnalyses(cgam);
  pb.registerFunctionAnalyses(fam);
  pb.registerLoopAnalyses(lam);
  pb.crossRegisterProxies(lam, fam, cgam, mam);

  ModulePassManager mpm;
  // Set the optimization pipeline.
  // Note: O0 will do some correctness/lowering,
  // and if it becomes necessary to wire up logging/callbacks, O0 should still
  // run.

  switch (m_opt_lvl) {
  case OptLevel::Zero: {
    mpm = pb.buildPerModuleDefaultPipeline(OptimizationLevel::O0);
    break;
  }

  case OptLevel::One: {
    mpm = pb.buildPerModuleDefaultPipeline(OptimizationLevel::O1);
    break;
  }

  case OptLevel::Two: {
    mpm = pb.buildPerModuleDefaultPipeline(OptimizationLevel::O2);
    break;
  }

  case OptLevel::Three: {
    mpm = pb.buildPerModuleDefaultPipeline(OptimizationLevel::O3);
    break;
  }

    // NOTE: OptimizationLevel Os/Oz have been removed as of llvm23
    //  - For now, these will remain because they're familiar.
  case OptLevel::S: {
    mpm = pb.buildPerModuleDefaultPipeline(OptimizationLevel::O2);
    break;
  }

  case OptLevel::Z: {
    mpm = pb.buildPerModuleDefaultPipeline(OptimizationLevel::O2);
    break;
  }
  }

  // I'm not exactly sure how to see whether the optimization pass
  // caused any problems.
  // I think it's possible to add a Verifier pass?
  // Or rig up PassInstrumentationCallbacks.
  mpm.run(m_ir.mod(), mam);

  // For now, I think it's probably fine to just re-verify?
  // -- clean this up later after looking into error codes/handling proper.
  auto malformed = verifyModule(m_ir.mod(), &errs());

  // TODO: this -should- also most likely be an invariant.
  // but supposing it is the case that optimizing can somehow create malformed
  // IR, this should thus return an error.
  if (malformed) {
    assert(false &&
           "TODO: create an error for malformed ir created by the optimizer");
  }

  // Otherwise, we have well formed, optimized code, extract the llvm ir again
  // and pack it in the result.

  return Result<LlvmIr, EhCompilationError>::Ok(std::move(m_ir));
}

Result<fs::path, EhCompilationError> BinExporter::finalize() && {
  // The module already has a target machine and data layout before codegen
  // time. So there's no need to set that up again.

  std::error_code ec;

  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  auto dest = raw_fd_ostream(m_out_path.string(), ec, sys::fs::OF_None);

  // If there's an error code -- return from the function.
  if (ec) {

    // Create an error instance
    auto eh_err =
        EhError(std::move(ec), "Could not open file: " + m_out_path.string());

    // TODO: think about adding additional constructors to EhCompilationError
    // to make it easier/remove the need for the intermediary error struct.
    auto cmp_err = EhCompilationError(std::move(eh_err), std::move(m_out_path));

    return Result<fs::path, EhCompilationError>::Err(std::move(cmp_err));
  }

  // IF LTO is turned on, emit a bitcode file instead of an object file.
  // -- to my knowledge, fat-lto is elf-only and not cross platform.
  //    (which would have been ideal, but them's the breaks).
  if (m_flto) {
    WriteBitcodeToFile(m_ir.mod(), dest);
    return Result<fs::path, EhCompilationError>::Ok(std::move(m_out_path));
  }

  // Afaik this is the "modern" ObjectFile and target machine o_files
  // inherit from this.
  // **CGFT_ObjectFile is (might be?) deprecated.
  auto file_type = CodeGenFileType::ObjectFile;

  // Emitting a binary requires the legacy passmanager.
  legacy::PassManager pass;

  if (m_ir.target_machine_raw()->addPassesToEmitFile(pass, dest, nullptr,
                                                     file_type)) {

    // TODO: swap from unspecified to something more specific if...I think of
    // one.
    // ** maybe use an llvm-specific one?
    // For some reason add_passesToEmitFile only returns a flag.
    auto eh_err = EhError(CompilerError::Unspecified,
                          "The TargetMachine can't emit a file of this type.");

    auto cmp_err = EhCompilationError(std::move(eh_err), std::move(m_out_path));
    return Result<fs::path, EhCompilationError>::Err(std::move(cmp_err));
  }

  // legacy::PassManager::run returns true if any of the passes modify the
  // module. At this time I am unsure whether that is a problem (lol).
  // --but that's something that can be accounted for if a change indicates a
  // problem.
  //
  // *** if it encounters any of its own errors it'll print it out.
  // --I can't really hook into and control this.
  pass.run(m_ir.mod());
  dest.flush();

  return Result<fs::path, EhCompilationError>::Ok(std::move(m_out_path));
}

Result<fs::path, EhCompilationError> TreeDumper::finalize() && {

  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  std::ofstream dest(m_out_path);

  if (!dest.is_open()) {
    auto ec = ec_from_errno();

    // Create an error instance
    auto eh_err =
        EhError(std::move(ec), "Could not open file: " + m_out_path.string());

    // TODO: think about adding additional constructors to EhCompilationError
    // to make it easier/remove the need for the intermediary error struct.
    auto cmp_err = EhCompilationError(std::move(eh_err), std::move(m_out_path));

    return Result<fs::path, EhCompilationError>::Err(std::move(cmp_err));
  }

  // Otherwise, just dump the tree.
  // --> It's expected there shouldn't be any issue with the stream
  //     and if there are bugs in the node-printing, this will just crash
  //     (and need to be fixed).
  m_ast->print_node(0, dest);

  return Result<fs::path, EhCompilationError>::Ok(std::move(m_out_path));
}

// NOTE: see above -- most of this code is identical to the BinExporter
// -> They can probably be either combined into one class,
// -> or the export can be factored out into a single method.
Result<fs::path, EhCompilationError> AsmExporter::finalize() && {
  // The module already has a target machine and data layout before codegen
  // time. So there's no need to set that up again.

  std::error_code ec;

  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  auto dest = raw_fd_ostream(m_out_path.string(), ec, sys::fs::OF_None);

  // If there's an error code -- return from the function.
  // TODO: centralize the error reporting to happen at a single site.
  if (ec) {
    // Create an error instance
    auto eh_err =
        EhError(std::move(ec), "Could not open file: " + m_out_path.string());

    // TODO: think about adding additional constructors to EhCompilationError
    // to make it easier/remove the need for the intermediary error struct.
    auto cmp_err = EhCompilationError(std::move(eh_err), std::move(m_out_path));

    return Result<fs::path, EhCompilationError>::Err(std::move(cmp_err));
  }

  // Afaik this is the "modern" AssemblyFile and target machine o_files (asm)
  // inherit from this.
  // **CGFT_AssemblyFile is (might be?) deprecated.
  auto file_type = CodeGenFileType::AssemblyFile;

  // Emitting a binary requires the legacy passmanager.
  legacy::PassManager pass;

  if (m_ir.target_machine_raw()->addPassesToEmitFile(pass, dest, nullptr,
                                                     file_type)) {
    // TODO: swap from unspecified to something more specific if...I think of
    // one.
    // ** maybe use an llvm-specific one?
    // For some reason add_passesToEmitFile only returns a flag.
    auto eh_err = EhError(CompilerError::Unspecified,
                          "The TargetMachine can't emit a file of this type.");

    auto cmp_err = EhCompilationError(std::move(eh_err), std::move(m_out_path));
    return Result<fs::path, EhCompilationError>::Err(std::move(cmp_err));
  }

  // legacy::PassManager::run returns true if any of the passes modify the
  // module. At this time I am unsure whether that is a problem (lol).
  // --but that's something that can be accounted for if a change indicates a
  // problem.
  pass.run(m_ir.mod());
  dest.flush();

  // Otherwise, we're assumed to be good, return Ok
  return Result<fs::path, EhCompilationError>::Ok(std::move(m_out_path));
}

Result<fs::path, EhCompilationError> LlExporter::finalize() && {
  std::error_code ec;
  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  auto dest = raw_fd_ostream(m_out_path.string(), ec, sys::fs::OF_None);

  // If there's an error code -- return from the function.
  // TODO: centralize the error reporting to happen at a single site.
  if (ec) {
    // Create an error instance
    auto eh_err =
        EhError(std::move(ec), "Could not open file: " + m_out_path.string());

    // TODO: think about adding additional constructors to EhCompilationError
    // to make it easier/remove the need for the intermediary error struct.
    auto cmp_err = EhCompilationError(std::move(eh_err), std::move(m_out_path));

    return Result<fs::path, EhCompilationError>::Err(std::move(cmp_err));
  }

  //  Print out the ll file
  m_ir.mod().print(dest, nullptr);

  // If we get here, assume it's good and just return Ok
  return Result<fs::path, EhCompilationError>::Ok(std::move(m_out_path));
}

Result<fs::path, EhCompilationError> BitcodeExporter::finalize() && {
  std::error_code ec;
  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  auto dest = raw_fd_ostream(m_out_path.string(), ec, sys::fs::OF_None);

  // If there's an error code -- return from the function.
  if (ec) {
    // Create an error instance
    auto eh_err =
        EhError(std::move(ec), "Could not open file: " + m_out_path.string());

    // TODO: think about adding additional constructors to EhCompilationError
    // to make it easier/remove the need for the intermediary error struct.
    // For now it's fine.
    auto cmp_err = EhCompilationError(std::move(eh_err), std::move(m_out_path));

    return Result<fs::path, EhCompilationError>::Err(std::move(cmp_err));
  }

  // Emit the llvm bytecode.
  WriteBitcodeToFile(m_ir.mod(), dest);

  return Result<fs::path, EhCompilationError>::Ok(std::move(m_out_path));
}

Result<fs::path, EhCompilationError> LlvmFinalizer::finalize() && {
  auto finalizer = [](auto &f) { return std::move(f).finalize(); };
  return std::visit(finalizer, m_finalizer);
}
