#include "codegen/llvm_init.hpp"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/MC/TargetRegistry.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Target/TargetMachine.h>
#include <llvm/Target/TargetOptions.h>
#include <llvm/TargetParser/Host.h>
#include <llvm/TargetParser/Triple.h>
// This, I believe, is for the llvm::errors() stream object.
#include <llvm/Support/raw_ostream.h>
#pragma GCC diagnostic pop
#include <string>

namespace llvm_init {
static ll::Triple triple;
static const ll::Target *target = nullptr;

// Also, just store DataLayout here, I don't think targetMachine actually needs
// to live much longer than initialization.

// NOTE: this is a little unnecessary.
// -- There are specific methods for initializing per architecture and target,
//    so this can be made more efficient.
// -- For now, this is fine.
// TODO: refactor this to take in the compiler-context once there are flags
//       exposed to modify the machine target triple.
void initialize_llvm() {
  ll::InitializeAllTargetInfos();
  ll::InitializeAllTargets();
  ll::InitializeAllTargetMCs();
  ll::InitializeAllAsmParsers();
  ll::InitializeAllAsmPrinters();

  triple = ll::Triple(llsys::getDefaultTargetTriple());
  std::string error;
  target = ll::TargetRegistry::lookupTarget(triple, error);

  // Perhaps this should have some sort of sentinel/data value,
  // or return a boolean indicating success/failure
  // so that the pipeline can be halted.
  if (!target) {
    // TODO: call errors::emit_error
    ll::errs() << "Failed to look up machine target:" << error << "\n";

    // For now, halt on this error--the compilation pipline should not move
    // forward if there's no target.
    exit(1);
  }
}

const ll::Triple &get_target_triple() { return triple; }
const ll::Target &get_target() { return *target; }
} // namespace llvm_init
