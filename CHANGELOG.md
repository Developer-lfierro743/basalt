# Changelog

All notable changes to Basalt are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and Basalt uses
semantic-ish versioning over its bootstrap stages while it is early:
breaking language changes bump the minor version until 1.0.

> ⚠️ Basalt is in early alpha. Anything before 1.0 may change incompatibly,
> and bugs are expected. See "Project status and known limitations" in the
> README.

## [Unreleased]

### Stage 2.2 — modules (namespaced imports)

- **`import "path.basalt" as Name`** in both compilers: the imported file's
  top-level declarations are reachable only through the namespace —
  functions `Name.f(...)` and structs as types and literals
  (`Name.Point`, `Name.Point { x: 1, y: 2 }`). Constants are **not**
  exposed through a namespace yet (referencing `Name.LIMIT` is a
  compile error; a later stage will decide their story). A namespaced
  import does **not** merge into the global namespace, so unqualified
  use of an aliased declaration is a compile error. The legacy merge
  form `import "path.basalt"` is unchanged.
- Duplicate namespace names are compile errors (`duplicate module
  alias`), including two different files under the same alias.
  Qualification is single-level: `Name.member` only — no nested
  `a.b.c` namespace syntax.
- Implementation: neither compiler merges namespaced declarations into
  the global tables. The C bootstrap keeps per-namespace side lists
  (`g_ns_funcs`/`g_ns_structs`) and prefixes generated C symbols
  (`bsl_ns_m_fn_add`, `BasaltStruct_m_Point`, `BasaltListm_Point`); the
  Basalt-side compiler parks aliased imports in `%%NSBEGIN/%%NSEND`
  regions with an `NSM|` member table and emits the same prefixed
  symbols. Dump output shows qualified source text, so both parsers
  stay byte-identical. Import-cycle and missing-file detection apply
  to both forms.
- VS Code extension (`editors/vscode/`): declarative language support for
  `.basalt` files — TextMate syntax highlighting (qualified names like
  `Math.Point` included), bracket matching/comment toggling, block
  folding, and snippets. No runtime code and no bundled VSIX: package it
  with `npx @vscode/vsce package` or run it from a development host (see
  `editors/vscode/README.md`).
- Tests: `tests/good_modules.basalt` (expected output diffed in `make
  test`); `tests/bad_module_unknown.basalt` (unknown namespace member),
  `tests/bad_module_unqualified.basalt` (unqualified use), and
  `tests/bad_module_dup.basalt` (duplicate alias) are all rejected.
  Deeper module features (visibility, re-exports) are not designed yet —
  early alpha, expect this surface to evolve.

### Stage 2.1 — structs

- **`make struct Name { field: type ... }`** in both compilers:
  struct types, literals (`Point { x: 1, y: 2 }` — every field exactly
  once), field access (`p.x`, deep-copying owned fields), field
  assignment (`p.x = 9`, also nested paths `a.b.c = v`), structs as
  parameters/returns/list elements. Declare-before-use enforced by
  both parsers; containment cycles, duplicate fields, unknown fields,
  and missing literal fields are compile errors in both checkers.
- Ownership: structs move like `text`/lists; generated per-struct
  clone/free functions handle owned fields recursively (native + wasm).
- Tests: `good_structs.basalt` across parser/checker/codegen parity and
  wasm; `bad_struct_field.basalt`, `bad_struct_missing.basalt` rejected by
  both checkers with matching error lines. Fixed-point remains green.
- Next in Stage 2: modules (namespaced imports).

### Stage 2.0 — nested lists (depth 2)

- **`list of list of T`** in both compilers: literals, indexing
  (`grid[1][2]`), index assignment, `list_push` on sublists obtained
  via variables, deep-copy semantics on index reads of nested lists
  (mutating a fetched sublist does not affect the parent). Nesting
  deeper than 2 is rejected by both checkers (`tests/bad_list_deep.basalt`).
  Runtime helpers for `BasaltListList<Elem>` are emitted by both
  codegens (native + wasm). Tests: `tests/good_nested.basalt` across
  parser/checker/codegen parity and wasm.
- Basalt-side import expansion now detects cycles exactly
  (seen-path set) instead of only by depth limit.
- Next in Stage 2: structs (2.1), then modules.

### Fixed

- `@line:col` dump suffixes and ELSEIF tags from slice 4 are now also
  exercised on nested-list programs (dump type strings recurse).

### Stage 1b, slice 4 — codegen in Basalt + FIXED-POINT REACHED 🎉

- Added `src/bsl/codegen.basalt` (+ `codegen_main.basalt` driver): the full
  C11/wasm32 code generator in Basalt over the checked dump (runtime
  text, per-type list helpers, free insertion with moved-tracking —
  reusing the checker state machinery). Behaviour parity with the C
  compiler is diffed in `make test`; `--wasm` output verified under
  Node (`make wasm`).
- **Fixed-point achieved:** the Basalt compiler (lexer+parser+checker+
  codegen pipeline in `src/bsl/`) compiled by the C bootstrap produces
  a compiler (gen2) that compiles the Basalt compiler sources again
  (gen3) with identical behaviour over the suite — now a permanent
  `make test` section. **Stage 1 exit criterion met: Basalt compiles
  itself.** Stage 2 (lists of lists, structs, modules) is next.
- Dump format: `else if` chains now emit an `ELSEIF` line (C dump,
  Basalt parser, checker, and codegen updated together), removing the
  ambiguity with plain else blocks starting with `if`.

### Fixed

- **Codegen string-buffer truncation:** generated C for long text
  literals (>~1 KB) was silently truncated by a fixed 1024-byte buffer
  in `sb_addf` (found via the wasm runtime fraction formatter). Now
  dynamically sized. Any user program with long literals was affected.
- Checker/codegen IF handling now restores the pre-branch snapshot
  before checking/generating the else branch (previously else branches
  inherited then-branch moved flags — false positives on valid code
  using large if-else chains, found when self-checking).

### Stage 1b, slice 3 — the checker, written in Basalt

- Added `src/bsl/checker.basalt`: full strict checker in Basalt over the
  parser dump (symbol/function tables as text lists; branch/loop
  snapshot merging mirrors the C checker, including may-be-moved and
  always-returns fallthrough rules). Verdict parity with the C
  compiler's `--check` oracle (stdout `OK` / `ERROR <line>` + exit
  status) is diffed in `make test` over both examples, all `good_*.basalt`,
  `lexer_src*.basalt`, and all `bad_*.basalt` — all matching, including exact
  error line numbers.
- Dump lines now carry a ` @line:col` suffix (C dump and Basalt parser
  updated together; parser parity re-verified) so checker diagnostics
  can report source lines.
- The Basalt parser/checker drivers now expand `import` by token
  splicing (`expand_imports` in the parser library; depth limit 16
  guards cycles in this slice).
- Parser dump now groups CONST lines before FUNC/MAIN lines, matching
  the C dump's list order.

### Stage 1b, slice 2 — the parser, written in Basalt

- Added `src/bsl/parser.basalt`: recursive-descent parser in Basalt
  (imports the lexer library; state-list convention documented in the
  file header) printing an AST dump byte-identical to the C compiler's
  `--ast` oracle. `make test` parity-diffs it on lexer_src1/2, both
  examples, and good_lists; also verified on lexer.basalt itself.
  Limitations: `import` is rejected in this slice; diagnostics go to
  stdout with exit status 1 (harness checks exit codes for bad input).
- Added `list_clone(xs)` builtin (borrow → deep copy; text elements
  duplicated) to the C bootstrap, plus `tests/good_clone.basalt`.
- `src/bsl/lexer.basalt` is now a library (its `main` moved to
  `src/bsl/lexer_main.basalt`) so other stage-1b files can import it.

### Fixed

- **Conditional-move soundness (checker + codegen):** a value moved in
  only one branch of an `if` without `else`, or inside a `while` body,
  was previously restored to its pre-branch state afterwards, allowing
  use-after-move and double-free at block exit on the taken path
  (found by the Basalt parser double-freeing at runtime). Merged state
  is now may-be-moved = dead (reassign before use), except a
  then-branch that always returns. Regression tests:
  `tests/bad_cond_move.basalt`, `tests/good_cond_reassign.basalt`.
- Codegen `text_length` now borrows in generated code too (matching the
  checker), instead of marking the argument consumed there.

### Stage 1b, slice 1 — the lexer, written in Basalt

- Added `src/bsl/lexer.basalt`: the Basalt lexer implemented in Basalt
  (tokenizes a `.basalt` file given as argv[1], prints `kind|line|col|lexeme`).
  `make test` diffs its output against the C compiler's new `--tokens`
  oracle mode on `tests/lexer_src*.basalt` — byte-identical token streams
  (also verified on both examples and on lexer.basalt itself, 1451 tokens).
- Added `basaltc --tokens <file.basalt>` oracle mode (stage-1b parity tool).
- Added `exit_with(whole)` builtin (native: exit status; wasm: trap), so
  Basalt-written tools can fail properly.
- Parser/checker/codegen slices are next; the lexer is slice 1 of 4.

### Changed

- **`text_length` now borrows** its argument instead of consuming it
  (consistent with `list_length`). Programs that relied on the old
  consume-and-free behaviour still work: the argument is now freed at its
  normal scope-exit/return point. `tests/bad_move.basalt` is unaffected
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
- Tests: `good_lists.basalt`, `good_io.basalt`, and `bad_list_move.basalt`,
  `bad_list_mixed.basalt`, `bad_index_nonlist.basalt` (now 10 expected-failure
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
- **Language v0.1 (`.basalt`)**: `make function` / `make main function`,
  `make constant`, `import`, types `whole`/`small`/`byte`/`fraction`/
  `truth`/`text`/`nothing`, `if`/`while`, `break`/`continue`, casts
  (`as TYPE`), and builtins `text_length`, `whole_to_text`,
  `fraction_to_text`.
- **Strict checker**: no implicit conversions (fitting literals only),
  definite assignment, `text` move semantics (use-after-move is an error),
  missing-return analysis, loop-carried move detection, import cycles,
  duplicate/missing entry point.
- **Native backend**: `.basalt` → readable C11 → native binary (`make test`).
- **WebAssembly Phase A backend**: `basaltc --wasm` emits a no-libc C
  runtime (host `basalt.print_*` imports, bump-arena allocator); clang
  links plain wasm32 MVP, runnable under Node (`make wasm`, `tools/run-wasm.js`).
- Examples: `examples/hello.basalt`, `examples/game_loop.basalt`
  (headless fixed-timestep game loop).
- Tests: seven `tests/bad_*.basalt` expected-failure programs and runnable
  `tests/good_*.basalt` programs (casts, imports, control flow).
- Documentation: `docs/SPEC.md`, `docs/MEMORY-MODEL.md`,
  `docs/ROADMAP.md`, `docs/wasm-gc-plan.md`.

### Known limitations

- `list of T` and structs are not yet implemented (stage 2+); the compiler
  rejects them with a clear error.
- Native Wasm-GC emitter not yet implemented (stage 3).
- Division by a zero variable is undefined behaviour (literal zero is a
  compile error).
- Wasm arena allocator: 256 KiB, no reuse within a run.
