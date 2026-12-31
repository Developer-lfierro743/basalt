# Basalt FAQ 🤘

## General

### What the fuck is Basalt?
Basalt is a statically-typed, compiled systems language built for speed, safety, and not wanting to kill yourself. We're following the Go/Rust/Zig playbook: write the compiler in C99 first (Stage 0), then rewrite the fucker in Basalt itself (Stage 1) so we can yeet the C dependency entirely.

### Why another systems language? We have enough already
Yeah well, existing ones make trade-offs I hate:
- **Explicit memory** without GC (like C/Rust/Zig) — I manage my shit
- **Self-hosting from day one** — the compiler IS the first real program
- **Minimal syntax** — `make` for declarations, no semicolons unless you want them
- **Built-in lists** — no manual malloc/free for dynamic arrays, that's stupid
- **Fast compiles** — single-pass C99 emitter, no LLVM dragging ass

### What stage is this shit at?
**Stage 0 (done):** Working C99 bootstrap compiler — lexer, parser, type checker, codegen. Emits C → `cc` → native binary.

**Stage 1 (WIP):** Self-hosting compiler written in Basalt. The endgame.

### Is it production-ready?
Fuck no. Stage 0 is a prototype for iterating on language design. Breaking changes guaranteed. Don't build your startup on this yet 😂

---

## Language Design

### Why `make` for declarations?
`make struct`, `make function` — unambiguous, grep-able, no confusion with `let` bindings. Rust does `struct`/`fn` but separate keywords. One keyword rules them all.

### Why no semicolons?
Parser uses layout (indentation + newlines) like Go. Semicolons optional, only needed if you cram multiple statements on one line like a psycho.

### What's with `list of T`?
Built-in dynamic array. Zero manual memory management:

```basalt
let xs: list of whole = [1, 2, 3];
xs.push(4);
print(xs[2]);  -- 3
```

It just works. No `malloc`, no `free`, no bullshit.

### How does `print` work for different types?
Compiler dispatches at codegen time like a boss:
- `print(42)` → `bsl_print_long_long(42)`
- `print("hi")` → `bsl_print("hi")`
- `print(x)` where `x: whole` → `bsl_print_long_long(bsl_x)`

You don't think about it. It just prints right.

### Can I write `if` as an expression?
Not yet. Stage 0 only does `if` as statement. Expression form coming in Stage 1. Patience.

### What about generics / parametric polymorphism?
Not in Stage 0. `list of T` is the only parameterized type, handled special in the type checker. Full generics planned for Stage 2. Chill.

---

## Compiler

### How do I build this thing?
```bash
make                    # gcc/clang, pops out ./basaltc
CC=clang make           # use clang instead
CC=aarch64-linux-android26-clang make  # Android cross-compile (Termux gang 📱)
```

### What's the pipeline?
```
source.basalt → lexer → parser → typechecker → codegen → out.c → cc → binary
```

Each stage = separate C file. Easy to audit, easy to unfuck when things break.

### Why emit C instead of LLVM/assembly?
- **Simplicity** — no heavy deps, compiles in <1s
- **Portability** — runs anywhere C runs
- **Debuggable** — read `out.c` to see exactly what the compiler shat out
- **Bootstrap-friendly** — Stage 1 emits C too, then eventually native

### How does the type checker work?
Two passes, no magic:
1. **Collect** — register structs, functions, signatures in symbol tables
2. **Check** — walk AST, resolve types, verify calls/assignments, scream if wrong

Errors show location + expected vs actual. You'll know exactly what you fucked up.

### What's `arena.h`?
Bump-pointer allocator (4MB default). All AST nodes, strings, symbols allocate from it — single `free(arena.base)` at end. No per-node malloc/free overhead. Fast as fuck.

---

## Runtime

### What's in `basalt_runtime.h`?
Header-only C runtime linked into every compiled program:
- `bsl_print(const char*)` — `puts()`
- `bsl_print_long_long(long long)` — `printf("%lld")`
- `BslList` — dynamic array: `new`, `push`, `get`, `len`, `free`
- `bsl_read_file`, `bsl_str_len`, `bsl_char_at` — file/string ops

### How are lists implemented?
```c
typedef struct { void** data; long long len; long long cap; } BslList;
```
Grows 2x on push. Elements are `void*` — type info erased at runtime (Stage 0 limitation). Deal with it.

---

## Development

### How do I add a language feature?
1. **Lexer** — add token kind, keyword/symbol recognition
2. **AST** — add ExprKind/StmtKind/DeclKind variant
3. **Parser** — add parse function, wire into expression/declaration parsing
4. **Typecheck** — add type resolution, symbol table entries, checking rules
5. **Codegen** — add C emission for new construct
6. **Test** — add `test_feature.basalt`, verify output

Touch files in that order. Don't skip steps or you'll regret it.

### How do I run tests?
```bash
for t in test*.basalt; do
  ./basaltc "$t" -o "${t%.basalt}.c" &&
  cc -std=c99 -O2 -Iruntime "${t%.basalt}.c" -o "${t%.basalt}" &&
  ./"${t%.basalt}"
done
```

### Where's the CI?
`.github/workflows/ci.yml` — builds on Ubuntu/macOS/Windows, runs all tests. Green = good.

### Can I contribute?
Yes. See [Docs/CONTRIBUTING.md](Docs/CONTRIBUTING.md). Small PRs welcome:
- Test cases for edge cases
- Error message improvements (make them less confusing)
- Documentation fixes
- Performance tweaks

---

## Troubleshooting

### "Type error: Let binding type mismatch"
You wrote `let x: whole = "string"`. Fix the type or the value. Compiler's not psychic.

### "Undefined function 'foo'"
Function not declared, or typo in name. Check `make function foo(...)`. Case matters.

### "error: expected identifier or '(' before 'void'"
Usually a struct field missing semicolon. Check generated `out.c` — it tells you the line.

### Segfault on run
Likely `print(whole)` without type annotation — variable inferred as `text`. Add `: whole` to `let`. Type checker catches this now but Stage 0 had bugs.

### Build fails on Android/Termux
```bash
# Use NDK clang, limit jobs so you don't OOM kill your phone
CC=aarch64-linux-android26-clang CARGO_BUILD_JOBS=1 make
```

Phone has 8GB RAM, don't be greedy 📱💀

---

## Roadmap Questions

### When will Stage 1 be done?
When the lexer, parser, and codegen compile themselves. No fixed date — it's the only priority right now.

### Will there be a package manager?
Stage 2: module system with `import "path"` and local packages. Central registry later. Don't hold your breath.

### Windows support?
Yes. C99 + `cc` (MSVC clang-cl or MinGW) works. CI tests Windows. It builds.

### WASM target?
Stage 4. Stage 0 emits C → compile with `emcc` already works. Native WASM backend later.

### GC or borrow checker?
Planned for Stage 3: reference counting with cycle detection, or optional borrow checker. Not decided yet. Both have trade-offs.

---

## Misc

### Why the name "Basalt"?
Dark, dense, volcanic rock — solid foundation. Also: **Ba**sic **S**ystems **ALT**ernative. Sounds metal 🤘

### Logo?
SVG in `editors/vscode/icons/basalt-icon.svg` — volcanic crystal. Looks sick.

### Community?
GitHub Issues/Discussions. No Discord/Slack yet. Maybe later if people give a shit.

### License?
MIT — see [Docs/LICENSE](Docs/LICENSE). Do whatever, just don't sue me.