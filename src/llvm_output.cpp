#include "llvm_output.hpp"
// I -think- this is all that's needed for these functions.
#include <llvm/Support/TargetSelect.h>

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
