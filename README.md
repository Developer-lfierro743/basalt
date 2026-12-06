# Basalt

Basalt is Luis's general-purpose programming language. Source files use the
`.bsl` extension. It is designed to be English-readable, lean, and strict:
a small frozen core (v0.1), a strict compile-time checker, and strict
memory rules — all compiled ahead-of-time, never interpreted at runtime.

Basalt exists because the languages Luis already tried for his game work —
Rust, Go, KMP, and Java among them — were too bloated for what he wants to
build. Basalt aims at the opposite end: a small language that gets out of
the way, with rules the compiler enforces instead of conventions the
programmer has to remember.

## The bootstrap answer (read this first)

How does a new language compile itself before it exists? It can't — that's
the chicken-and-egg problem, and Basalt solves it head-on:

- **Stage 0 — hand-written C compiler (`src/basaltc.c`).** The first
  `basaltc` is written by hand in C. It reads frozen Basalt v0.1 syntax,
  type/move-checks it, and emits C11. C is chosen because a C compiler is
  available practically everywhere Basalt will ever want to run.
- **Stage 1 — rewrite `basaltc` in Basalt.** Stage 0 compiles the Basalt
  source of the new compiler, producing `basaltc` v1. From here on the
  compiler is ordinary Basalt code.
- **Stage 2 — self-hosted, with lists and modules.** The compiler now
  compiles itself (see the fixed-point test in `docs/ROADMAP.md`) and grows
  the bigger language features a real compiler needs.
- **Stage 3 — native Wasm-GC emitter, and beyond.** A direct Wasm-GC
  backend joins the C backend; later stages harden native targets and the
  Strata integration. See `docs/ROADMAP.md` for stages 0–4, entry/exit
  criteria, backend strategy, and risks.

Stage 0 is **done and verified** (see "Honest status" below): the C
bootstrap compiles the examples natively and to plain wasm32, and
`make test` passes.

## A first program

```basalt
// examples/hello.bsl is the fuller version of this
make main function {
    let greeting: text = "Hello, " + "Basalt"
    print greeting
}
```

## Language at a glance (frozen v0.1)

Comments start with `//`. A file is a sequence of top-level forms:

```basalt
import "other.bsl"

make constant LIMIT: whole = 100

make function add(a: whole, b: whole) -> whole {
    return a + b
}

make main function {
    print add(1, 2)
}
```

- Exactly one `make main function {}` per program. Functions that return
  nothing use `-> nothing` (void).
- Types: `whole`, `small`, `byte`, `fraction`, `truth`, `text`, `nothing`.
  Lists are **not** part of v0.1 — they are a stage-2 feature.
- Statements: `let name: TYPE = expr`, `let name: TYPE` (assigned later),
  `name = expr`, `if {} else if {} else {}`, `while {}`, `return [expr]`,
  `print expr`, `break`, `continue`.
- Expressions: `or`, `and`, `not`; `== != < <= > >=`; `+ - * / %`; unary
  `-`; calls `f(...)`; casts ``expr as TYPE``; literals `123`, `1.5`,
  `true`, `"text"`. `+` on text concatenates.
- Builtins: `text_length(text) -> whole`, `whole_to_text(whole) -> text`,
  `fraction_to_text(fraction) -> text`. `print` accepts any scalar or text.

### The strict checker

Basalt does not trust the programmer, politely:

- **No implicit conversions.** `whole` and `fraction` never mix silently.
  The only slack is *fitting literal narrowing* (e.g. the literal `5` may
  initialise a `small`). Anything else needs an explicit ``as TYPE`` cast.
- **Use-before-assign is a compile error.** A `let` without a value must be
  assigned on every path before it is read.
- **Text moves.** Assigning, passing, or returning a `text` value moves it.
  Using it afterwards is a compile error (see `tests/bad_move.bsl`).
  `print` borrows — printing a text value does not move it.
- **Type errors are compile errors.** `let x: whole = 1.5` must fail
  (see `tests/bad_type.bsl`). There is no runtime type-error surprise.

## Repository layout

```
/root/basalt
├── README.md                  <- this file
├── Makefile                   <- build, test, and wasm targets
├── docs/
│   ├── SPEC.md                <- v0.1 language specification
│   ├── MEMORY-MODEL.md        <- ownership/move rules
│   ├── ROADMAP.md             <- stages 0-4, backends, Strata plan, risks
│   └── wasm-gc-plan.md        <- Phase A wasm32 (done) / Phase B Wasm-GC plan
├── examples/
│   ├── hello.bsl              <- greeting, functions, arithmetic, if/while
│   └── game_loop.bsl          <- headless fixed-timestep game loop
├── tests/                     <- bad_*.bsl must fail; good_*.bsl must run
├── tools/
│   └── run-wasm.js            <- Node host runner for Phase-A wasm32 modules
└── src/
    └── basaltc.c              <- stage-0 compiler, hand-written in C (done)
```

Build and run (stage 0, verified):

```sh
make                                   # builds build/basaltc
make test                              # examples + all bad/good tests
./build/basaltc examples/hello.bsl -o build/hello.c
cc build/hello.c -o build/hello && ./build/hello
make wasm                              # .bsl -> wasm32, runs under Node
```

## Build and run

The compiler CLI:

```
basaltc file.bsl -o out.c     # emits C11 (native)
basaltc --wasm file.bsl -o out.c   # emits no-libc C for clang wasm32
```

Stage-0 build and run (all verified — `make test` passes, exit 0):

```sh
make                                   # builds build/basaltc
./build/basaltc examples/hello.bsl -o build/hello.c
cc build/hello.c -o build/hello && ./build/hello
# expected-failure tests really should fail:
./build/basaltc tests/bad_move.bsl -o build/bad_move.c   # error: use-after-move
./build/basaltc tests/bad_type.bsl -o build/bad_type.c   # error: type mismatch
```

WebAssembly Phase A is **done and verified**: `basaltc --wasm` emits C with
a no-libc runtime (host printing via `basalt.print_*` imports, bump-arena
allocation), clang links it to plain wasm32 MVP, and `make wasm` runs both
examples under Node with output identical to native. A native Wasm-GC
emitter (stage 3) is still planned — see `docs/wasm-gc-plan.md`.

## Honest status

- **Done and verified (stage 0):** the frozen v0.1 syntax, the strict
  checker (no implicit conversions beyond fitting literals, definite
  assignment, text move rules, missing-return analysis), `basaltc` in C
  emitting C11, both examples running natively, seven `bad_*.bsl` programs
  correctly rejected, two extra `good_*.bsl` programs matching expected
  output, imports, and the Phase-A wasm32 backend (`make wasm`, Node).
  Full spec: `docs/SPEC.md`, memory rules: `docs/MEMORY-MODEL.md`.
- **Not in stage 0:** lists (stage-2 spec only — rejected with an error in
  v0.1 programs), modules beyond a plain `import`, structs, a native
  Wasm-GC emitter (stage 3), and any Strata host-function ABI (designed
  later; see `docs/ROADMAP.md`).
- **Known stage-0 limits:** division by a zero variable is undefined
  behaviour (only literal zero is caught); a `text` moved in one branch of
  an `if` may leak under the other branch (leak-safe by design, see
  MEMORY-MODEL R8); the wasm arena is 256 KiB with no reuse until the
  instance exits; ASan could not be run on the dev phone (its allocator
  cannot initialise under this environment — native runs were checked with
  glibc `MALLOC_CHECK_`/`MALLOC_PERTURB_` instead).

## Where to go next

- `docs/ROADMAP.md` — bootstrap stages 0–4 with entry/exit criteria, the
  self-compile fixed-point test, backend strategy, the Strata: Primordial
  integration plan, and risks/open questions.
- `examples/game_loop.bsl` — what "a game in Basalt" looks like with no
  graphics: a fixed-timestep accumulator in `fraction`, `whole` entity
  coordinates, and chase logic in functions.
