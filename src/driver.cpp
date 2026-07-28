#include "driver.hpp"
#include "lexer.h"
#include "location.hh"
#include "parser.hpp"

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/IR/Verifier.h>
#include <llvm/Passes/PassBuilder.h>
// If ever it is required to expose machinery for callbacks (logging, etc.)
// uncomment this and set it up -> it's wiring for things like
// -print-before-all, etc. (apparently)
// -it needs to be hooked up with PassInstrumentationCallbacks.
// #include <llvm/Passes/StandardInstrumentations.h>
#pragma GCC diagnostic pop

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

bool LlvmIrDriver::generate_ir() {
  // Right now, there -are- no explicit error/warning codes implemented.
  // The codegen just crashes/fails with malformed programs and bugs.
  // --These are TODO, along with debug information.
  m_ast->codegen(m_llvm_ctx);
  // verifyModule returns -true- on a malformed module.
  m_generated = !verifyModule(m_llvm_ctx.mod(), &errs());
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

// TODO: these should all assert m_ready
// --> it's an error to call finalize before m_ready is set--i.e. malformed
// construction.
// --> m_ready gets set when the Object constructor is called with ir and a
// path.
bool BinExporter::finalize() {
  assert(false && "TODO: implement binary export.");
}
bool TreeDumper::finalize() { assert(false && "TODO: implement tree export."); }
bool AsmExporter::finalize() { assert(false && "TODO: implement asm export."); }
bool LlExporter::finalize() {
  assert(false && "TODO: implement llvm ll export.");
}

bool LlvmFinalizer::finalize() {
  auto finalizer = [](auto &f) { return f.finalize(); };
  return std::visit(finalizer, m_finalizer);
}
