# Basalt memory model

Basalt's memory rules are part of the language, checked at compile time.
This document describes the model the stage-0 compiler enforces and how it
maps to generated C today and to Wasm-GC later. Stage-0 behaviour described
here is implemented in `src/basaltc.c`; future-stage items are labelled.

## The rules

- **R1 — Scalars copy.** `whole`, `small`, `byte`, `fraction`, `truth` are
  plain values. Assigning or passing them copies. They cannot dangle.
- **R2 — `text` is owned.** A `text` value owns a heap buffer. Exactly one
  variable (or temporary) owns it at any time.
- **R3 — `text` moves.** Assigning a `text` variable to another variable,
  passing it as an argument, returning it, or using it in `text + text`
  concatenation **moves** it: the source variable becomes dead and any later
  use is a compile error (use-after-move). This applies to variables being
  moved; fresh temporaries (literals, call results, concatenations) are born
  owned by their destination.
- **R4 — `print` and comparisons borrow.** Printing a `text`, comparing it
  with `==`/`!=`, or using a value as a condition does not move it.
- **R5 — Scope exit frees.** When a variable's scope ends, its owned buffer
  is freed exactly once. Function parameters are owned by the callee and are
  freed on every return path (unless moved out, see R3).
- **R6 — No null, no dangling.** There is no null `text`. A deferred
  `let x: text` has no buffer until assigned, and the checker rejects any
  read before assignment on every path (SPEC §7.4). Because references do
  not exist in stage 0, a value can never outlive its owner: the only way a
  `text` leaves a function is by moving it into the return value.
- **R7 — Loops.** A `text` variable that is alive at loop entry and moved
  inside the body must be reassigned before the iteration ends; otherwise
  the next iteration would move a dead value — compile error. (Reassigning
  inside the body is fine: each iteration then owns a fresh buffer.)
- **R8 — Branches are conservative.** If a `text` is moved in *either* branch
  of an `if/else`, it is dead after the `if` (use it only after reassigning).
  The C backend may leak on the branch that did not move — a leak is always
  preferable to a double-free, and stage-0 accepts the trade-off.

## Examples

```basalt
let msg: text = "hello"
let n: whole = text_length(msg)   // msg MOVED here (text_length consumes it)
print msg                         // ERROR: use after move
```

```basalt
let a: text = "hi"
let b: text = a                   // a moved into b
print a                           // ERROR: use after move
b = "bye"                         // fine: old buffer freed, b owns new text
print b                           // prints: bye  (borrowed by print)
```

```basalt
make function shout(s: text) -> text {
    return s + "!"                // s moved into the concatenation,
}                                 // result moved into the return value
```

## Mapping to the C backend (stage 0, native)

- `text` is `struct { char *data; size_t len; }` (`BasaltText`).
- The compiler inserts frees at block exits and before every `return` for
  owned, not-moved `text` variables in scope. Moved-from variables are
  skipped, so each buffer is freed exactly once *by construction* — the
  checker and code generator track the same moved-sets.
- Concatenation allocates a fresh buffer and frees both operands (they were
  moved into the operation). `text_length` frees its argument.
- Known stage-0 limits: a moved-in-one-branch `text` may leak (R8); text
  moved into a discarded expression-statement result is freed immediately;
  division by a zero variable is undefined behaviour (only literal zero is
  caught by the checker).

## Mapping to Wasm (stage 0 Phase A, plain wasm32 MVP)

`basaltc --wasm` emits C with a no-libc runtime: printing goes through host
imports (`basalt.print_i32/i64/f64/bool/str`), and allocation is a 256 KiB
bump arena inside the instance with `free()` as a no-op. In other words the
ownership *discipline* is identical, but reclamation is deferred to instance
teardown — the arena is never reused within a run. That is honest Phase-A
behaviour for short-lived modules; it is **not** the final model.

## Mapping to Wasm-GC (stage 3, planned)

With Wasm-GC there is no manual free: a `text` becomes a GC-managed value
(struct/array types in the type section), moves become plain reference
copies, and the garbage collector reclaims unreachable values. The checker
rules above remain valuable even then — they forbid the confusing programs
(use of a moved value) regardless of who frees the memory — but the
code generator stops inserting frees, and "moved" becomes a purely static
discipline instead of a memory-safety one. The print ABI also changes: a
GC string reference cannot be passed to today's `print_str(ptr, len)`, so
stage 3 needs a new host boundary (see `docs/wasm-gc-plan.md` §Phase B).

## Escape hatches (future, deliberately absent in stage 0)

A later stage may add an explicitly-marked `unsafe` region granting raw
pointers and manual allocation for engine/FFI interop (e.g. Strata host
functions). Safe Basalt code must never need it. Until such a stage is
specified, there is no way — accidentally or otherwise — to forge a `text`,
free a buffer twice, or read freed memory in a checked program.
