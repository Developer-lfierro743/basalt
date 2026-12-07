# Basalt roadmap

Basalt is Luis's general-purpose language (`.basalt` files, English-readable
syntax, strict checker, strict memory), built for his game work because
the languages he tried — Rust, Go, KMP, Java — were too bloated for it.
This document covers the bootstrap stages, self-hosting criteria, backend
strategy, the Strata: Primordial integration plan, and risks/open
questions. The frozen v0.1 syntax in `../README.md` governs everything
stage 0 builds; this roadmap must not quietly invent new v0.1 syntax.

## The bootstrap problem, and the answer

A language cannot compile itself before it exists. Basalt's answer:

1. **Stage 0:** hand-written C compiler `basaltc` (`src/basaltc.c`) that
   compiles Basalt v0.1 to C11.
2. **Stage 1:** rewrite `basaltc` *in Basalt*, compiled by stage 0.
3. **Stage 2:** self-hosted compiler in Basalt, grown with lists/modules.
4. **Stage 3:** native Wasm-GC emitter alongside the C backend.
5. **Stage 4:** hardening — more native targets, a real host ABI, and
   Basalt in anger inside Strata.

## Stages 0–4

### Stage 0 — hand-written C compiler

- **Goal:** `basaltc` in C17/C11-style C at `src/basaltc.c`. CLI:
  `basaltc file.basalt -o out.c` emits C11. Implements exactly the frozen
  v0.1 syntax (types `whole, small, byte, fraction, truth, text, nothing`;
  no lists), the strict checker (no implicit conversions beyond fitting
  literal narrowing, use-before-assign, use-after-move, type errors; text
  moves on assign/pass/return, `print` borrows), and builtins
  `text_length`, `whole_to_text`, `fraction_to_text`.
- **Entry:** frozen v0.1 syntax agreed (this repo's README); examples
  `hello.basalt` / `game_loop.basalt` and expected-failure tests written against
  it; `Makefile` producing `build/basaltc`.
- **Exit:** `make` builds `build/basaltc`; both examples compile via
  `basaltc <file>.basalt -o <out>.c`, then with `cc`, and run correctly
  (greeting/arithmetic/if/while/fraction output; game loop ticks and
  terminates); `tests/bad_move.basalt` (use-after-move of `text`) and
  `tests/bad_type.basalt` (`whole = 1.5`) are rejected with diagnostics;
  positive tests pass. No lists anywhere.

### Stage 1 — compiler rewritten in Basalt

- **Goal:** `basaltc` itself written in Basalt (using only stage-0
  features — scalars, `text`, functions, recursion), compiled by the
  stage-0 compiler. This proves the language is sufficient to build its
  own tooling before it grows.
- **Stage 1a (done, decision update):** the "only stage-0 features"
  premise proved impossible — stage-0 Basalt cannot read a single
  character of input, read/write files, or hold a collection. By explicit
  decision (option B), lists and minimal host/text builtins were pulled
  forward from stage 2 into the C bootstrap first: `list of T` with
  indexing/`list_push`/`list_length`/`list_get`, plus `byte_at`,
  `text_of_byte`, `text_slice`, `read_file`, `write_file`, `arg_count`,
  `arg_at` (native; wasm traps for FS/argv). **Stage 1b slice 1 (done):**
  the lexer rewritten in Basalt (`src/bsl/lexer.basalt`) — token streams
  byte-identical to the C lexer, parity-diffed in `make test` against the
  C compiler's `--tokens` oracle. **Stage 1b slice 2 (done):** the
  recursive-descent parser in Basalt (`src/bsl/parser.basalt`) — AST dumps
  byte-identical to the C `--ast` oracle. **Stage 1b slice 3 (done):**
  the checker in Basalt (`src/bsl/checker.basalt`) — verdicts (OK /
  ERROR line + exit status) byte-identical to the C `--check` oracle
  over the full good/bad/example suite. **Stage 1b slice 4 (done):**
  codegen in Basalt (`src/bsl/codegen.basalt`) — generated programs
  behaviour-identical to the C compiler's, native and wasm32.
  **Stage 1 exit met:** the self-compile fixed-point test passes in
  `make test` (gen2 compiles the compiler sources; gen3 behaviour
  diffs clean). Stage 2 (lists of lists, structs, modules) is next.
- **Entry:** stage-0 exit met; stage-0 compiler trusted as the reference.
- **Exit:** the Basalt-written compiler passes the same test suite as
  stage 0 (examples run identically, expected-failure tests still fail),
  **and the self-compile fixed-point test passes:** the stage-1 compiler
  source compiled by stage 0 produces a compiler whose behaviour is
  identical to the stage-1 compiler compiled by itself (compile the
  compiler with each, run both over the whole test suite, diff results).

### Stage 2 — self-hosted, lists and modules

- **Goal:** the compiler lives full-time in Basalt and compiles itself as
  a matter of routine (fixed-point test re-run with the stage-2 compiler
  on both sides). Add the features a growing language needs: lists of
  lists (**2.0, done**), structs (**2.1, done**), and a module system on
  top of the plain `import "x.basalt"` form (**2.2, done** — namespaced
  imports; deeper module features remain). Compiler data structures
  (ASTs, symbol tables) become expressible properly.
- **Stage 2.2 (done): namespaced imports.** `import "x.basalt" as Name`
  loads a file under a namespace — functions `Name.f(...)`, structs as
  types/literals (`Name.Point`, `Name.Point { x: 1, y: 2 }`), and
  constants (`Name.NAME`) — instead of merging it; qualified access is
  the only access, and unqualified use of an aliased declaration is an
  error. The legacy merge form is unchanged. Duplicate namespace names
  are compile errors. Implemented in both compilers (token-level
  `Name__name` renaming C-side, the equivalent rename in the Basalt
  side's import expansion). Tests: `tests/good_modules.basalt` (output
  diffed in `make test`) and `tests/bad_module_unknown.basalt`,
  `tests/bad_module_unqualified.basalt`, `tests/bad_module_dup.basalt`
  (expected-rejection). What remains in stage 2: making the stage-2
  compiler the routine self-host (Exit below) and deeper module features
  beyond namespaced imports, to be designed against real use.
- **Entry:** stage-1 exit met, including the fixed-point test.
- **Exit:** self-hosting fixed-point test passes with stage 2; test suite
  extended with list/module programs passes (2.0–2.2 suites are in);
  stage-0/1 behaviours unchanged (no v0.1 program breaks).

### Stage 3 — native Wasm-GC emitter

- **Goal:** a direct Wasm-GC backend emitting WebAssembly modules,
  alongside (not replacing, at first) the C backend. Same checker, same
  semantics, second code generator.
- **Entry:** stage-2 exit met; C-backend behaviour pinned by tests well
  enough to diff against.
- **Exit:** the test suite compiled through the Wasm-GC emitter passes in
  a Wasm runtime; examples produce the same output as via C; known
  semantic differences (if any) are documented, not discovered by users.

### Stage 4 — hardening and Strata in anger (provisional)

- **Goal (provisional, to be sharpened at stage-3 exit):** optimising /
  additional native backends evaluated on merit; a stable host-function
  ABI between Basalt code and engines like Strata; Basalt game code
  shipped in a real Strata slice. Criteria here are intentionally less
  frozen than stages 0–3 — tightening them early would be fiction.
- **C interop / retrocompatibility (planned, stage 4):** because the
  native backend emits readable C11, "retrocompatibility" with existing
  C ecosystems (SDL3, WebGPU/wgpu, engine C APIs) is the long-term plan
  via the host ABI: `extern`-style declarations for C functions,
  struct-layout-compatible value types, and callback bridges — designed
  together with the Strata host functions rather than bolted on. No FFI
  surface exists yet; generated C today is compiler output, not an API.
- **Entry:** stage-3 exit met; a Strata slice identified that wants
  Basalt-written logic.
- **Exit:** agreed at stage-3 exit. Candidate shape: host ABI frozen for
  that slice, Strata's Basalt code compiled ahead-of-time and exercised
  in-engine, regression suite covering the ABI.

## Backend strategy

- **C11 first, on purpose.** The stage-0/1/2 backend emits C11 because C
  is the most portable target that exists: any machine with a C compiler
  can run Basalt, generated C is debuggable, and the bootstrap compiler
  has exactly one backend to get right while it is also learning to check
  strictly. The web is reachable early the same way: cross-compile the
  generated C to wasm32 with clang. **Update (stage 0 landed):** this is
  now verified — `basaltc --wasm` emits a no-libc C runtime (host
  `basalt.print_*` imports, bump-arena allocation) and `make wasm` runs
  both examples under Node with native-identical output.
- **Wasm-GC native emitter later (stage 3).** Once the language is
  self-hosted and its semantics are pinned by tests, emitting Wasm-GC
  directly removes the C toolchain from the web story and opens the door
  to wasm-native hosts. It is deliberately *not* first: two backends
  before one works would double the bootstrap problem.
- **Ahead-of-time, always.** Basalt code compiles ahead-of-time to C (or
  later Wasm-GC/native). There is no toy interpreter and no plan for one;
  performance-sensitive game code is the point of the exercise.

## Strata: Primordial integration plan

Basalt's first real customer is Luis's own game work — Strata: Primordial.
The plan, in principles, since the detailed ABI comes later:

- **Basalt is the game/general language; Strata stays the engine.** Game
  logic writes in `.basalt`; the engine (rendering, platform, content) stays
  whatever Strata is built in. The two repos stay separate — the Basalt
  language/compiler repo (`/root/basalt`), and Strata's own engine/game
  code repo. Basalt must remain usable without Strata, and Strata must
  not become a reason to bloat the language.
- **Compiled ahead-of-time, linked in.** `.basalt` game code compiles
  ahead-of-time (generated C at stages 0–2, Wasm-GC from stage 3) and is
  linked/called by the engine build — e.g. an update/tick entry point the
  engine calls each frame. `examples/game_loop.basalt` is the shape of this:
  pure headless logic (fixed-timestep accumulator in `fraction`, entity
  state in `whole`, helpers as functions) with no graphics anywhere.
- **Host functions/imports, designed later.** The engine will expose
  host functions that Basalt code may import/call (candidates by role:
  logging/output, timing, input queries, world/entity queries and
  mutation, spawning, rendering submission). Exact names, signatures,
  and handle representations are an open design item (below), to be
  settled against a real Strata slice — not invented in the abstract
  here. Non-obvious boundary rules should follow Basalt's own: scalars
  copy across, `text` moves across (the host receives ownership; what it
  returns moves back), and everything crossing the boundary is checked
  at compile time on the Basalt side.
- **Order of work.** (1) Keep early game logic pure and headless, as in
  the example. (2) When a Strata slice needs it, design the minimal host
  imports for that slice. (3) Compile the `.basalt` to C, link into Strata's
  build, call it from the engine loop. (4) Revisit with Wasm-GC when
  stage 3 makes a wasm build of Strata attractive.

## Risks and open questions

- **Stage 1 with no lists.** Rewriting a compiler in a language whose
  only aggregate is `text` is the sharpest bootstrap risk: ASTs and
  symbol tables must be encoded (tags, recursion, text) until stage 2.
  Feasible, but it will shape — and constrain — the stage-1 compiler.
  Decide the encoding strategy before stage 1 starts.
- **Move semantics friction.** `text` moves on every pass, so even
  `text_length(msg)` consumes `msg`. Strict, but surprising enough to be
  the first thing users trip on. A future borrow/read-only convention
  may be needed; it is *not* in v0.1 and must not sneak in.
- **Unspecified semantics to pin down:** integer division/modulo signs,
  overflow behaviour for `whole`/`small`/`byte` (and their widths),
  `fraction` precision and `fraction_to_text` formatting, cast behaviour
  (``expr as TYPE`` truncation/rounding), division by zero, and what
  `text_length` counts (bytes vs characters) for non-ASCII text.
- **Checker completeness.** Definite assignment and move-checking through
  branches/loops, and returning on all paths, are where strict checkers
  earn their keep. Diagnostics must say *what* moved/failed to assign and
  where — a strict checker with vague errors will be routed around.
- **Backend divergence.** C backend (stage 0) vs Wasm-GC (stage 3) must
  not drift semantically; the shared test suite is the contract, and
  stage 3's exit gate depends on it.
- **Host ABI unknowns.** How engines expose functions, represent handles,
  report host-side errors across the boundary, and who owns `text`
  buffers across it — all open until the first Strata slice forces real
  answers. Keep the boundary small until then.
- **Scope discipline.** The v0.1 freeze is what makes stage 0 buildable.
  Every "just add lists/generics/etc. now" is a schedule risk, not a
  feature. New syntax waits for its stage.
