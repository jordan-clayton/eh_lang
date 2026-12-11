#include <ffi.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
// TODO: break this up into modules, a single "stdlib" with everything is
// nonsense.
#include <assert.h>
#include <limits.h>

// I'm not quite sure whether this is correct, or smart, but this is just to get
// things running.
#if INT_MAX == 2147483647
#define FFI_TYPE_C_INT ffi_type_sint32
#elif INT_MAX == 9223372036854775807
#define FFI_TYPE_C_INT ffi_type_sint64
#else
#define FFI_TYPE_C_INT ffi_type_sint16
#endif

// TODO: move this to a string module.
static const size_t DEFAULT_STRING_CAPACTIY = 16;

// NOTE: these will need to be changed once name mangling is settled.

// NOTE TWICE: &ffi_type_double/&ffi_type_float need to be in different
// registers.
// -- If/when adding floating point support; I think the easiest is to just
//    let printf be for integers/pointers only (as these are -the only- data in
//    Eh).
//
// ** a fl_printf() or similar for floating point is something to consider
//  -- but make sure that its machinery is documented %f (or %lf) only, no
//     mixing with integers, etc.
//
// ** a handcrafted printf (or at least a small string scanner)
//    could alleviate this problem in its entirety.
// --> (i.e. scan the string for all format specifiers and record types).
// --> it will slow things down, but it would be nicer to use.

// Until a full state-machine and format string are written in Eh.
// this is going to be used to just bootstrap libc printf.
// ** also, some of this is probably wrong--expect there to be some crusty bits.
uintptr_t __Ehprintf(uintptr_t nargs, uintptr_t *args) {
  uintptr_t retval = 0;

  // Early return.
  if (nargs == 0) {
    return retval;
  }

  // If it's a single argument--it's assumed to be a string-pointer.
  // Just pass this through to printf.
  if (nargs == 1) {
    char *str = (char *)*args;
    retval = (uintptr_t)printf("%s", str);
    return retval;
  }

  // Nargs includes the format string.
  // args[0] is the format string
  // args[1] is the first variadic.
  // --Printf requires all of these.
  ffi_cif cif;
  ffi_type *f_args[nargs];
  void *f_values[nargs];

  // The first argument is assumed to be char*
  f_args[0] = &ffi_type_pointer;
  f_values[0] = &args[0];

  // I'm not quite sure how to handle this.
  // --> since pointers/words are different types for libc,
  //     this is resulting in some terrible garbage data.
  for (size_t i = 1; i < nargs; ++i) {
    f_args[i] = &ffi_type_pointer;
    f_values[i] = &args[i];
  }

  // FFI_TYPE_C_INT is the -return- type of the ffi call.
  if (ffi_prep_cif_var(&cif, FFI_DEFAULT_ABI, 1, nargs, &FFI_TYPE_C_INT,
                       f_args) == FFI_OK) {

    ffi_call(&cif, FFI_FN(printf), &retval, f_values);
  }

  return retval;
}

// TODO: fix the name mangling and augment the actual STDLIB mappings in the
// compiler pls.
uintptr_t _Ehfgetc(uintptr_t nargs, uintptr_t *args) {
  assert(nargs == 1 && "Invalid number of arguments sent to fgetc.");

  // Arg 1 is the file pointer
  return (uintptr_t)fgetc((FILE *)*args);
}

uintptr_t _Ehfopen(uintptr_t nargs, uintptr_t *args) {
  assert(nargs == 2 && "Invalid number of arguments sent to fopen.");
  return (uintptr_t)fopen((const char *)*args, (const char *)*(args + 1));
}

// This is to just get the brainfuck interpreter up and running
// At some point the actual "Eh" functions for allocating/freeing vectors will
// be implemented.
uintptr_t _Ehfree(uintptr_t nargs, uintptr_t *args) {
  assert(nargs == 1 && "Invalid number of arguments sent to free.");
  free((void *)args[0]);
  return 0;
}

uintptr_t __Ehputchar(uintptr_t nargs, uintptr_t *args) {
  assert(nargs == 1 && "Invalid number of arguments sent to putchar.");

  // Truncate args[0] to a signed character.
  char ch = (char)*args;
  return (uintptr_t)putchar(ch);
}

uintptr_t __Ehgetchar(uintptr_t nargs, uintptr_t *args) {
  assert(nargs == 0 && "Invalid number of arguments sent to getchar.");

  // Bitcast the return value of getchar() and return.
  return (uintptr_t)getchar();
}

uintptr_t _Ehinit_string(uintptr_t nargs, uintptr_t *args) {
  assert(nargs == 1 && "Invalid number of arguments sent to init_string.");
  uintptr_t *string = (uintptr_t *)args[0];

  *string = (uintptr_t)malloc(DEFAULT_STRING_CAPACTIY);
  if (NULL == (void *)*string) {
    return (uintptr_t)-1;
  }

  *(string + 1) = 0;
  *(string + 2) = DEFAULT_STRING_CAPACTIY - 1;
  return 0;
}

// This is technically not in the "stdlib",
// but I would much rather have some sort of fat string for the brainfuck
// interpreter. Expect this to move somewhere else.
uintptr_t _Ehpush_char(uintptr_t nargs, uintptr_t *args) {
  assert(nargs == 2 && "Invalid number of arguments sent to push_char.");
  // Arg 1 is the string by pointer.
  // Arg 2 is byte.
  uintptr_t *string = (uintptr_t *)args[0];
  char c = (char)args[1];

  // If size > capacity
  // we need to reallocate + 1 for the null byte.
  if (*(string + 1) + 1 > *(string + 2)) {
    *string = (uintptr_t)realloc((uintptr_t *)*string, *(string + 1) * 2 + 1);
    // If reallocation fails (nullptr), then we just return -1.
    if (*string == 0) {
      return (uintptr_t)-1;
    }

    // Otherwise, we update the capactiy, -1 for the null byte.
    *(string + 2) = *(string + 1) * 2;
  }

  // Push the byte to the string.
  char *data = (char *)(*string);
  *(data + *(string + 1)) = c;
  // Increment the size of the string.
  *(string + 1) += 1;
  return 0;
}

// TODO: add floating point support
