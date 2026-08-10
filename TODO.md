# TODO:

## Errors:
- Implement EhError::dump_error


## Lexer/Parser refactor:
### REQUIRES: Errors
- Expose a way to set an explict EhError member in ParserDriver (std::optional)
- Set all manual (semantic) errors to set the appropriate EhError
- Set yy::Parser::error to call the errors::emit_* function.
- Look into whether it's possible to act when either flex/bison hit 
  a syntax/grammar error during parsing; they both have the driver as a 
  class parameter.

## Drivers and Contexts:
### REQUIRES: Errors, Result Monad.
- Implement remaining DTO/Monad classes needed to encapsulate the pipeline
- Make ParserDriver take in the given path and own it (for the resultant dto + errs)
- Implement methods (where sensible) to expose the file path where needed
  - e.g. LlvmCodegenCtx needs to know filename for error emission during codegen
  - e.g. yy::Parser::errors needs the file path
- Refactor all pipeline driver classes to return a result monad

- Refactor all driver-code error emissions to use the appropriate
  emit_error function -> there are overloads for most use cases implemented.

## Name Collisions (LlvmCodegenCtx):
### REQUIRES: Errors
- Fix all relevant table-add functions (functions, autovars, externs, -not- foreign) to have the following parameters:
    - Take in the mangled name
    - Take in the llvm collision-corrected name as fallback
    - Take in location data

- Add a check in all relevant table-add functions (functions, autovars, externs, -not- foreign) for collisions:
    - On a collision, emit a warning with the location data
    - Explain what's going to happen as a consequence (won't be used, only first-used is visible).


## AST refactor:
### REQUIRES: Result Monad, Drivers and Contexts, Name Collisions 
- Refactor all AST codegen methods to return a Result and
  propagate said result the moment there's a switch from the
  happy path to the sad path :(

- Swap all non-invariant asserts/errors/printing to stderr to
  emit an error through the LlvmCodegenContext


## Clean up main:
### REQUIRES: Result monad 
- Change signature of process file to return the result monad
 - Extract the output file path from the result on happy path
 - Extract the error and pass to emit.
- Move driver code out of main and into a separate file
- Easiest would most likely be driver.hpp
- Refactor the temp directory/extension stuff/compiler loop
  to reduce code -and state- duplication (output file paths coherence is error-prone)

- Factor out the sifting of compilation vs linking units to CompilerContext
- Expose a flag in CompilerContext to compile single-threaded only
- Parallelize the compilation loop for multi-threaded compilation
- Figure out how to handle arbitrary threads ending up in a sad path


## Name Mangling Leftovers:
- Consider only prefixing stdlib/function/extern identifiers.
- Test additional dot-substitution

## MANIFESTS: TBD
