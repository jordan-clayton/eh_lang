\ This is taken directly from the following example:
\ https://wiki.osdev.org/Inline_Assembly#Syntax 
asm_test_1() {
  auto a, b;
  a = 10;
  
  twit("movq %1, %%rax*n*t" \ Asm Template
       "movq %%rax, %0*n*t" 
       : "=r"(b)  \ Output registers
       : "r" (a)  \ Input registers
       : "rax"    \ Clobbered register
       :          \ (goto) labels; Can't be used with outputs.
  );

  if ( a == b ) {
      printf("SUCCESS! a: %ld, b: %ld*n", a, b);
  } else {
      printf("FAIL! a: %ld, b: %ld*n", a, b);
  }
}

\ GOTO/label test: this will not be implemented until
\ label support actually exists.
\ This will fail to compile otherwise.
asm_test_2() {
 ; \ Empty functions won't actually compile unless there's a literal "empty statement."
 \ Per the grammar, a function must have at least one statement.
}

\ Multiple return value test
asm_test_3() {
  auto a, b, c, d;
  a = 2;
  b = 3;
  \ c = a + b;
  \ d = a * b;
  
  twit( "movq %2, %%rax*n*t" \ Move a into rax.
        "addq %3, %%rax*n*t"  \ Add b + a
        "movq %%rax, %0*n*t"  \ Store c
        "movq %2, %%rax*n*t" \ Move a back into rax.
        "imulq %3, %%rax*n*t" \ Mul b * a
        "movq %%rax, %1*n*t"  \ Store d
        : "=&r"(c), "=&r"(d)  \ Output registers -> 
                              \ early clobber (&) so that a and c don't share registers.
        : "r"(a), "r"(b)  \ Input registers
        : "rax"           \ Clobbered registers.
        :
  );

  if ( c == a + b ) {
    printf("SUCCESS! c: %ld, a + b: %ld, a: %ld, b: %ld*n", c, a + b, a, b);
  } else {
    printf("FAILURE! c: %ld, a + b: %ld, a: %ld, b: %ld*n", c, a + b, a, b);
  }
  
  if ( d == a * b ) {
    printf("SUCCESS! d: %ld, a * b: %ld, a: %ld, b: %ld*n", d, a * b, a, b);
  } else {
    printf("FAILURE! d: %ld, a * b: %ld, a: %ld, b: %ld*n", d, a * b, a, b);
  }

}

main() {
  asm_test_1();
  \ asm_test_2();
  asm_test_3();
}
