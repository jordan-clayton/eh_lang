#include "compiler/optimization_level.hpp"
std::ostream &operator<<(std::ostream &out, OptLevel const &level) {
  switch (level) {
  case OptLevel::Zero:
    out << "O0";
    break;
  case OptLevel::One:
    out << "O1";
    break;
  case OptLevel::Two:
    out << "02";
    break;
  case OptLevel::Three:
    out << "O3";
    break;
  case OptLevel::S:
    out << "Os";
    break;
  case OptLevel::Z:
    out << "Oz";
    break;
  default:
    break;
  }
  return out;
}

SizeOpt to_size_opt(OptLevel o) {
  switch (o) {
    // This is "optimize-for-size" but SmallSize is quicker to type
    // and easier to think about.
  case OptLevel::S:
    return SizeOpt::SmallSize;
  case OptLevel::Z:
    return SizeOpt::Minsize;
  default:
    return SizeOpt::None;
  }
}
