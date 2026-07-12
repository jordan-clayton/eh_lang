\ To avoid requiring to manually calculate the size of a static string literal, the
\ easiest thing to do is just declare an external global variable.

hello_world{} = "Hello World!"; \ Like so

main () {
  auto i, hello{5}, a, b[10], c; \Autovars need to be declared at the top level of functions
  extern hello_world, c_printf; \Similarly with externvars, prefix libc symbols with c_

  extern putchar; \This is in Eh's stdlib (but this will call libc)

  a = .Nargs() \Stdlib function, returns how many vars are on the stack.
               \Function calls can take an arbitrary number of args.
  
  
  \Stack strings are a little hard to work with; dereferencing a pointer dereferences a word.
  \Access bytes by doing the following:

  hello{0} = 'h';
  hello{1} = 'e';
  hello{2} = 'l';
  hello{3} = 'l';
  hello{4} = 'o';
  
  if (a < 2 ) {
    c_printf("No command line arguments passed in!*n"); \ Escape chars are escaped with *
                                                        \ (The compiler will handle string mangling)
  } else { 
    c_printf("Num cmd line args: %a*n", a);
  }
  
  c_printf("%s*n", hello);
  
  \ Eh strings are null-terminated (like C).
  for(i = 0; hello_world{i}; ++i) {
     c = hello_world{i}   \Byte constants are legal and are right-aligned in a word.
     putchar(c);
  }
  
}
