\ To avoid requiring to manually calculate the size of a static string literal, the
\ easiest thing to do is just declare an external global variable.

hello_world{} "Hello World!"; \ Like so

main () {
  auto i, hello{5}, a, b[10], c; \Autovars need to be declared at the top level of functions
  extrn hello_world;  \ Use extern to link with global storage identifiers
  \ Only extern functions if you want to access the address with &
  \ This implementation does not enforce top-level declarations--but autovars must be declared before use


  a = .Nargs(); \Stdlib function, returns how many vars are on the stack.
               \Function calls can take an arbitrary number of args.
  
  
  \Stack strings are a little hard to work with; dereferencing a pointer dereferences a word.
  \Access bytes by doing the following:
  \Stack strings are always null terminate and allocate size + 1.
  \hello{5} -> 5 is the final index of the string.
  hello{0} = 'w';
  hello{1} = 'o';
  hello{2} = 'r';
  hello{3} = 'l';
  hello{4} = 'd'; \hello{5} is '*0';
  
  
  if (a == 0 ) {
    printf("No command line arguments passed in!*n"); \ Escape chars are escaped with *
                                                      \ (The compiler will handle string mangling)
  } else { 
    printf("Num cmd line args: %ld*n", a);  \ NOTE: d is likely to truncate in format strings
                                            \ ld is likely to lead to fewer bugs.
  }
  
  printf("stack string hello: *n");
  printf("%s*n", hello); 

  printf("Global string hello_world: *n");
  \ Eh strings are null-terminated (like C).
  for(i = 0; hello_world{i}; ++i) {
     c = hello_world{i};   \Byte constants are legal and are right-aligned in a word.
     putchar(c);
  }

  putchar('*n');
  \ By default, functions that don't return a value
  \ Or have an empty return, return undefined.
  \ It's perfectly fine to not return anything, 
  \ but if you want a "non-error" exit code, you must return 0.
  return (0);  
}
