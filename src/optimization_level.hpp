#pragma once
#include <iostream>

// ** llvm's own OptimizationLevel enum will conflict with this one
// so it's easiest to just call the enum something different.
enum class OptLevel { Zero, One, Two, Three, S, Z };
// See compiler_context.cpp for implementation.
std::ostream &operator<<(std::ostream &out, OptLevel const &level);

// -On = None
// -Os = smallsize
// -Oz = minsize
enum class SizeOpt { None, SmallSize, Minsize };

SizeOpt to_size_opt(OptLevel o);
