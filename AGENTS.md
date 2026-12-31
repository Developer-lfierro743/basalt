# AGENTS.md — Basalt Project Guide for AI Agents

## Project Overview

**Basalt** — A systems programming language with a self-hosting compiler.
- **Stage 0 (current):** C99 bootstrap compiler (`src/`, `runtime/`)
- **Stage 1 (goal):** Self-hosted compiler written in Basalt
- **Repo:** https://github.com/Developer-lfierro743/basalt

## Repository Structure

```
basalt/
├── .github/workflows/ci.yml      # CI: build + test on Ubuntu/macOS/Windows
├── Docs/
│   ├── FAQ.md                    # Human/AI reference: language, compiler, troubleshooting
│   └── CONTRIBUTING.md           # Contribution workflow, code standards
├── LICENSE                       # MIT (root for GitHub detection)
├── README.md                     # Project overview, quick start, syntax, roadmap
├── makefile                      # Build: `make` → ./basaltc
├── runtime/
│   └── basalt_runtime.h          # C runtime: bsl_print, BslList, file/string ops
├── src/
│   ├── arena.h                   # Bump allocator (4MB)
│   ├── ast.h                     # TypeKind, ExprKind, StmtKind, DeclKind
│   ├── lexer.c / lexer.h         # Tokenizer
│   ├── parser.c / parser.h       # Recursive descent parser
│   ├── typecheck.c / typecheck.h # Semantic analysis, symbol tables
│   ├── codegen.c / codegen.h     # C99 emitter
│   └── main.c                    # Driver: lex→parse→typecheck→codegen
└── test*.basalt                  # Test programs
```

## Key Files for AI Agents

| Task | Primary Files |
|------|---------------|
| **Understand language** | `Docs/FAQ.md`, `README.md` (Language Syntax section) |
| **Add language feature** | `src/lexer.h/c` → `src/ast.h` → `src/parser.c` → `src/typecheck.c` → `src/codegen.c` |
| **Fix type checker bug** | `src/typecheck.c/h` |
| **Fix codegen bug** | `src/codegen.c/h` |
| **Run tests** | See "Testing" below |
| **Build compiler** | `make` |

## Language Quick Reference (Stage 0 Subset)

### Syntax
```basalt
make struct Point { x: whole, y: whole }
make function add(a: whole, b: whole) -> whole { a + b }
make function main() -> void {
    let xs: list of whole = [1, 2, 3]
    print(42)
    print("hello")
}
```

### Types
| Keyword | C Type | Description |
|---------|--------|-------------|
| `whole` | `long long` | 64-bit signed integer |
| `fraction` | `double` | 64-bit float |
| `truth` | `bool` | Boolean |
| `text` | `const char*` | UTF-8 string |
| `list of T` | `BslList*` | Dynamic array |
| `void` | `void` | No return |

### Keywords
`make` `function` `struct` `let` `if` `else` `while` `return` `list` `of` `true` `false`

## Build & Test Commands

```bash
# Build compiler
make                    # gcc/clang → ./basaltc
CC=clang make           # Use clang
CC=aarch64-linux-android26-clang make  # Android cross-compile

# Compile a Basalt program
./basaltc test.basalt -o out.c
cc -std=c99 -O2 -Iruntime out.c -o test_app
./test_app

# Run all tests
for t in test*.basalt; do
  ./basaltc "$t" -o "${t%.basalt}.c" &&
  cc -std=c99 -O2 -Iruntime "${t%.basalt}.c" -o "${t%.basalt}" &&
  ./"${t%.basalt}"
done
```

## Compiler Pipeline

```
source.basalt
    │
    ▼
lexer.c → TokenList (keywords, numbers, strings, symbols)
    │
    ▼
parser.c → Program* (AST: structs, functions, stmts, exprs)
    │
    ▼
typecheck.c → semantic analysis, symbol tables, errors
    │
    ▼
codegen.c → out.c (C99: structs, functions, main, print dispatch)
    │
    ▼
cc -std=c99 -O2 -Iruntime out.c -o binary
    │
    ▼
native executable
```

## Symbol Tables (typecheck.c)

Three environments per scope:
- `types` — struct name → `Type*`
- `variables` — let-bound name → `Type*`
- `functions` — function name → `FuncSig { return_type, param_types[], param_count }`

Scopes nest via `type_env_create(arena, parent)`.

## Print Dispatch (codegen.c)

| Basalt | Emitted C |
|--------|-----------|
| `print(42)` | `bsl_print_long_long(42)` |
| `print("hi")` | `bsl_print("hi")` |
| `print(x)` where `x: whole` | `bsl_print_long_long(bsl_x)` |

## Adding a Language Feature (Order Matters)

1. `src/lexer.h/c` — token kind, keyword/symbol
2. `src/ast.h` — `ExprKind`/`StmtKind`/`DeclKind` variant
3. `src/parser.c` — parse function, precedence
4. `src/typecheck.c` — type resolution, checking rules
5. `src/codegen.c` — C emission
6. `runtime/basalt_runtime.h` — if runtime support needed

## Test Files

| File | Purpose |
|------|---------|
| `test.basalt` | Hello world, basic print |
| `test_params.basalt` | Function params/returns |
| `test_list.basalt` | List literals `[1,2,3]` |
| `test_type_err*.basalt` | Type checker errors |
| `test_full.basalt` | Combined features |

## Common Patterns

### Arena Allocation
```c
Arena arena = arena_create(1024 * 1024 * 4);
void* ptr = arena_alloc(&arena, size);  // 8-byte aligned, OOM → exit(1)
free(arena.base);  // single free at end
```

### String Slices
```c
typedef struct { const char* ptr; size_t len; } StrSlice;
// Print: fprintf(out, "%.*s", (int)s.len, s.ptr)
```

### Type Kinds (ast.h)
```c
TYPE_WHOLE, TYPE_FRACTION, TYPE_TRUTH, TYPE_TEXT, TYPE_LIST, TYPE_CUSTOM, TYPE_VOID
```

## CI Configuration

`.github/workflows/ci.yml` — builds on Ubuntu/macOS/Windows, runs all tests.

## Links for Humans

- **README.md** — Overview, quick start, syntax, roadmap
- **Docs/FAQ.md** — Detailed Q&A (casual voice)
- **Docs/CONTRIBUTING.md** — Workflow, standards, commit format
- **LICENSE** — MIT