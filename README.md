<div align="center">

# Basalt

**Basalt can be for humans and ai agents!**

</div>

<div align="center">

[![CI](https://github.com/Developer-lfierro743/basalt/actions/workflows/ci.yml/badge.svg)](https://github.com/Developer-lfierro743/basalt/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
![Status](https://img.shields.io/badge/status-stage%202%20%C2%B7%20early%20alpha-orange)
![Source files](https://img.shields.io/badge/source-.basalt-blue)

</div>

---

> **⚠️ Project status — early alpha.** Basalt is a young language in active development. The stage-0 compiler works and is tested, but **bugs are expected**, the language and compiler may change incompatibly between versions, and Basalt is **not ready for production use**. Found a bug? Please [file an issue](https://github.com/Developer-lfierro743/basalt/issues) with a minimal `.basalt` reproduction — see [Contributing](#contributing).

Basalt source files use the `.basalt` extension. The language is lean and strict: a small frozen core (v0.1), a strict compile-time checker, and strict memory rules — compiled ahead-of-time, never interpreted at runtime.

Basalt exists because the languages already tried for game work — Rust, Go, KMP, and Java among them — were too bloated for the job. Basalt aims at the opposite end: a small language that gets out of the way, with rules the compiler enforces instead of conventions the programmer has to remember.

---

## Quick start

**Requirements:** a C11 compiler (`cc`, `gcc`, or `clang`) and `make`.

For the WebAssembly target you additionally need `clang` (with `wasm-ld`) and Node.js to run the test host.

```sh
git clone https://github.com/Developer-lfierro743/basalt.git
cd basalt

make        # builds build/basaltc — the stage-0 bootstrap compiler
make test   # runs the full test suite (native + expected-failure tests)
```

Compile and run the hello-world example:

```sh
./build/basaltc examples/hello.basalt -o build/hello.c
cc -O2 -std=c11 build/hello.c -o build/hello -lm
./build/hello
```

Output:

```
Hello, Basalt!
total: 20
answer: 22
doubled price: 3
total is at least 20
word length: 6
1
2
3
```

Compile the same program to WebAssembly (plain wasm32 MVP) and run it:

```sh
make wasm   # basaltc --wasm -> clang wasm32 -> Node host (tools/run-wasm.js)
```

---

## Hello, Basalt

```basalt
make function greet(name: text) -> text {
    return "Hello, " + name + "!"
}

make main function {
    let greeting: text = greet("Basalt")
    print greeting

    let total: whole = 40 + 2
    if total >= 42 {
        print "answer found"
    }
}
```

See [`examples/hello.basalt`](examples/hello.basalt) for the fuller tour and [`examples/game_loop.basalt`](examples/game_loop.basalt) for a headless fixed-timestep game loop written in pure Basalt.

---

## The language at a glance (v0.1, frozen)

Comments start with `//`. A program is a sequence of top-level forms:

```basalt
import "other.basalt"

make constant LIMIT: whole = 100

make function add(a: whole, b: whole) -> whole {
    return a + b
}

make main function {
    print add(1, 2)
}
```

| Concept | Syntax |
|---|---|
| **Entry point** (exactly one) | `make main function { ... }` |
| **Functions** | `make function name(p: TYPE) -> TYPE` (`-> nothing` = void) |
| **Constants** | `make constant NAME: TYPE = literal` |
| **Variables** | `let x: TYPE = expr` · `let x: TYPE` (assigned later) |
| **Control flow** | `if / else if / else`, `while`, `break`, `continue`, `return` |
| **Output** | `print expr` (any scalar or `text`) |
| **Casts** | `expr as TYPE` |
| **Operators** | `or and not` · `== != < <= > >=` · `+ - * / %` · unary `-` |
| **Imports** | `import "path.basalt"` (merge; relative to the importing file) · `import "path.basalt" as Name` (namespaced: `Name.func`, `Name.Struct`, `Name.CONST`) |
| **Structs** | `make struct Point { x: whole, y: whole }` · literal `Point { x: 1, y: 2 }` · `p.x`, `p.x = 9` |
| **Block comments** | `(* ... *)` and `/* ... */` (ignored by the lexer) |
| **FFI / C interop** | `import "path.cbasalt"` — declare C functions/types for retro-compatibility with graphics libraries (SDL3, WebGPU, etc). See `basalt_std.basalt` for FFI stubs. |

**Types:** `whole` (i64) · `small` (i32) · `byte` (u8) · `fraction` (f64) · `truth` (bool) · `text` (owned string) · `nothing` (void) · `list of T` (owned list, nesting depth ≤ 2; literals `[1, 2, 3]`, indexing `xs[i]`, index assignment `xs[i] = v`) · declared struct names (`Point`, `Label`, …; owned values with deep-copy field reads).

**Builtins:** `text_length(text) -> whole`, `whole_to_text(whole) -> text`, `fraction_to_text(fraction) -> text`. `+` on `text` concatenates.

Lists: `list_length(xs)`, `list_get(xs, i)`, `list_push(xs, v)` (append in place), `list_clone(xs)` (deep copy). Stage-1a text/host: `byte_at`, `text_of_byte`, `text_slice`, `read_file`, `write_file` (native; trap in wasm), `arg_count`, `arg_at`, `exit_with`. `print` accepts any scalar or `text` (not lists).

The full grammar, checker rules, and error catalogue are in [`docs/SPEC.md`](docs/SPEC.md).

---

## Strict by design

Basalt does not trust the programmer, politely:

- **No implicit conversions.** `whole` and `fraction` never mix silently. The only slack is *fitting literal narrowing* (`let b: byte = 7` is fine, `= 700` is an error). Everything else needs an explicit `as TYPE` cast or a builtin such as `whole_to_text`.
- **Use-before-assign is a compile error.** A `let` without a value must be assigned on every path before it is read.
- **Owned values move.** Assigning, passing, or returning a `text`, list, or struct value moves it. Using it afterwards is a compile error. `print`, comparisons, and list/field indexing borrow — they do not move (owned-element reads return deep copies).
- **Type errors are compile errors.** `let x: whole = 1.5` fails at compile time (try it: `tests/bad_type.basalt`). There are no runtime type surprises.

```basalt
make function length_of(s: text) -> whole {
    return text_length(s)
}

let msg: text = "hello"
let n: whole = length_of(msg)   // msg is moved into the call
print msg                       // error: use after move
```

Memory ownership rules (R1–R8), and how they map to the C and WebAssembly backends, are documented in [`docs/MEMORY-MODEL.md`](docs/MEMORY-MODEL.md).

---

## Backends

- **Native (C11)** — `basaltc file.basalt -o out.c`, then build with any C11 compiler. This is the primary, fully verified backend. Both compilers (the C bootstrap and the self-hosted Basalt compiler) emit it.
- **WebAssembly, Phase A (plain wasm32 MVP)** — `basaltc --wasm` emits C with a no-libc runtime: printing goes through host imports (`basalt.print_i32/print_i64/print_f64/print_bool/print_str`) and allocation is a bump arena inside the instance. Verified under Node via `make wasm`; the same ABI works in a browser host. See [`docs/wasm-gc-plan.md`](docs/wasm-gc-plan.md).
- **WebAssembly, Phase B (native Wasm-GC emitter)** — planned for stage 3.

---

## Editor support

A declarative VS Code extension lives in [`editors/vscode/`](editors/vscode/): syntax highlighting for `.basalt` (TextMate grammar, qualified names like `Math.Point` included), bracket matching and comment toggling, block folding, and snippets. It contains no runtime code, and no VSIX is bundled or published — package it yourself:

```sh
cd editors/vscode
npx @vscode/vsce package            # produces basalt-0.1.0.vsix
code --install-extension basalt-0.1.0.vsix
```

Alternatives (development host, copying the folder into your extensions directory) are in [`editors/vscode/README.md`](editors/vscode/README.md).

---

## Bootstrap roadmap

How does a new language compile itself before it exists? It can't — that is the chicken-and-egg problem, and Basalt solves it head-on:

| Stage | Goal | Status |
|---|---|---|
| 0 | Hand-written C bootstrap compiler (`src/basaltc.c`) emitting C11 + wasm32 | ✅ Done, verified |
| 1 | Rewrite `basaltc` in Basalt (1a: lists + host IO ✅ · 1b: lexer ✅ parser ✅ checker ✅ codegen ✅) | ✅ Done — fixed-point verified |
| 2 | Self-hosted compiler is home base (2.0: nested lists ✅ · 2.1: structs ✅ · 2.2: modules ✅) | In progress |
| 3 | Native Wasm-GC emitter; Strata engine host ABI | Planned |

Details, entry/exit criteria, risks, and open questions: [`docs/ROADMAP.md`](docs/ROADMAP.md).

---

## Repository layout

```text
basalt/
├── README.md            <- this file
├── LICENSE              <- MIT
├── Makefile             <- build / test / wasm targets
├── CHANGELOG.md
├── CONTRIBUTING.md
├── docs/
│   ├── FAQ.md             <- frequently asked questions
│   ├── SPEC.md                <- v0.1 language specification
│   ├── MEMORY-MODEL.md  <- ownership and move rules
│   ├── ROADMAP.md       <- stages 0-4, backends, risks
│   └── wasm-gc-plan.md  <- wasm32 Phase A (done) / Wasm-GC Phase B plan
├── editors/
│   └── vscode/          <- VS Code extension (grammar + snippets, no bundled VSIX)
├── examples/            <- hello.basalt, game_loop.basalt
├── tests/               <- bad_*.basalt must fail; good_*.basalt must run
├── tools/
│   └── run-wasm.js      <- Node host runner for Phase-A wasm32 modules
└── src/
    ├── basaltc.c        <- stage-0 compiler, hand-written in C
    └── bsl/
        ├── lexer.basalt    <- stage-1b slice 1: lexer library (in Basalt)
        ├── lexer_main.basalt <- lexer command-line driver
        ├── parser.basalt   <- stage-1b slice 2: parser library (in Basalt)
        ├── parser_main.basalt <- parser command-line driver
        ├── checker.basalt  <- stage-1b slice 3: checker library (in Basalt)
        ├── checker_main.basalt <- checker command-line driver
        ├── codegen.basalt  <- stage-1b slice 4: codegen library (in Basalt)
        └── codegen_main.basalt <- full Basalt compiler driver (lex→parse→check→emit)
```

---

## Documentation

| Document | Contents |
|---|---|
| [`docs/FAQ.md`](docs/FAQ.md) | Frequently asked questions, straight answers |
| [`docs/SPEC.md`](docs/SPEC.md) | Grammar, types, checker rules, error catalogue |
| [`docs/MEMORY-MODEL.md`](docs/MEMORY-MODEL.md) | Ownership, moves, C/wasm mappings |
| [`docs/ROADMAP.md`](docs/ROADMAP.md) | Bootstrap stages, Strata integration plan |
| [`docs/wasm-gc-plan.md`](docs/wasm-gc-plan.md) | WebAssembly strategy (Phase A done, Phase B planned) |
| [`CHANGELOG.md`](CHANGELOG.md) | Release history |

---

## Project status and known limitations

**Works today (stages 0–2.2, verified by `make test` and `make wasm`):** the frozen v0.1 syntax plus stage-2 structs, nested lists, and namespaced module imports (`import "x.basalt" as Name` — `Name.func`, `Name.Struct`, `Name.CONST`; the plain merge form unchanged); the strict checker; both compilers (C bootstrap and self-hosted Basalt — fixed-point verified in `make test`); both examples running natively; seventeen `bad_*.basalt` programs correctly rejected with matching error lines; runnable `good_*.basalt` programs (casts, imports, lists, nested lists, structs, modules, host IO, conditional moves) matching expected output; merge and namespaced imports with exact cycle detection; text byte access and native file/argv host builtins; the Phase-A wasm32 backend from both compilers (lists, nested lists, and structs included; file IO/argv trap in the sandbox); and the declarative VS Code extension for `.basalt` in `editors/vscode/`. Lexer, parser, checker, and codegen each have parity harnesses against the C compiler (`--tokens`, `--ast`, `--check`, behaviour diffs).

**Not yet implemented:** struct forward references (declare before use), list nesting deeper than 2, deeper module features beyond namespaced imports (visibility, re-exports), text/list constants, a wasm host filesystem/argv, FFI/host ABI implementation beyond the documented `import "path.cbasalt"` declarations (see `basalt_std.basalt` for FFI stubs — retro-compatibility with C graphics libraries is stage-4 planned work — see `docs/ROADMAP.md`), PQC (Kyber, Dilithium, Sphincs+) is stage-4 planned work, and a Wasm-GC native emitter (stage 3).

**Known limitations (bugs may exist beyond these):**

- Division by a zero *variable* is undefined behaviour (only literal zero is a compile error).
- A value moved in one branch may leak on the other branch (leak-safe by design; see MEMORY-MODEL R8).
- The wasm arena is 256 KiB, never reused within a run; `read_file`/`write_file`/`arg_at` trap in wasm (no host FS/argv yet).
- Known bug: `list_push`ing a list variable into a `list of list` can crash (use-after-free of the moved argument). Avoid nested-list pushes until this is fixed.
- Structs and list nesting are declare-before-use / depth-limited by design (see SPEC); forward references are a later stage.
- This is an early alpha: expect crashes, wrong codegen edge cases, and breaking changes. Please report what you find.

---

## Contributing

Bug reports and contributions are welcome — see [`CONTRIBUTING.md`](CONTRIBUTING.md). In short: `make test` and `make wasm` must pass, expected-failure tests go in `tests/bad_*.basalt`, runnable tests in `tests/good_*.basalt`, and bug reports need a minimal `.basalt` reproduction.

---

## License

Released under the [MIT License](LICENSE). Copyright © 2026 Luis (Developer-lfierro743).