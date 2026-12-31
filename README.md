# Basalt — Stage 0 C Compiler Redesign

A from-scratch rewrite of the Basalt programming language compiler in C99, following the bootstrapping pattern (Go→Go, Rust→Rust, Zig→Zig).

## Status

**Stage 0 complete** — functional C compiler that:
- Parses Basalt source → AST
- Type checks with semantic analysis
- Emits C99 → compiles to native binary via `cc`
- Supports: structs, functions, let bindings, if/while, binary ops, list literals

## Quick Start

```bash
make                    # builds ./basaltc
./basaltc test.basalt -o out.c
cc -std=c99 -O2 -Iruntime out.c -o basalt_app
./basalt_app
```

## Language Syntax (Stage 0 Subset)

```basalt
make struct Point {
    x: whole,
    y: whole,
}

make function add(a: whole, b: whole) -> whole {
    a + b
}

make function main() -> void {
    let p: whole = add(10, 20);      -- prints 30 (let side-effect)
    let xs: list of whole = [1, 2, 3]; -- list literal
    print(p);                         -- prints 30
    print("done");
}
```

**Types:** `whole` (i64), `fraction` (f64), `truth` (bool), `text` (string), `list of T`, `void`, custom structs

**Keywords:** `make`, `function`, `struct`, `let`, `if`, `else`, `while`, `return`, `list`, `of`, `true`, `false`

## Architecture

```
src/
  main.c         # driver: lex → parse → typecheck → codegen
  lexer.c/h      # tokenizer (keywords, numbers, strings, symbols)
  parser.c/h     # recursive descent parser
  ast.h          # TypeKind, ExprKind, StmtKind, DeclKind
  typecheck.c/h  # semantic analysis, symbol tables, function signatures
  codegen.c/h    # C99 emitter: structs, functions, main, print dispatch
  arena.h        # bump-pointer allocator (4MB default)
runtime/
  basalt_runtime.h # bsl_print, bsl_print_long_long, BslList, file/string ops
```

## Pipeline

```
.basalt → lexer → parser → type_checker → codegen → out.c → cc → native binary
```

## Features

| Feature | Status |
|---------|--------|
| Structs | ✅ |
| Functions with params/returns | ✅ |
| Let bindings (type inference + explicit) | ✅ |
| Binary ops (`+ - * / == != < > <= >=`) | ✅ |
| If/else, while | ✅ |
| List literals `[1, 2, 3]` | ✅ |
| Print dispatch (whole→bsl_print_long_long, text→bsl_print) | ✅ |
| Type checker (semantic errors) | ✅ |
| Implicit return (last expr in function) | ✅ |

## Type Checker Errors

```bash
$ ./basaltc bad.basalt
Type error: Let binding type mismatch: declared whole, got text
Type checking failed
```

## Next: Stage 1 Self-Hosting

Write `lexer.basalt`, `parser.basalt`, `codegen.basalt` in Basalt, compile with Stage 0, then Stage 1 compiles itself — eliminating the C dependency (Go/Rust/Zig pattern).

## License

MIT