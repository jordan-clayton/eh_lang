#pragma once
#include "compiler_context.hpp"
#include <filesystem>
#include <vector>

namespace fs = std::filesystem;

int link_program(CompilerContext const &ctx,
                 const std::vector<fs::path> &object_files);
