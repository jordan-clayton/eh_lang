# EhLang
EhLang is a compiler for the Eh programming language developed by R. Braga in 1976 at the University of Waterloo.
This project aims to be as accurate as possible to the original specification, linked in [References](#References).
I am, at this moment, unable to locate much information about its standard library.

At the moment, this project is unfinished, but further information will be added to this README
once the project is working. Until a hand-crafted lexer and parser are implemented, this project will use both
flex and bison. These tools will be required until they are not. Additionally, you will require LLVM for codegen and assembly;
this may change if I decide to transpile to C, or if I have a moment to learn assembly for a subset of targets.

## Completed:
- Nothing.

## To be completed:
- Lexing
- Parsing
- IR codegen
- Optimzation
- Target Assembly and linking
- Language documentation
- Standard Library

## References:
- Specification: [link](https://cs.uwaterloo.ca/research/tr/1976/CS-76-45.pdf)
- Thoth OS (information about syscalls) : [link] (https://cs.uwaterloo.ca/research/tr/1978/CS-78-15.pdf)
