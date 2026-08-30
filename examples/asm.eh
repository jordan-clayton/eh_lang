\ This is taken directly from the following example:
\ https://wiki.osdev.org/Inline_Assembly#Syntax 
asm_test_1() {
  printf("Test 1: Assignment.*n");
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

asm_test_2() {
  auto a;
  a = 1;
  
  printf("Test 2: Jumping.*n");
  \ Some of this is liable to get scrubbed away, but this
  \ is a simple test to tease out errors with the label implementation
  \ At the moment, these have to be explicit llvm IR syntax
  
  \ Twit
  twit( "movq %0, %%rax*n*t" \ rax <- 1
        "cmpq $1, %%rax*n*t" \ rax - 1 == 0
        "jz %{1:l}*n*t"  \ Jump to pass if the above holds.
        "jmp %{2:l}*n*t"  \ Otherwise goto fail
        :                   \ No output operands.
        : "r"(a)            \ Input operands
        : "rax", "memory", "cc" \ Clobbered registers
        : "pass", "fail"
  ); 

  \ This goto should be unreachable.
  printf("This path should never be taken*n");
  goto no_jump;

  pass:
    printf("JUMP SUCCESS!*n"); 
    goto end;
  fail:
    printf("JUMP FAILURE! Test jumped here instead of success.*n"); 
    goto end;
  no_jump:
    printf("JUMP FAILURE! Didn't jump.*n");
  end:
    ;
}

\ Multiple return value test
asm_test_3() {
  auto a, b, c, d;
  printf("Test 3: Multiple return values.*n");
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
  asm_test_2();
  asm_test_3();
}
