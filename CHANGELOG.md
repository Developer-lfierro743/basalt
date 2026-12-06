# Changelog

All notable changes to Basalt are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and Basalt uses
semantic-ish versioning over its bootstrap stages while it is early:
breaking language changes bump the minor version until 1.0.

> ⚠️ Basalt is in early alpha. Anything before 1.0 may change incompatibly,
> and bugs are expected. See "Project status and known limitations" in the
> README.

## [Unreleased]

## [0.1.0] — 2026-12-06

Stage 0: the first working Basalt compiler.

### Added

- **Bootstrap compiler (`src/basaltc.c`)**, hand-written in C:
  lexer → parser → strict checker → C11 codegen.
- **Language v0.1 (`.bsl`)**: `make function` / `make main function`,
  `make constant`, `import`, types `whole`/`small`/`byte`/`fraction`/
  `truth`/`text`/`nothing`, `if`/`while`, `break`/`continue`, casts
  (`as TYPE`), and builtins `text_length`, `whole_to_text`,
  `fraction_to_text`.
- **Strict checker**: no implicit conversions (fitting literals only),
  definite assignment, `text` move semantics (use-after-move is an error),
  missing-return analysis, loop-carried move detection, import cycles,
  duplicate/missing entry point.
- **Native backend**: `.bsl` → readable C11 → native binary (`make test`).
- **WebAssembly Phase A backend**: `basaltc --wasm` emits a no-libc C
  runtime (host `basalt.print_*` imports, bump-arena allocator); clang
  links plain wasm32 MVP, runnable under Node (`make wasm`, `tools/run-wasm.js`).
- Examples: `examples/hello.bsl`, `examples/game_loop.bsl`
  (headless fixed-timestep game loop).
- Tests: seven `tests/bad_*.bsl` expected-failure programs and runnable
  `tests/good_*.bsl` programs (casts, imports, control flow).
- Documentation: `docs/SPEC.md`, `docs/MEMORY-MODEL.md`,
  `docs/ROADMAP.md`, `docs/wasm-gc-plan.md`.

### Known limitations

- `list of T` and structs are not yet implemented (stage 2+); the compiler
  rejects them with a clear error.
- Native Wasm-GC emitter not yet implemented (stage 3).
- Division by a zero variable is undefined behaviour (literal zero is a
  compile error).
- Wasm arena allocator: 256 KiB, no reuse within a run.
