# MiniPascal Compiler

A complete toy compiler for a **Mini-Pascal** dialect, written in **C++17** using
**Flex** (lexer), **Bison** (parser) and the **LLVM C++ API** (code generation).
It takes a `.pas` source file and produces a real, native executable.

```
factor.pas → [Flex lexer] → [Bison parser] → AST → [LLVM IR] → llc → clang → native binary
```

**Author:** Igor Simões — PUC, Compilers (Project 2)

---

## Table of Contents

1. [Context](#context)
2. [Requirements](#requirements)
3. [How to Run](#how-to-run)
4. [What to Expect](#what-to-expect)
5. [Language Features](#language-features)
6. [Folder Structure](#folder-structure)
7. [Documentation](#documentation)

---

## Context

This is the second lab project for the **Compilers** course at PUC: build a toy
compiler for an imperative language using the classic toolchain — Flex for
lexical analysis, Bison for parsing, and LLVM for intermediate representation and
native code generation.

The compiler implements a minimal but usable subset of Pascal: integer / boolean
/ real types, variables, `if`/`while`/`for` control flow, procedures and
functions with parameters and return values, basic I/O (`write`/`writeln`),
command-line argument access, and the standard `program Name; ... begin ... end.`
structure. Semantic analysis (symbol table + type checking) runs inline during
code generation, and errors are reported with line numbers.

The build is **macOS / Homebrew oriented** (the system Flex/Bison on macOS are too
old), with an apt-based path for Debian/Ubuntu. It also runs on Linux x86-64.

---

## Requirements

- A C++17 compiler (`clang++`)
- **Flex** ≥ 2.6 and **Bison** ≥ 3.x (Homebrew versions on macOS — the Makefile
  points at them automatically)
- **LLVM** (discovered via `llvm-config`; provides `llc` and `clang` for the
  final link)

Install everything with the bundled script:

```bash
./setup.sh
```

It installs `flex`, `bison` and `llvm` (Homebrew on macOS, apt on Debian/Ubuntu)
and then prints the toolchain versions. You can re-check versions at any time
with `make env`.

---

## How to Run

```bash
# 1. Install the toolchain (first time only)
./setup.sh

# 2. Build the compiler  ->  produces ./minipascal
make

# 3. Compile a Mini-Pascal program  ->  produces a native executable
./minipascal tests/factor.pas tests/factor

# 4. Run it (programs read one integer from the command line)
./tests/factor 84        # -> 2 2 3 7

# 5. Or build everything and run the full test suite at once
make test                # equivalent to: make && ./run_tests.sh
```

`minipascal <source.pas> [output]` writes the intermediate `<stem>.ll` (LLVM IR),
the `<stem>.o` (object file), and links the final executable.

Clean all build and generated artifacts with:

```bash
make clean
```

---

## What to Expect

Building with `make` produces the `./minipascal` compiler. Running `make test`
compiles and runs the four required test programs and checks their output:

| Program        | Example invocation        | Output            |
| -------------- | ------------------------- | ----------------- |
| `factor.pas`   | `./tests/factor 84`       | `2 2 3 7`         |
| `isprime.pas`  | `./tests/isprime 17`      | `true`            |
| `fibonacci.pas`| `./tests/fibonacci 10`    | `55`              |
| `pidigits.pas` | `./tests/pidigits 10`     | `3.141592653`     |

A successful `make test` run prints a per-case `PASS`/`FAIL` table ending with:

```
Results: 14 passed, 0 failed
```

Compile errors are reported with a line number and a meaningful message, e.g.
`error: line 12: undeclared identifier 'x'`.

---

## Language Features

- **Types:** `integer` (i64), `boolean` (i1), `real` (double)
- **Declarations:** `var` blocks with grouped names; global and local scope
- **Control flow:** `if`/`then`/`else`, `while`/`do`, `for`/`to`/`downto`
- **Subprograms:** `procedure` and `function` with value parameters and return
  values (assign to the function name to return)
- **I/O:** `write` / `writeln` for strings, integers, reals and booleans
- **Command line:** `readarg(n)` reads the n-th CLI argument as an integer
- **Operators:** `+ - * /`, `div`, `mod`, `and`, `or`, `not`, and the relations
  `= <> < <= > >=`
- **Comments:** `{ ... }`, `(* ... *)` and `// ...`
- **Casts:** integer ↔ real promotion; `trunc` for real → integer

See [`TUTORIAL.md`](TUTORIAL.md) for the full grammar and implementation walkthrough.

---

## Folder Structure

```
.
├── Makefile             # Build orchestration (Flex + Bison + LLVM)
├── setup.sh             # One-command toolchain install + version check
├── run_tests.sh         # Compile & run every test program, check outputs
├── README.md            # This file
├── TUTORIAL.md          # Full step-by-step implementation tutorial
├── assginment.md        # Original assignment specification
├── src/
│   ├── lexer.l          # Flex lexical analyzer (regexes → tokens)
│   ├── parser.y         # Bison grammar (CFG + semantic actions → AST)
│   ├── ast.hpp          # Abstract Syntax Tree node definitions + type system
│   ├── error.hpp        # Error / warning reporting (line, message)
│   ├── codegen.hpp      # LLVM code generator interface
│   ├── codegen.cpp      # LLVM IR generation + inline semantic analysis
│   └── main.cpp         # Driver: parse → codegen → llc → clang
├── tests/
│   ├── factor.pas       # Prime factorization
│   ├── isprime.pas      # Primality test
│   ├── fibonacci.pas    # N-th Fibonacci number
│   └── pidigits.pas     # First N digits of pi (Machin's formula)
└── build/               # Generated by make (lex.yy.cpp, parser.tab.*, *.o)
```

> `build/`, the `minipascal` binary, and all generated `*.ll` / `*.o` / test
> executables are produced by the build and are git-ignored.

---

## Documentation

- **[TUTORIAL.md](TUTORIAL.md)** — complete walkthrough: environment setup,
  lexical analysis, grammar & semantic actions, the AST, type checking, LLVM IR
  generation, linking, and debugging tips.
- **[assginment.md](assginment.md)** — the original assignment requirements.
