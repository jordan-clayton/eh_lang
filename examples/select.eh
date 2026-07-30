string_matcher(test){
  select {test} {
    case "abc" : return (1);
    case "def" : return (2);
    case "hij" : return (3);
    case "klm" : return (4);
    case "nop" :
    default: 
      return (-1);
  }
}

test_equal{4} "abc";
test_def{4} "def";

main() {
  auto i, c, buffer{3}; \ 3 is the final index of the string which is the "null byte".
  extrn test_equal,test_def;
  i = 0;
  
  printf("Enter a series of 3 characters for byte comparison:*n");
  while (i < 3 && (c = getchar()) ) {
    buffer{i++} = c;
    \ getchar needs to be called again to consume the newline.
    \ I'm unsure whether this was the original behavior - or if it's a C thing.
    \ This may change, and I will update accordingly.
    getchar();
    printf("consumed newline *n");
  }

  \ TODO: get rid of the testing code, lol.

  i = string_matcher(buffer);
  

  \ TODO: the word_case evaluation is unsound.
  \ string_matcher is correctly returning the proper value.

  \ No range can overlap. Each case must be mutually exclusive.
  \ e.g. (-inf, -1], [0, 0], [1, 1], [2, 4] (inclusive), [5, inf).
  select (i) {
    case 1: putchar('1');
    case 2 :: 4: putchar('9'); \ This is just a sum of the return values in string_matcher.
    case > 4:  \ Fallthrough cases are legal
    case 0:
    case < -1: {putchar('-'); putchar('1');}
  }
  putchar('*n');
}
