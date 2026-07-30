\ Simple recursion example.
fib(n) {
  \ If fib isn't sent with an argument, we don't have anything to compute
  if ( .Nargs() == 0 ) return ( 0 );
  if ( n == 0) return (1);
  else if ( n == 1 ) return ( 1 );
  else return ( fib( n - 1 ) + fib( n - 2 ) );
}

\ Main can also call itself-there's nothing stopping you.
main(){
  auto n, c;
  \ -- string-to-int has yet to be added to stdlib
  \ For now, this just computes F(12)
  
  n = fib(12);
  printf("F(12) is %ld*n", n);
  
  printf("Recursively restart the program? Y/n:*n");
  c = getchar();
  \ Newline behavior is TODO--for now it just behaves like C.
  getchar();

  if ( c == 'y' || c == 'Y') {
    main();
  }

}
