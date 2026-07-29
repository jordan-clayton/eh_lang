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

  uintptr_t num_args = nargs - 1;

  // This -shouldn't- ever fire, but
  // stranger things have happened.
  if ((intptr_t)num_args < 1) {
    retval = (uintptr_t)printf("Underflow bug.");
    return retval;
  }

  ffi_cif cif;
  ffi_type *f_args[num_args];
  void *f_values[num_args];

  // This is passing everything as char*
  for (size_t i = 0; i < num_args; ++i) {
    f_args[i] = &ffi_type_pointer;
    f_values[i] = &args[i + 1];
  }

  // FFI_TYPE_C_INT is the -return- type of the ffi call.
  if (ffi_prep_cif_var(&cif, FFI_DEFAULT_ABI, 1, num_args, &FFI_TYPE_C_INT,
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
