\ Since every array in Eh, like B, is just a pointer, you can do the following
\ to initialize a matrix.

\ (per the sizing rules, it is not necessary to declare the initial size in global
\ scope).

mat[] [1, 0], [0, 1];  \ A 2D identity matrix.

\ There is nothing in the language that prevents you from having
\ nested lists of arbitrary length--and of arbitrary data.
\ The following is legal and supported

list[] 1, 2, [3, 4], [5, 6, 7, 8], "wild.";

\ The responsibility is on you to maintain your lists properly.


main() {
  auto i, j, k, a[4], n; \ a is for collapsing into a 1D list.
  extrn mat, list;

  \ Dereferencing with array indexing syntax works as it does in C
  \ Just without the type safety and no native array type.
  
  k = 0;
  for (i = 0; i < 2; ++i) {
    for (j = 0; j < 2; ++j) {
       a[k++] = mat[i][j]; 
    }
  }

  \ Pointer arithmetic is equivalent to an array index operation:
  \ mat[1][1] (is planned to) decays to this:
  n = *((mat + 1) + 1);

  printf("n: %d, mat[1][1]: %d, n == mat[1][1]: %d*n", n, mat[1][1], n == mat[1][1]);

  printf("a[0] == mat[0][0]: %d*n", a[0] == mat[0][0]);
  printf("a[1] == mat[0][1]: %d*n", a[1] == mat[0][1]);
  printf("a[2] == mat[1][0]: %d*n", a[2] == mat[1][0]);
  printf("a[3] == mat[1][1]: %d*n", a[3] == mat[1][1]);
  
  printf("list[3][3] should be 8. It is: %d*n", list[3][3]);
  printf("The fourth element of list, at %p, is: %s*n", &list[4], list[4]);
}
