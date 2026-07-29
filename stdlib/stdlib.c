#include <ffi.h>
#include <stdint.h>
#include <stdio.h>
// TODO: try and stick as much as the stdlib that needs to be done in C in here.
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

// TODO: add floating point support
