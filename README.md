<p align="center">
  <img src="https://raw.githubusercontent.com/Developer-lfierro743/basalt/main/editors/vscode/icons/basalt-icon.svg" alt="Basalt" width="128" height="128">
</p>

<h1 align="center">Basalt</h1>

<p align="center">
  <strong>A systems programming language with a self-hosting compiler</strong><br>
  Stage 0: C99 bootstrap → Stage 1: Basalt self-hosted
</p>

<p align="center">
  <a href="https://github.com/Developer-lfierro743/basalt/actions/workflows/ci.yml"><img src="https://github.com/Developer-lfierro743/basalt/actions/workflows/ci.yml/badge.svg" alt="CI"></a>
  <a href="https://opensource.org/licenses/MIT"><img src="https://img.shields.io/badge/license-MIT-blue.svg" alt="License"></a>
  <a href="https://c99.org"><img src="https://img.shields.io/badge/C-C99-orange.svg" alt="C99"></a>
  <a href="https://github.com/Developer-lfierro743/basalt/releases"><img src="https://img.shields.io/github/v/release/Developer-lfierro743/basalt" alt="Release"></a>
</p>

---

## Overview

Basalt is a statically-typed, compiled systems language designed for performance and safety. The compiler is being rewritten from scratch in C99 (Stage 0) with the goal of self-hosting in Basalt itself (Stage 1), following the proven bootstrapping path of Go, Rust, and Zig.

**Current status: Stage 0 — functional C compiler with type checker**

## Features

| Category | Status | Details |
|----------|--------|---------|
| **Core Language** | ✅ | Structs, functions, let bindings, if/while, binary ops |
| **Type System** | ✅ | whole (i64), fraction (f64), truth (bool), text (string), list, custom types |
| **Type Checker** | ✅ | Semantic analysis, symbol tables, function signatures, error reporting |
| **Lists** | ✅ | Literals `[1,2,3]`, runtime `BslList` with push/get/len |
| **Codegen** | ✅ | C99 emitter, native binary via `cc` |
| **Bootstrap** | 🚧 | Stage 1 self-hosting in progress |

## Quick Start

```bash
# Build the Stage 0 compiler
git clone https://github.com/Developer-lfierro743/basalt
cd basalt
make                    # produces ./basaltc

# Compile a Basalt program
./basaltc examples/hello.basalt -o hello.c
cc -std=c99 -O2 -Iruntime hello.c -o hello
./hello
```

## Language Syntax

```basalt
-- Struct definition
make struct Point {
    x: whole,
    y: whole,
}

-- Function with params and return type
make function add(a: whole, b: whole) -> whole {
    a + b
}

-- List literals and control flow
make function main() -> void {
    let points: list of Point = [
        { x: 0, y: 0 },
        { x: 3, y: 4 },
        { x: 6, y: 8 }
    ];

    let i: whole = 0;
    while i < points.len - 1 {
        let d = distance(points[i], points[i + 1]);
        print("segment ");
        print(i);
        print(": ");
        print(d);
        print("\n");
        i = i + 1;
    }
}
```

### Keywords
`make` `function` `struct` `let` `if` `else` `while` `return` `list` `of` `true` `false` `as`

### Types
| Keyword | C Equivalent | Description |
|---------|--------------|-------------|
| `whole` | `long long` | 64-bit signed integer |
| `fraction` | `double` | 64-bit floating point |
| `truth` | `bool` | Boolean |
| `text` | `const char*` | UTF-8 string |
| `list of T` | `BslList*` | Dynamic array |
| `void` | `void` | No return value |

## Architecture

```
┌─────────────┐    ┌──────────┐    ┌─────────────┐    ┌────────────┐    ┌───────────┐    ┌──────┐
│  source.basalt │───▶│  Lexer   │───▶│   Parser    │───▶│ Typecheck  │───▶│ Codegen  │───▶│ out.c │
└─────────────┘    └──────────┘    └─────────────┘    └────────────┘    └───────────┘    └──────┘
                                                                                              │
                                                                                              ▼
                                                                                    ┌──────────────┐
                                                                                    │    cc/gcc    │
                                                                                    └──────────────┘
                                                                                              │
                                                                                              ▼
                                                                                    ┌──────────────┐
                                                                                    │ native binary│
                                                                                    └──────────────┘
```

**Components:**
- `src/arena.h` — bump-pointer allocator (4MB default)
- `src/lexer.c/h` — tokenizer with keywords, numbers, strings, symbols
- `src/parser.c/h` — recursive descent parser (structs, functions, expressions, lists)
- `src/ast.h` — TypeKind, ExprKind, StmtKind, DeclKind
- `src/typecheck.c/h` — semantic analysis, symbol tables, function signatures
- `src/codegen.c/h` — C99 emitter with print dispatch, struct layout, main translation
- `runtime/basalt_runtime.h` — `bsl_print`, `bsl_print_long_long`, `BslList`, file/string ops

## Pipeline

```
.basalt → lexer → parser → type_checker → codegen → out.c → cc → native binary
```

## Building from Source

### Prerequisites
- C99 compiler (`gcc`, `clang`, or `cc`)
- `make`

### Build
```bash
make            # Release build (O2)
make clean      # Clean artifacts
```

### Cross-compilation (Android/Termux)
```bash
CC=aarch64-linux-android26-clang make
```

## Testing

```bash
# Run all test programs
for t in test*.basalt; do
  ./basaltc "$t" -o "${t%.basalt}.c" &&
  cc -std=c99 -O2 -Iruntime "${t%.basalt}.c" -o "${t%.basalt}" &&
  ./"${t%.basalt}"
done
```

## Project Structure

```
basalt/
├── .github/
│   ├── workflows/ci.yml          # CI: build + test on Ubuntu/macOS/Windows
│   ├── ISSUE_TEMPLATE/           # Bug report, feature request templates
│   └── pull_request_template.md
├── Docs/
│   ├── FAQ.md                    # Frequently asked questions
│   └── CONTRIBUTING.md           # Contribution guide
├── AGENTS.md                     # Machine-readable guide for AI agents
├── LICENSE                       # MIT (root for GitHub)
├── runtime/
│   └── basalt_runtime.h          # C runtime: print, lists, file I/O, string ops
├── src/
│   ├── arena.h                   # Bump allocator
│   ├── ast.h                     # AST type definitions
│   ├── lexer.c / lexer.h         # Lexical analyzer
│   ├── parser.c / parser.h       # Recursive descent parser
│   ├── typecheck.c / typecheck.h # Semantic analyzer
│   ├── codegen.c / codegen.h     # C99 code generator
│   └── main.c                    # Compiler driver
├── test*.basalt                  # Test programs (hello, structs, lists, errors)
├── makefile                      # Build script
├── README.md
```

## Roadmap

| Stage | Goal | Status |
|-------|------|--------|
| **0** | C99 bootstrap compiler with type checker | ✅ Done |
| **1** | Self-hosting: lexer/parser/codegen in Basalt | 🚧 In progress |
| **2** | Module system, separate compilation | ⏳ |
| **3** | Memory safety (borrow checker / RC) | ⏳ |
| **4** | WASM backend, cross-platform stdlib | ⏳ |

## Contributing

1. Fork the repo
2. Create a feature branch: `git checkout -b feature/amazing-feature`
3. Make changes with tests
4. Run `make` and verify all tests pass
5. Submit a PR

See [Docs/CONTRIBUTING.md](Docs/CONTRIBUTING.md) for details.

## For AI Agents

See [AGENTS.md](AGENTS.md) for machine-readable project guide: structure, pipeline, key files, build/test commands, language reference.

## License

MIT License — see [Docs/LICENSE](Docs/LICENSE) for details.

---

<p align="center">
  <sub>Built with ❤️ following the Go/Rust/Zig bootstrapping tradition</sub>
</p>