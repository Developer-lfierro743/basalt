# Basalt FAQ

## General

### What is Basalt?
Basalt is a statically-typed, compiled systems programming language designed for performance, safety, and developer ergonomics. It follows the bootstrapping tradition of Go, Rust, and Zig: the compiler is written in C99 (Stage 0) with the goal of rewriting itself in Basalt (Stage 1) to eliminate the C dependency.

### Why another systems language?
Existing languages make different trade-offs. Basalt aims for:
- **Explicit memory management** without a GC (like C/Rust/Zig)
- **Self-hosting from day one** — the compiler is the first real program
- **Minimal syntax** — `make` for declarations, no semicolons needed
- **Built-in list type** — no manual malloc/free for dynamic arrays
- **Fast compile times** — single-pass C99 emitter, no LLVM dependency

### What stage is the project at?
**Stage 0 (complete):** Functional C99 bootstrap compiler with lexer, parser, type checker, and codegen. Emits C → native binary via `cc`.

**Stage 1 (in progress):** Self-hosting compiler written in Basalt.

### Is it production-ready?
No. Stage 0 is a working prototype for language design iteration. Expect breaking changes.

---

## Language Design

### Why `make` for declarations?
`make struct`, `make function` is unambiguous and grep-able. No confusion with variable declarations (`let`). Mirrors Rust's `struct`/`fn` but with a single keyword.

### Why no semicolons?
The parser uses layout (indentation + newlines) like Go. Semicolons are optional and only needed for multiple statements on one line.

### What's with `list of T`?
Built-in dynamic array. No manual memory management:

```basalt
let xs: list of whole = [1, 2, 3];
xs.push(4);
print(xs[2]);  -- 3
```

### How does `print` work for different types?
The compiler dispatches at codegen time:
- `print(42)` → `bsl_print_long_long(42)`
- `print("hi")` → `bsl_print("hi")`
- `print(x)` where `x: whole` → `bsl_print_long_long(bsl_x)`

### Can I write `if` as an expression?
Not yet. Stage 0 only supports `if` as a statement. Expression form planned for Stage 1.

### What about generics / parametric polymorphism?
Not in Stage 0. `list of T` is the only parameterized type, handled specially in the type checker. Full generics planned for Stage 2.

---

## Compiler

### How do I build the compiler?
```bash
make                    # gcc/clang, produces ./basaltc
CC=clang make           # use clang
CC=aarch64-linux-android26-clang make  # Android cross-compile
```

### What's the pipeline?
```
source.basalt → lexer → parser → typechecker → codegen → out.c → cc → binary
```

Each stage is a separate C file, easy to audit.

### Why emit C instead of LLVM/assembly?
- **Simplicity** — no heavy deps, compiles in <1s
- **Portability** — runs anywhere C runs
- **Debuggable** — read `out.c` to see exactly what's generated
- **Bootstrap-friendly** — Stage 1 will emit C too, then eventually native

### How does the type checker work?
Two passes:
1. **Collect** — register structs, functions, their signatures in symbol tables
2. **Check** — walk AST, resolve types, verify calls/assignments, report errors

Errors include location and expected vs actual types.

### What's `arena.h`?
A bump-pointer allocator (4MB default). All AST nodes, strings, symbols allocate from it — single `free(arena.base)` at end. No per-node malloc/free overhead.

---

## Runtime

### What's in `basalt_runtime.h`?
Header-only C runtime linked into every compiled program:
- `bsl_print(const char*)` — puts()
- `bsl_print_long_long(long long)` — printf("%lld")
- `BslList` — dynamic array: `new`, `push`, `get`, `len`, `free`
- `bsl_read_file`, `bsl_str_len`, `bsl_char_at` — file/string ops

### How are lists implemented?
```c
typedef struct { void** data; long long len; long long cap; } BslList;
```
Grows 2x on push. Elements are `void*` — type info erased at runtime (Stage 0 limitation).

---

## Development

### How do I add a language feature?
1. **Lexer** — add token kind, keyword/symbol recognition
2. **AST** — add ExprKind/StmtKind/DeclKind variant
3. **Parser** — add parse function, wire into expression/declaration parsing
4. **Typecheck** — add type resolution, symbol table entries, checking rules
5. **Codegen** — add C emission for new construct
6. **Test** — add `test_feature.basalt`, verify output

### How do I run tests?
```bash
for t in test*.basalt; do
  ./basaltc "$t" -o "${t%.basalt}.c" &&
  cc -std=c99 -O2 -Iruntime "${t%.basalt}.c" -o "${t%.basalt}" &&
  ./"${t%.basalt}"
done
```

### Where's the CI?
`.github/workflows/ci.yml` — builds on Ubuntu/macOS/Windows, runs all tests.

### Can I contribute?
Yes. See [CONTRIBUTING.md](CONTRIBUTING.md). Small PRs welcome:
- Test cases for edge cases
- Error message improvements
- Documentation fixes
- Performance tweaks

---

## Troubleshooting

### "Type error: Let binding type mismatch"
You declared `let x: whole = "string"`. Fix the type or the value.

### "Undefined function 'foo'"
Function not declared, or typo in name. Check `make function foo(...)`.

### "error: expected identifier or '(' before 'void'"
Usually a struct field missing semicolon. Check generated `out.c`.

### Segfault on run
Likely `print(whole)` without type annotation — variable inferred as `text`. Add `: whole` to `let`.

### Build fails on Android/Termux
```bash
# Use NDK clang, limit jobs
CC=aarch64-linux-android26-clang CARGO_BUILD_JOBS=1 make
```

---

## Roadmap Questions

### When will Stage 1 be done?
When the lexer, parser, and codegen compile themselves. No fixed date — it's the priority.

### Will there be a package manager?
Stage 2: module system with `import "path"` and local packages. Central registry later.

### Windows support?
Yes. C99 + `cc` (MSVC clang-cl or MinGW) works. CI tests Windows.

### WASM target?
Stage 4. Stage 0 emits C → can compile with `emcc` already. Native WASM backend later.

### GC or borrow checker?
Planned for Stage 3: reference counting with cycle detection, or optional borrow checker. Not decided.

---

## Misc

### Why the name "Basalt"?
Dark, dense, volcanic rock — solid foundation. Also: **Ba**sic **S**ystems **ALT**ernative.

### Logo?
SVG in `editors/vscode/icons/basalt-icon.svg` — volcanic crystal.

### Community?
GitHub Issues/Discussions. No Discord/Slack yet.

### License?
MIT — see [LICENSE](LICENSE).