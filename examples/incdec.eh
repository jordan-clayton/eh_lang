\ This small example demonstrates
\ some legal, but very error-prone, things you can do in Eh.

\ It's highly advised (by me) to avoid doing things like this
\ if your desire is to write a correct program.
\ -but, it most likely wouldn't have been enforced, and -maybe- worked
\  correctly, so it's been emulated.

g_arr[] 1, 2, 3, 4, 0; \ The 0 here is to break a loop, a la null bytes.

\ This 16-byte string is effectively 2 "words" on 64-bit architecture
\ While it is ill-advised to use increments/decrements on these,
\ the language doesn't enforce much correctness in its semantic analysis.
string{} "0123456789ABCDEF";

print_g_arr() {
    extrn g_arr;
    \ This is expected to be the original g_arr.

    printf("g_arr[0]: %ld, g_arr[1]: %ld, g_arr[2]: %ld, g_arr[3]: %ld*n", 
      g_arr[0], g_arr[1],g_arr[2], g_arr[3]);
}

main() {
 auto i, n, p, arr[4]; \ 5 -element list like the array_list above.
\ Performing an increment/decrement on extrn pointers would most
\ likely have been cause for a program error.
\ In this implementation, incrementing an extrn pointer will crIn this implementation, incrementing an extrn pointer will create a local shadow identifier.
 extrn g_arr, string; 

 arr[4] = 0;
 for ( i= 0; i < 4; ++i) {
  arr[i] = i + 5;  \ arr = [5, 6, 7, 8, 0]
 }
  
 p = &arr; \ Cache the address of arr.

 printf("Local array, iterate by incrementing the pointer:*n");
 while ( n = *(arr++) ) {
   printf("Local n: %ld*n", n); 
   printf("&(arr + 1): %X*n", &arr);
 }


\ Restore arr's address (can also just be decremented).
arr = p;
printf("Reset arr to its original address*n");
printf("arr[0]: %ld, arr[1]: %ld, arr[2]: %ld, arr[3]: %ld*n", arr[0], arr[1], arr[2], arr[3]);

\ Do the same thing for g_arr
printf("Global array, iterate by incrementing the pointer:*n");
while ( n = *(g_arr++)) {
  printf("global n: %ld*n", n); 
}

printf("Print original global array*n");
\ Since g_arr gets shadowed locally, it's not necessary to reset its address
\ since the global-scope identifier will not be modified.
print_g_arr(); \ This is expected to print normally.

printf("String pointer manipulation:*n");
\ Incrementing the global string will advance its pointer by 1 full word instead of a byte.
printf("Original String: %s*n", string++);  \ Advance by 1 wrd.
printf("Chopped String: %s*n", string--); \ Retract by 1 wrd.
printf("Original String: %s*n", string); \ Expect the same original string.

} 
