# EhLang
**NOTE: this README.md is a WIP, but the information below is accurate, if a little haphazard.**
EhLang is a compiler for the Eh programming language developed by R. Braga in 1976 at the University of Waterloo.
This project aims to be as accurate as is feasible to the original specification, linked in [References](#References).
I am, at this moment, unable to locate much information about its standard library. Some decisions have been
made with respect to the memory model and addressing scheme; this is for speed and FFI.

At the moment this project is unfinished (see: To Be Completed - > todo link). However, much of the base language has been implemented, to the point that it is Turing-Complete (see: examples/brainfuck -> todo link). 
You can use this compiler to produce a rich subset of all possible Eh programs, and I personally think that's rather cool. 
I would advise against using this language for any meaningful production code, but I would heartily encourage you to play with it.

There are no plans to swap to a manual implementation for parsing and codegen at the moment.

TODO: clean up the bullet points and clarify things a bit more.
TODO: add a code sample (and point to examples folder).
TODO: add some actual syntax documentation.

## Requirements:
- Flex
- Bison
- LLVM: version [17, 22] (inclusive)
- Make
- A modern C compiler and linker (this uses CC for linking)
- A libc implementation

## Building
See BUILDING.md for details(TODO?)
- NOTE: this is now a unity build - this should be documented in BUILDING.md
- There shouldn't be any major complexities and building really should be as easy as running make:

```bash
make
```

- See the Makefile for rules to build/run examples

## Usage:
- TODO: fill this in with a small subset of important thingies
- Point people to docs folder (TODO: make and create additional MD docs.)
  - Pointer casting is an augmentation made to solve undecidability in the commutativity of [] and * under
    the memory model and typeless system.

  - The compiler does use some (sloppy) heuristics to track words that are used as pointers, so that
    arithmetic is proper pointer arithmetic. However, this does not hold across
    branch-/loop- boundaries when emulating the word-addressing.

    - Anything in a regular function scope should be expected to behave normally.
    - If a word should be a pointer in a loop boundary/branch, then use the .Ptr(var)
      or .Word(var) to tell the compiler what you want

  - The language is typeless; typed semantics are an abstraction that the programmer is responsible for
    - though, you'd be surprised what you can accomplish with word-only addressing (and it's always hardware-aligned).

  

- Oddities: 
  - stack-collections have a syntactic shape, and the "size" is actually the final index number
    (0-based indexing).

  - Escape characters (eg. \n) must use the historical * instead of \ (ie. *n for newline). The latter, '\', is designated for comments.

  - Functions don't necessarily need to be brought into module scope to be used. The only thing required is
    that they -exist- before they're used (i.e. use-before-declare is still a semantic error, 
    but foreign function calls will link properly if they're passed to the linker)

    - However, if you need the -address- of the first codeword of the function, you must extrn the symbol name.
    - use-before-declare issues with linked symbols will appear as a linker error and these will have an _Eh prefixed name.

  - ** double check this --> I believe, if memory serves, you can byte-index an arbitrary word/word array, (and I -think- it's legal)
    - It's a trick that can be exploited for byte manipulation without having to mask it.
    - byte-names (byte index on an identifier) cannot aug-assign byte values. This is illegal in the language and is checked during parsing.
  
  - The language does -very little- to prevent you from making errors; the semantic analysis is very light.

  - Autovars need to be declared before they're used (best practice is top of function), same with extrns
    - All local symbols have function scope and not lexical
  
  - A lot of complicated collection structures are easier (and expected to be) spelled in global scope
    - eg. matrices, nested lists, etc.
    - It's infeasible to try and set them up as autovars because the language is typeless.
    - Global scope collections can be arbitrarily nested, with arbitrary sizes; you can omit the
      size argument for global collections and it'll infer by the number of elements

  - You can (but shouldn't) pre-/post- increment array/string identifiers
    - This includes globals.
    - The way this has been implemented, global scope identifiers will retain their original address
      - only the local extrn symbol will lose the original address
    - Autovars will not -> if the original address is required, cache it in a pointer

  - Usage dictates the semantics (and the implied type) of a word. i.e. If you try to call an identifier, this language assumes
    it's callable
    - This extends to dereferencing, indexing, symbol usage, etc.
    - The compiler is here to give you exactly what you ask for, and little more, so it's very difficult to write
       safe (and correct) programs.

    - BUT! That's also what makes it fun.

## Completed:
- The base language
- FFI

## To be completed:
- Proper "first-use" semantics for globals
- Manifests
- compatibility with LLVM 23+
- Makefile cleanup
- Language documentation
- Standard Library
- Update References with additional located documents

## References:
- Specification: [link](https://cs.uwaterloo.ca/research/tr/1976/CS-76-45.pdf)
- Thoth OS (information about syscalls) : [link](https://cs.uwaterloo.ca/research/tr/1978/CS-78-15.pdf)
