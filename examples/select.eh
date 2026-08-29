string_matcher(test){
  select {test} {
    case "abc" : return (1);
    case "def" : return (2);
    case "hij" : return (3);
    case "klm" : return (4);
    case "nop" :
    default: 
      return (-1);
    default: \ This isn't an error, but it will be dead code.
      return (-2);
  }
}


main() {
  auto i, c, buffer{3}; \ 3 is the final index of the string which is the "null byte".
  i = 0;
  
  printf("Enter a series of 3 characters for byte comparison:*n");
  while (i < 3 && (c = getchar()) ) {
    buffer{i++} = c;
    \ getchar needs to be called again to consume the newline.
    \ I'm unsure whether this was the original behavior - or if it's a C thing.
    \ This may change, and I will update accordingly.
    getchar();
  }

  i = string_matcher(buffer);
  

  \ No range can overlap. Each case must be mutually exclusive.
  \ e.g. (-inf, -1], [0, 0], [1, 1], [2, 4] (inclusive), [5, inf).
  select (i) {
    case 1: putchar('1');
    case 2 :: 4: putchar('9'); \ This is just a sum of the return values in string_matcher.
    case > 4:  \ Fallthrough cases are legal
    case 0:
    case <= -1: {putchar('-'); putchar('1');}
  }
  putchar('*n');
}
