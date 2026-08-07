# TODO:
## Name Mangling Refactor (eh_mangle namespace):
 - Move mangling out of parsing and call mangling functions during codegen
 - Move to_lowercase out of lexing and move into mangling routines.
 - Fix all is_main/is_arg/etc to check for canonical, spelled, representations instead of mangled ones
 - Write simple arg_canonical_name()/narg_canonical_name() to call for debug symbols to avoid hard-coding.


## Errors (create a namespace for this):
### REQUIRES: to be reasoned through in full
### LIKELY NEEDS:
- Finish the Result monad class--> consider templating.
- Function to emit warnings
- Function to emit error messages (call this from the parsing error function)
- Function to call the error message function and then panic the thread 
 - (Or at least stop the tree walk during codegen to exit with an error)
 - ** Propagating results instead of immediately crashing may be preferred.

- Possibly a set of error codes with semantic meaning within this compiler 
- Add appropriate error code members to driver classes that lack them


## Debug information/Dwarf (ast_llvm.cpp, LlvmDebugCtx):
### REQUIRES: Name Mangling Refactor.
- Correct any name/mangled name/link_name inconsistencies to ensure proper metadata generated.
- Test debugging implementation.

## Name Collisions (LlvmCodegenCtx):
### REQUIRES: Name Mangling Refactor, Errors
- Fix all relevant table-add functions (functions, autovars, externs, -not- foreign) to have the following parameters:
    - Take in the mangled name
    - Take in the llvm collision-corrected name as fallback
    - Take in location data

- Add a check in all relevant table-add functions (functions, autovars, externs, -not- foreign) for collisions:
    - On a collision, emit a warning with the location data
    - Explain what's going to happen as a consequence (won't be used, only first-used is visible).


## Clean up driver classes:
### REQUIRES: Errors->result monad.
- Refactor the initial driver to take in the path by value and own it
- Create additional bootleg monad classes to encapsulate the path, the ast, etc.
- Add a member for the owned path in LlvmIr bootleg monad classes
- Refactor driver class consumption methods to use the Result monad class to make error propagation easier.
- Where appropriate, remove the boolean driver-method signatures to void, encapsulate the state in the class
 - Set an internal flag for captured-but-don't-crash-yet errors and branch on that to propagate the correct result.


## Clean up main:
### REQUIRES: Errors->result monad
- Change signature of process file to return the result monad
 - Extract the output file path from the result
- Move driver code out of main and into a separate file
- Easiest would most likely be driver.hpp
- Refactor the temp directory/extension stuff/compiler loop
  to reduce code -and state- duplication (output file paths coherence is error-prone)

- Factor out the sifting of compilation vs linking units to CompilerContext
- Expose a flag in CompilerContext to compile single-threaded only
- Parallelize the compilation loop for multi-threaded compilation


## MANIFESTS: TBD
