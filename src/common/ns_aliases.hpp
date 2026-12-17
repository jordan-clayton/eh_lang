#pragma once
// This has to be here if aliasing std::filesystem.
#include <filesystem>
namespace fs = std::filesystem;

namespace llvm {
namespace sys {}
} // namespace llvm
namespace ll = llvm;
namespace llsys = ll::sys;
