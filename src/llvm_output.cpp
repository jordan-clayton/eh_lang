#include "llvm_output.hpp"
// I -think- this is all that's needed for these functions.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#pragma GCC diagnostic ignored "-Wshadow"
#include <llvm/Support/TargetSelect.h>
#pragma GCC diagnostic pop

using namespace llvm;

// NOTE: this is a little unnecessary.
// -- There are specific methods for initializing per architecture and target,
//    so this can be made more efficient.
// -- For now, this is fine.
void initialize_llvm() {
  InitializeAllTargetInfos();
  InitializeAllTargets();
  InitializeAllTargetMCs();
  InitializeAllAsmParsers();
  InitializeAllAsmPrinters();
}
