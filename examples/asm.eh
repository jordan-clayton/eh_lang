\ This is taken directly from the following example:
\ https://wiki.osdev.org/Inline_Assembly#Syntax 
asm_test_1() {
  auto a, b;
  a = 10;
  
  twit("mov %1, %%rax*n*t" \ Asm Template
       "mov %%rax, %0*n*t" 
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

main() {
  asm_test_1();
}
