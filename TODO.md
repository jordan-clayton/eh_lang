# TODO:
## Parallelism/Single-Thread (and Manifest support):
- Look into migrating the file-path information to SourceLocation struct
  - The way manifests work in this language will make errors/warnings a little incoherent
  - This information -is available- during parsing, and likely should be the way this is handled.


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
- Split up stdlib into separate modules, rather than one big "stdlib.c" for io and such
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
