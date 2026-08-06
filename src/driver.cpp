#include "driver.hpp"
#include "lexer.h"
#include "location.hh"
#include "parser.hpp"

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
#include <cerrno>
#include <fstream>

// This is highly unlikely to remain.
#define FILE_ERROR -128

using namespace llvm;

bool ParserDriver::parse() {
  // Open up the input file and set up the scanner.
  // Sets m_scanner_res if there's a nonzero exit code.
  scan_begin();
  // If scanner initialization fails, then just
  // bail out early.
  if (m_scanner_res && m_scanner_res != 0) {
    return false;
  }

  auto fp = m_file_path.string();
  m_location.initialize(&fp);
  yy::Parser parser(m_lexer, m_location, *this);
  // NOTE: this stub code -will not work- until the lexing and parsing
  // has been fully swapped over to the C++ api.
  parser.set_debug_level(m_trace_parsing);
  // Upon successfully parsing, the AST will exist within
  // this class instance.
  m_parse_res = parser.parse();
  scan_end();
  return m_parse_res == 0 && m_scanner_res == 0;
}

void ParserDriver::scan_begin() {
  yylex_init(&m_lexer);
  yyset_debug(m_trace_scanning, m_lexer);

  auto file = std::fopen(m_file_path.c_str(), "r");
  if (!file) {
    // TODO: clean up later.
    std::string err_str{"Failed to open file:"};
    err_str += m_file_path.string() + "\n";
    // Perror here so that errno doesn't get clobbered.
    std::perror(err_str.c_str());
    m_scanner_res = FILE_ERROR;
    return;
  }

  yyset_in(file, m_lexer);
}

void ParserDriver::scan_end() {
  FILE *fp = yyget_in(m_lexer);
  // TODO: clobbering isn't ideal
  // --If this ends up being a genuine issue, consider a message queue.
  m_scanner_res = std::fclose(fp);
  if (m_scanner_res != 0) {
    std::string err_str{"Failed to close file:"};
    err_str += m_file_path.string() + "\n";
    std::perror(err_str.c_str());
  }

  m_scanner_res = yylex_destroy(m_lexer);
  if (m_scanner_res && m_scanner_res != 0) {
    std::perror("Failed to deconstruct lexer.");
  }
}

bool LlvmIrDriver::generate_main() {
  // The implementation for this is currently in ast_llvm.cpp
  // --> if targeting other build targets,
  //     factor the function signature into another header
  //     **to conditionally-compile based on other build
  //     targets/implementations.
  m_generated = generate_main_entry_point(m_llvm_ctx);
  return m_generated;
}

bool LlvmIrDriver::generate_ir() {
  // Right now, there -are- no explicit error/warning codes implemented.
  // The codegen just crashes/fails with malformed programs and bugs.
  // --These are TODO, along with debug information.
  m_ast->codegen(m_llvm_ctx);
  // verifyModule returns -true- on a malformed module.
  m_generated = !verifyModule(m_llvm_ctx.mod(), &errs());

  // If the IR was generated properly and there -is- a main function
  // There needs to be an additional tiny "main" shim
  // that follows (and translates) libc main-function conventions.
  if (m_generated && m_llvm_ctx.has_main()) {
    generate_main();
  }

  // If -g is supplied (generate debug symbols), assume that
  // debugging information has been generated and needs to be finalized
  // before emitting.
  if (m_llvm_ctx.has_debug()) {
    m_llvm_ctx.finalize_debug();
  }
  return m_generated;
}

bool LlvmOptimizerDriver::optimize() {
  // I think that O0 just skips optimizing entirely?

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
    // --I am annoyed by this, but the reasoning is well justified and I assume
    //   this will be explicitly documented at the point of stable release.
    //
    // --Size is now expected to be done at the function level:
    //   fn -> addFnAttr(Attribute::OptimizeForSize) roughly Os
    //   fn -> addFnAttr(Attribute::MinSize) roughly Oz
    //
    // --Older versions of llvm (17-22) will still have Os/Oz, but
    //   might as well lay the groundwork in place to migrate this.
    //
    //
    // ** I have yet to decide whether I want to retain OptLevel::Os/Oz;
    //    or adopt the explicit size flags minsize/optsize per:
    //    https://github.com/llvm/llvm-project/pull/191363
    //
    // ** for now, these are just going to set the speed to O2, like Os/Oz
    //    already do.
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
  m_optimized = !verifyModule(m_ir.mod(), &errs());
  return m_optimized;
}

bool BinExporter::finalize() {
  // The module already has a target machine and data layout before codegen
  // time. So there's no need to set that up again.

  std::error_code ec;

  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  auto dest = raw_fd_ostream(m_out_path.string(), ec, sys::fs::OF_None);

  // If there's an error code -- return from the function.
  // TODO: centralize the error reporting to happen at a single site.
  if (ec) {
    errs() << "Could not open file: " << m_out_path.string()
           << " Error: " << ec.message() << "\n";
    return false;
  }

  // Afaik this is the "modern" ObjectFile and target machine o_files inherit
  // from this.
  // **CGFT_ObjectFile is (might be?) deprecated.
  auto file_type = CodeGenFileType::ObjectFile;

  // Emitting a binary requires the legacy passmanager.
  legacy::PassManager pass;

  if (m_ir.target_machine_raw()->addPassesToEmitFile(pass, dest, nullptr,
                                                     file_type)) {
    errs() << "The TargetMachine can't emit a file of this type.\n";
    return false;
  }

  // legacy::PassManager::run returns true if any of the passes modify the
  // module. At this time I am unsure whether that is a problem (lol).
  // --but that's something that can be accounted for if a change indicates a
  // problem.
  pass.run(m_ir.mod());
  dest.flush();
  return true;
}

// NOTE: this cannot be fully implemented until method overloading is added
// to the AST -> print_node().
bool TreeDumper::finalize() {

  // TODO: figure out -what- to do here.
  // -> it's a lot of work to implement an error class -just- for an error code.
  // errno is POSIX only, so it's not the most portable
  // std::error_code ec;

  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  std::ofstream dest(m_out_path);

  // If there's an error code -- return from the function.
  // TODO: centralize the error reporting to happen at a single site.
  if (!dest.is_open()) {
    // -> I probably -shouldn't- be using llvm's errs() sink, but
    // for now it's fine.
    errs() << "Could not open file: " << m_out_path.string()
           << " Error: " << std::strerror(errno) << "\n";
    return false;
  }

  // Otherwise, just dump the tree.
  m_ast->print_node(0, dest);
  return true;
}

// NOTE: see above -- most of this code is identical to the BinExporter
// -> They can probably be either combined into one class,
// -> or the export can be factored out into a single method.
bool AsmExporter::finalize() {
  // The module already has a target machine and data layout before codegen
  // time. So there's no need to set that up again.

  std::error_code ec;

  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  auto dest = raw_fd_ostream(m_out_path.string(), ec, sys::fs::OF_None);

  // If there's an error code -- return from the function.
  // TODO: centralize the error reporting to happen at a single site.
  if (ec) {
    errs() << "Could not open file: " << m_out_path.string()
           << " Error: " << ec.message() << "\n";
    return false;
  }

  // Afaik this is the "modern" AssemblyFile and target machine o_files (asm)
  // inherit from this.
  // **CGFT_AssemblyFile is (might be?) deprecated.
  auto file_type = CodeGenFileType::AssemblyFile;

  // Emitting a binary requires the legacy passmanager.
  legacy::PassManager pass;

  if (m_ir.target_machine_raw()->addPassesToEmitFile(pass, dest, nullptr,
                                                     file_type)) {
    errs() << "The TargetMachine can't emit a file of this type.\n";
    return false;
  }

  // legacy::PassManager::run returns true if any of the passes modify the
  // module. At this time I am unsure whether that is a problem (lol).
  // --but that's something that can be accounted for if a change indicates a
  // problem.
  pass.run(m_ir.mod());
  dest.flush();
  return true;
}

bool LlExporter::finalize() {
  std::error_code ec;
  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  auto dest = raw_fd_ostream(m_out_path.string(), ec, sys::fs::OF_None);

  // If there's an error code -- return from the function.
  // TODO: centralize the error reporting to happen at a single site.
  if (ec) {
    errs() << "Could not open file: " << m_out_path.string()
           << " Error: " << ec.message() << "\n";
    return false;
  }

  //  Print out the ll file
  m_ir.mod().print(dest, nullptr);
  return true;
}

bool BitcodeExporter::finalize() {
  std::error_code ec;
  // I'm not sure what sys::fs::OF_None is for--TODO: look this up.
  auto dest = raw_fd_ostream(m_out_path.string(), ec, sys::fs::OF_None);

  // If there's an error code -- return from the function.
  // TODO: centralize the error reporting to happen at a single site.
  if (ec) {
    errs() << "Could not open file: " << m_out_path.string()
           << " Error: " << ec.message() << "\n";
    return false;
  }

  // Emit the llvm bytecode.
  WriteBitcodeToFile(m_ir.mod(), dest);
  return true;
}

bool LlvmFinalizer::finalize() {
  auto finalizer = [](auto &f) { return f.finalize(); };
  return std::visit(finalizer, m_finalizer);
}

LlvmResult LlvmFinalizer::extract_result() && {
  assert(false && "TODO: implement extract_result");
}
