# Contributing to Basalt

Basalt is an early-stage language. Contributions — bug reports, tests,
documentation, and code — are welcome. Please read this short guide first.

## ⚠️ Early development warning

Basalt is at stage 0 (early alpha). The language, checker, and backends will
change, sometimes incompatibly. Bugs are expected; see "Known limitations" in
the [README](README.md). If you use Basalt today, you are helping shake out
an experimental compiler — thank you.

## Building and testing

Requirements: a C11 compiler (`cc`/`gcc`/`clang`) and `make`. For the wasm
target: `clang` + `wasm-ld` and Node.js.

```sh
make        # build build/basaltc
make test   # native examples + all tests/bad_*.basalt rejected + good_*.basalt output diff
make wasm   # .basalt -> wasm32 (Phase A), run under Node
```

Both `make test` and `make wasm` must pass before any change is merged.
CI runs exactly these commands on Ubuntu (`.github/workflows/ci.yml`).

## Reporting bugs

Bugs in a compiler are only useful with a reproduction. Please include:

1. A **minimal `.basalt` program** that triggers the problem (chop it down
   until it almost stops reproducing — then add one line back).
2. The exact commands you ran (`basaltc` flags, `cc`/`clang`, `node`).
3. The **expected** behaviour vs the **actual** output (paste the exact
   error message, with `file:line:col`, or the wrong program output).
4. Your environment: OS/architecture, compiler versions, Basalt commit
   (`git rev-parse --short HEAD`).

Use the [bug report template](.github/ISSUE_TEMPLATE/bug_report.md) — or just
make sure the four points above are covered.

Especially valuable bug reports:

- A program the checker **accepts but should reject** (type error, use-after
  -move, use-before-assign, missing return, …) — i.e. a new `tests/bad_*.basalt`.
- Native C output that **miscompiles** or crashes at runtime.
- Native vs wasm **output divergence** for the same `.basalt` program.
- A crash/hang inside `basaltc` itself (any input that does this is a
  release-blocking bug).

## Adding tests

- Expected to **fail compilation**: `tests/bad_<name>.basalt`, with a `//`
  comment at the top explaining the expected error. `make test` rejects
  anything in `tests/bad_*.basalt` that compiles.
- Expected to **run**: `tests/good_<name>.basalt`, with the expected output in a
  leading comment. If it should be checked by `make test`, add its expected
  output to the diff step in the `Makefile`.
- Keep tests minimal — if a test needs a paragraph to explain, split it.

## Code conventions

- `src/basaltc.c` is a single-file C11 program (the bootstrap compiler).
  Keep it that way for now; compile clean with `-Wall -Wextra`.
- Prefer adding checker rules + a `bad_*.basalt` test together: a rule without
  a test is a rumour.
- Native and wasm codegen must stay behaviourally identical. If you change
  one runtime, change/check the other (`make test` + `make wasm`).
- Documentation honesty is a feature: never document a feature as working
  until a test proves it. Update `docs/SPEC.md` / `docs/MEMORY-MODEL.md`
  with behaviour changes, and add a `CHANGELOG.md` entry.

## Pull requests

1. Fork, branch from `main`, keep changes focused.
2. Run `make test` and `make wasm` locally.
3. Fill in the PR template checklist.
4. Describe *why*, not just *what* — especially for checker/language changes.

## Design principles (please respect them in proposals)

- Lean core over kitchen-sink features; every feature must earn its place.
- No implicit conversions; explicit casts (`as TYPE`).
- Memory rules are checked, not remembered.
- Ahead-of-time compilation only; no interpreter.
- Stage discipline: see `docs/ROADMAP.md` before proposing large features
  (lists, structs, Wasm-GC) — they have planned stages.
