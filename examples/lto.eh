main() {
  auto a, b;
  \ This simple function should be expected to
  \ be optimized to just return the actual constant,
  \ rather than do the full arithmetic.

  a = 4;
  b = 2;

  return ( square(a) + square(b) ); \ This should hopefully become "return 20"
}
