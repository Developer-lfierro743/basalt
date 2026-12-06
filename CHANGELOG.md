# Changelog

All notable changes to Basalt are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and Basalt uses
semantic-ish versioning over its bootstrap stages while it is early:
breaking language changes bump the minor version until 1.0.

> ⚠️ Basalt is in early alpha. Anything before 1.0 may change incompatibly,
> and bugs are expected. See "Project status and known limitations" in the
> README.

## [Unreleased]

### Stage 1b, slice 1 — the lexer, written in Basalt

- Added `src/bsl/lexer.bsl`: the Basalt lexer implemented in Basalt
  (tokenizes a `.bsl` file given as argv[1], prints `kind|line|col|lexeme`).
  `make test` diffs its output against the C compiler's new `--tokens`
  oracle mode on `tests/lexer_src*.bsl` — byte-identical token streams
  (also verified on both examples and on lexer.bsl itself, 1451 tokens).
- Added `basaltc --tokens <file.bsl>` oracle mode (stage-1b parity tool).
- Added `exit_with(whole)` builtin (native: exit status; wasm: trap), so
  Basalt-written tools can fail properly.
- Parser/checker/codegen slices are next; the lexer is slice 1 of 4.

### Changed

- **`text_length` now borrows** its argument instead of consuming it
  (consistent with `list_length`). Programs that relied on the old
  consume-and-free behaviour still work: the argument is now freed at its
  normal scope-exit/return point. `tests/bad_move.bsl` is unaffected
  (it moves via a user function parameter).

## [0.2.0] — 2026-12-06

Stage 1a: lists and host I/O pulled forward (decision: option B) so the
compiler can be rewritten in Basalt. Stage 1b (the rewrite itself) is next.

### Added

- **`list of T`** for `T` in `whole/small/byte/fraction/truth/text`:
  literals (`[1, 2, 3]`, contextual `[]`), indexing (`xs[i]`,
  bounds-checked runtime trap), index assignment (`xs[i] = v`), and
  builtins `list_length` (borrows), `list_get` (copy for `text`),
  `list_push` (append in place, first arg must be a variable).
  Lists are owned values: move on assign/pass/return, freed at scope exit.
- **Text/host builtins** (all borrow `text` args): `byte_at`,
  `text_of_byte`, `text_slice`, `read_file`, `write_file` (native;
  traps in the wasm sandbox), `arg_count`, `arg_at` (native CLI args;
  wasm: 0 / trap). Out-of-bounds/file errors are loud runtime traps.
- Tests: `good_lists.bsl`, `good_io.bsl`, and `bad_list_move.bsl`,
  `bad_list_mixed.bsl`, `bad_index_nonlist.bsl` (now 10 expected-failure
  tests). `make wasm` also runs the lists test under Node.

### Changed

- Generated `main` is now `int main(int argc, char **argv)` and registers
  args via `basalt_set_args`. On wasm32 clang exports this symbol as
  `__main_argc_argv`; the Makefile and `tools/run-wasm.js` were updated
  accordingly. Behaviour of stage-0 programs is unchanged.

### Known limitations

- No lists of lists, no list/text constants, no structs yet.
- Wasm file I/O and argv trap (no host FS yet).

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
