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
  - Let it hold the CompilerContext--add a constructor that implicitly
    creates the context from argc/argv.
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

## Parallelism/Single-Thread (and Manifest support):
- Parallelize the compilation loop for multi-threaded compilation:
- Figure out how to handle arbitrary threads ending up in a sad path **
  - The jobs are done in isolation right now and are thus embarrassingly parallel
  - This will result in slightly worse code; -flto cc arg can help.
- Look into migrating the file-path information to SourceLocation struct
  - The way manifests work in this language will make errors/warnings a little incoherent
  - This information -is available- during parsing, and likely should be the way this is handled.
- If opening up a "-codegen-units n" flag, or -st for single-thread:
  - It's gotta be a linked binary, ( i.e. no -c )
  - Parse in parallel (store path info in the tree)
  - Use an internal naming scheme for temporary files
  - Merge the ASTs: divide up m ast's / n codegen units
  - Then Run the rest of the pipeline


## Clean up codebase:
### REQUIRES: all of the above TODO's completed.
- Move files into appropriate subdirectory modules:
 - e.g. ast, errors, etc.
 - OR: separate include and src directories
  - The compiler doesn't have the complexity to merit separating into
    complete modules.
  - (it's the crusty makefile that's motivating my procrastination, here)

- Rename files like ast_* into whatever * is once moved into modules
- Fix #includes to include from the module path
- Fix makefile output locations to reflect updated module structure
- Fix makefile to have explicit include path that points to src
- Consider implementing "common" for stuff like SourceLocation 

- Consider implementing a precompiled header for all llvm stuff to
  make compilation faster and imports simpler (one place for pragma stack).

## STDLIB:
- Split the stdlib into std + core
  - Core: 
    - signals/interrupts, (enable/disable)
    - .Equal (string-selects rely on this)
  - Std:
    - The rest of what's below that doesn't fall in "std"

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

## README:
- Update the README.md to reflect the current state of the project
- The compiler is live and capable of producing binaries written
  in Eh.

## MANIFESTS: TBD
- With how simple these are, it's most likely possible to do them with flex and bison
  by using stack-states.
- This requires some more research into how to use flex/bison (pain), but I'm pretty sure it can
  be done

## DOCUMENTATION: TBD
