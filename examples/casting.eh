\ This is mainly just to test whether the casting compiler extensions work
\ and produce correct code.

main(){
  auto a, b, c[3]; \ 3 is the final index - this is allocated size + 1

  \ c = [0, 1, 2, 3] -- set values to prevent the optimizer from scrubbing the array.
  for (a = 0; a < 4; ++a) {
    c[a] = a;
  } 

  b = c[2] + c[3]; \ should  be 5
  
  if ( b != 5 ) {
    printf("There's a bug in the implementation*n");
  }

  \ Test the casting.
  a = .Wrd(&c); \c[0]
  a += 8; \ (Assuming a 64 bit machine, this is an offset of 8 bytes , or one full word)
  b = .Ptr(a); \ (this is -expected- to be c[1]);

  if (*b != c[1]) { \ Technically b gets coerced into a pointer here by the dereference operator.
    printf("The casting doesn't work as expected.*n");
    printf("b: %ld, c[1]: %ld*n", *b, c[1]);
  } else {
    printf("First test seems correct.*n");
  }

  \ Since B is expected to hold an address put it -in- the array
  \ to coerce it into a word.

  c[1] = b; \ b = &c[1]

  a = *(.Ptr(c[1]) + 1); \ This -should- make it such that a = c[2] = 2;

  if ( a != c[2] ) {
    printf("Casting isn't actually working properly.*n");
    printf("a: %ld, c[2]: %ld, c[1]: %X &c[1]: %p*n", a, c[2], c[1], &c[1]);
  } else {
    printf("Second test seems correct.*n");
  }
  
  if ( (b != &c[1]) || (c[1] != &c[1]) ) {
    printf("Code isn't lowering as expected.*n");
    printf("b: %X, c[1]: %X, &c[1]: %X", b, c[1], &c[1]);
  } else {
    printf("Final test also seems correct.*n");
  }
}
