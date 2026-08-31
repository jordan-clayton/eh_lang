# TODO:
## Pointer tracking (LlvmCodegenCtx):
- ** Introduce a "promoted" or similar.
  - Leave Pointer/BytePointer; there's machinery to handle
    arithmetic on autovar arrays.
  - Promoted is clearer.
- Implement a context stack for branching to detect
  pointer promotion
- Modify assignments to update internal table kind where appropriate
  (vs pointer promotion/branching)


## Clean up main:
- **Implement a Compiler class to encapsulate the computation**
  - Update the following below and move the logic into
    methods.
### REQUIRES: Drivers and Contexts
- Change signature of process file to return the result monad
 - Extract the output file path from the result on happy path
 - Extract the error and pass to emit_error on error.
 - Signature should most likely be: <fs::path, EhCompilationError>
 - (EhCompilationError can be constructed with or without location data)
- Refactor the temp directory/extension stuff/compiler loop
  to reduce code -and state- duplication (output file paths coherence is error-prone)
- Move driver code out of main and into a separate file or Compiler class
- Factor out the sifting of compilation vs linking units to CompilerContext
- Expose a flag in CompilerContext to compile single-threaded only
- Parallelize the compilation loop for multi-threaded compilation
- Figure out how to handle arbitrary threads ending up in a sad path

## CompilerContext:
- Decide whether to warn-by-default
- Expose a flag to turn warnings on/off based on the above tack
### REQUIRES: Clean up main -> Compiler driver class
- If building a full Compiler driver class, the CompilerContext really
  isn't super necessary as an object that floats around
- It might be best as a member of said Compiler driver class

- If so, look at additional classes that either take the compiler context
  or have an overload that does
 - Swap that to only taking in the data members and let the Compiler driver
   class call its context getters to inject the data.

## Clean up codebase:
### REQUIRES: all of the above TODO's completed.
- Move files into appropriate subdirectory modules:
 - e.g. ast, errors, etc.
 - OR: separate include and src directories.
 - (it's the crusty makefile that's motivating my procrastination, here)

- Rename files like ast_* into whatever * is once moved into modules
- Fix #includes to include from the module path
- Fix makefile output locations to reflect updated module structure
- Fix makefile to have explicit include path that points to src
- Consider implementing "common" for stuff like SourceLocation 

- Consider implementing a precompiled header for all llvm stuff to
  make compilation faster and imports simpler (one place for pragma stack).

## Linking:
### REQUIRES: Clean up codebase (kind of):
- Determine how best to handle linking with libeh.a
 - Adding -L (path) -leh is a nice touch that can be hardcoded into the linker
 - It should probably be an -optional- flag, but .Equal is used to implement 
   selecting, so it's kind of necessary

 - It's fine that, for now, the examples just pass libeh.a as an additional include
   but it's a lot easier for -actual- programming and compiling to have it baked in
   to the linker, -if- the user installs the stdlib

 - Perhaps it's best to expose a -no-std flag in the compiler to turn off
   static linking with the stdlib (fixes the above two tacks)
  - Makefile can supply -no-std and link explicitly with libeh.a

 - If folks want no std, they need to implement an .Equal, and
   .Enable .Disable functions for string-select, enable, disable to work


## STDLIB:
### Can be done in parallel/on breaks from work on compiler
### SIGNALS: Enable/Disable
- Enable/Disable need -some- form of implementation for user platforms
- At -least- linux/posix can be implemented with signal.h + pthread_sigmask()
- sigprocmask() is single-threaded only; use pthread_sigmask() always.
- MacOs should be fine with the same impl
- Windows requires Windows Api
- Arbitrary x86 -can- explicitly disable/enable interrupts
### IO:
- Group libc shims for io into one file (currently is marked stdlib.c)
- i.e. rename the one in libc.
- Write some more shims for common libc (eg. stroull, atoi etc).
- chdir() is -in- the eh stdlib.
### TimeVec, etc from Thoth manual:
- Figure out what these might've been for
- These -can- be implemented using Eh and they'll link properly
 - i.e. just create a module of global identifiers that match
 - TimeVec is assumed to be a word array of a particular size
- The make-vector that heap-allocates can easily be done with malloc
 - Write a shim
### Floating point:
- Preprocessor ifdef typedef on float size based on size of word:
- Functions to:
 - Create floats
 - Arithmetic on floats
 - Print floats
 - Truncate to integer
 - (to use floating point registers)
- Machines without native floating point will require an implementation
 - Consider that TODO
 - i.e. This would be a lot of work:
    - The IEEE floating point standards are representable
    - It is possible to do it in Eh with bit manipulation
    - (it's probably easier to keep it in the same C file though)

## Name Mangling Leftovers:
- Consider only prefixing stdlib/function/extern identifiers.
 - Autovars don't need to be mangled, but functions will be
 - Separating mangling to skip autovars doesn't really solve problems
   and makes lookups a lot more fragile 
   (eg. fn has to try mangled vs non-mangled, same for all lookups really)
 - I don't really think it's beneficial to do this, but it might become 
   necessary, so keep it in mind
- Test additional dot-substitution

## README:
- Update the README.md to reflect the current state of the project
- The compiler is live and capable of producing binaries written
  in Eh.

## MANIFESTS: TBD

## DOCUMENTATION: TBD
