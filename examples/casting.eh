\ getOrInsertFunction isn't actually capable of linking functions
\ that are used before they're declared.
\ This is actually correct within Eh's semantics, but the
\ linker won't actually print out the correct name due to mangling.
\ ** This may be something to address, but it's fairly easy to follow.
no_casting(){
  auto a, b, c[3]; \ 3 is the final index - this is allocated size + 1

  \ c = [0, 1, 2, 3] -- set values to prevent the optimizer from scrubbing the array.
  for (a = 0; a < 4; ++a) {
    c[a] = a;
  } 

  b = c[2] + c[3]; \ should  be 5
  
  if ( b != 5 ) {
    printf("There's a bug in the implementation*n");
  }

  a = &c; \ coerced to word.
  a += 1; \ This is expecting explicit pointer arithmetic, but will only work once pointer
          \ tracking is implemented.
  b = a;  \ ^^ Same thing

  if (*b != c[1]) { \ Technically b gets coerced into a pointer here by the dereference operator anyway.
    \ b is expected to segfault until pointer tracking is implemented.
    printf("Invalid addresses.*n");
    printf("b: %X, *b: %X, c[1]: %X, &c[1]: %X, &c[0]*n",b, *b, c[1], &c[1], &c);
  } else {
    printf("First test holds -- if pointer tracking isn't implemented, this is strange.*n");
  }

  c[1] = b; \ This should hold for equality once pointer-tracking is implemented.
            \ If this somehow holds without it, I'm -clearly- overthinking things.

  a = *(c[1] + 1); \ This is expected to never hold.
                   \ Per the code in main, this -should- be a = c[2] by Eh's addressing.

  if ( a != c[2] ) {
    printf("Casting is required to make this hold.*n");
    printf("a: %X, c[2]: %X, c[1]: %X &c[1]: %X*n", a, c[2], c[1], &c[1]);
  } else {
    printf("Second test correct without casting?*n");
  }
  
  if ( (b != &c[1]) || (c[1] != &c[1]) ) {
    printf("Invalid final addresses.*n");
    printf("b: %X, c[1]: %X, &c[1]: %X, &c[0]: %X*n", b, c[1], &c[1], &c);
  } else {
    printf("Final test holds -- if pointer tracking isn't implemented, this is strange.*n");
  }
}

\ This is mainly just to test whether the casting compiler extensions work
\ and produce correct code.

main(){
  auto a, b, c[3]; \ 3 is the final index - this is allocated size + 1
  printf("MAIN CASTING TEST:*n");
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
    printf("b: %X, c[1]: %X*n", *b, c[1]);
  } else {
    printf("First test seems correct.*n");
  }

  \ Since B is expected to hold an address put it -in- the array
  \ to coerce it into a word.

  c[1] = b; \ b = &c[1]

  a = *(.Ptr(c[1]) + 1); \ This -should- make it such that a = c[2] = 2;

  if ( a != c[2] ) {
    printf("Casting isn't actually working properly.*n");
    printf("a: %X, c[2]: %X, c[1]: %X &c[1]: %p*n", a, c[2], c[1], &c[1]);
  } else {
    printf("Second test seems correct.*n");
  }
  
  if ( (b != &c[1]) || (c[1] != &c[1]) ) {
    printf("Code isn't lowering as expected.*n");
    printf("b: %X, c[1]: %X, &c[1]: %X, &c[0]: %X*n", b, c[1], &c[1], &c);
  } else {
    printf("Final test also seems correct.*n");
  }
  putchar('*n');
  printf("NO CASTING TEST: might segfault, brace for impact.*n");
  no_casting();
}
