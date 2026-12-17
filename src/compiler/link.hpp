#pragma once
#include "common/ns_aliases.hpp"
#include "compiler/compiler_context.hpp"
#include <filesystem>
#include <vector>

int link_program(CompilerContext const &ctx,
                 const std::vector<fs::path> &object_files);
