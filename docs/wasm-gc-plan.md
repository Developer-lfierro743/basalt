# Basalt → WebAssembly plan

Status: plan only. Phase A (plain wasm32 MVP via clang) is implementable with
today's toolchain; Phase B (true WASM-GC) is a second, hand-emitted backend.
Do not collapse the two: they have different code generators, different host
ABIs at the string boundary, and different engine floors.

Basalt context assumed here: Basalt generates C. Native builds go through gcc;
the wasm build compiles the generated C with
`clang --target=wasm32 -nostdlib`. A direct WASM-GC backend (no C in between)
is Phase B.

## Verified in this environment (2026-12-06, spike in /tmp, since deleted)

| Tool | Version | Finding |
|---|---|---|
| Node | v22.23.5 (V8 12.4.254.21-node.57) | Runs WASM-GC with **no flag** (see below). |
| clang / wasm-ld | Ubuntu clang 18.1.3 | `--target=wasm32 -nostdlib` works; MVP spike linked at 447 bytes. |
| wat2wasm / wasm-tools / wasm-opt | **not installed** (`which` empty) | Phase B must add/pin one (see §3). |
| llvm-objdump-18 | 18.1.3 | **Rejects** a valid GC module (`invalid signature type`) that Node runs. Don't use it to inspect/validate GC output here. |

Spike results, all reproduced by the commands in §5:

- MVP: generated-C-style spike imported `basalt.print_i32/print_f32/print_bool/
  print_str`, exported `memory` + `basalt_main`; `tools/run-wasm.js` ran it and
  printed exactly `hi from wasm\n42\n1.5\ntrue\nfalse`.
- A C `struct` + array spike compiled by clang 18 is plain MVP: the TYPE
  section held only function signatures (5 bytes), the struct lived in a DATA
  segment + loads. Clang 18 does **not** emit GC types for C structs.
- GC: a 70-byte hand-encoded module (`(struct (field i32))`, `(array i32)`,
  `struct.new`/`struct.get`, `array.new`/`array.len`) gave
  `WebAssembly.validate() === true`, `f() === 42`, `arrlen() === 1` on Node 22
  with no flags. Two encoding bugs found the hard way (§3.3) are the reason
  Phase B needs golden tests, not just code.

## 1. Phase A — plain wasm32 MVP via clang (ship first)

Pipeline: `Basalt → generated C → clang --target=wasm32 -nostdlib → .wasm →
node tools/run-wasm.js out.wasm`

### 1.1 Generated-C contract

Host functions are imported from module `basalt`:

```c
__attribute__((import_module("basalt"), import_name("print_i32")))
void print_i32(int);
__attribute__((import_module("basalt"), import_name("print_f32")))
void print_f32(float);
__attribute__((import_module("basalt"), import_name("print_bool")))
void print_bool(int);              /* generated code passes 0 or 1 */
__attribute__((import_module("basalt"), import_name("print_str")))
void print_str(const char *ptr, int len);  /* ptr = byte offset in linear memory */
```

Entrypoint: user `main` is renamed to an exported `void basalt_main(void)`.
Optionally also export `int main(void) { basalt_main(); return 0; }` for
callers that expect `main`. The runner calls the first exported function among
`basalt_main`, `main`, `_start` (that order, deliberately: a default clang
`_start` is a WASI-style wrapper that may import `proc_exit`, which this
runner does not provide). A numeric return from `main` becomes the runner's
exit code. Entrypoints are called with no arguments, so the contract is
`() -> void` / `() -> i32`; do not generate a `main(argc, argv)` that
dereferences its parameters.

### 1.2 Link command (tested)

```sh
clang --target=wasm32 -nostdlib -Os \
  -msign-ext -mmutable-globals -mno-bulk-memory -mno-nontrapping-fptoint -mno-simd128 \
  -Wl,--no-entry -Wl,--export=basalt_main -Wl,--export-memory \
  -o out.wasm generated.c
```

- `--no-entry`: no synthetic `_start`; the runner invokes the export itself.
- `--export-memory`: exports linear memory as `memory` (required by
  `print_str`). Without it strings cannot be read by the host.
- Feature flags are pinned, not trusted to clang defaults. On clang 18 here
  the default and the pinned set agree: the module's `target_features`
  custom section lists only `mutable-globals` + `sign-ext`. Other clang
  versions/distros change defaults — pinning makes the floor explicit
  (MVP + sign-ext + mutable-globals, shipped in all modern engines since
  ~2020) and the custom section lets tests assert it. Widen the set
  (`-mbulk-memory`, etc.) only deliberately, per target engine.
- Observed layout (spike): string/data segments start at offset 1024
  (wasm-ld default `--global-base`), stack pointer is a mutable global.
  Generated code must not hardcode these offsets; it uses C pointers, which
  are i32 byte offsets in the `print_str` ABI.

### 1.3 Host ABI semantics (Phase A)

| Import | Meaning in the runner |
|---|---|
| `print_i32(i32)` | Signed decimal + `\n` to stdout. |
| `print_f32(f32)` | JS `String(value)` + `\n`. Formatting is host-defined (shortest round-trip of the f32 value widened to a JS number; `NaN`/`Infinity` spellings are JS's). **Not** C `printf("%f")`. If Basalt's tests compare float text, define expected output in these terms. |
| `print_bool(i32)` | `true` iff non-zero (generated code passes 0/1), + `\n`. |
| `print_str(ptr, len)` | `len` UTF-8 bytes from exported memory at byte offset `ptr`, written verbatim — no added newline, no NUL terminator assumed or stripped. Out-of-range ptr/len is a host error. Invalid UTF-8 decodes with U+FFFD replacements (TextDecoder default). |

Two runner mechanics worth knowing (both hit in the spike):

- The runner fetches a **fresh** `Uint8Array` over `memory.buffer` on every
  `print_str` call, because `memory.grow()` detaches the old buffer.
- JS cannot reach the instance during instantiation, so a module must not
  call `print_*` from a wasm **start section**. `--no-entry` modules from
  clang have none; keep it that way in Phase A.

### 1.4 What Phase A does *not* give you

- **No GC, no allocator.** `-nostdlib` means no `malloc`. Until Basalt emits
  a runtime, Phase A programs are limited to stack + statics. Plan a
  generated-C allocator (bump allocator first) or restrict Phase A features
  accordingly — this is the main Phase A work item after the print ABI.
- Structs/arrays/strings are linear-memory layouts chosen by clang/C
  semantics: field offsets, padding, array stride. Correct but manual;
  out-of-bounds access is UB in C terms (traps only if it leaves memory).
- No stdin/args/env/files, no threads/exceptions/SIMD unless the feature
  flags and host imports are deliberately extended.

## 2. Runner: `tools/run-wasm.js`

`node tools/run-wasm.js <file.wasm>` — Node ≥ 18-ish (uses `WebAssembly`,
`TextDecoder`; tested on Node 22.23.5). It preflights imports (clear error
for anything other than `basalt.print_*`, e.g. a WASI `proc_exit` import),
instantiates, calls the entrypoint (§1.1), and exits non-zero with a clear
message for: missing argument (exit 2), unreadable file, invalid/unsupported
module, unsupported import, missing entrypoint (lists actual exports), or a
trapping entrypoint. Verified against `basalt_main`, `main` (exit code
propagated), and `_start` entrypoints.

JS gotcha encoded in the runner: `WebAssembly.instantiate(module, imports)`
resolves to the **Instance itself**, while the bytes form resolves to
`{module, instance}`. Handle accordingly (`instanceof WebAssembly.Instance`).

## 3. Phase B — true WASM-GC (direct backend)

### 3.1 What changes

Basalt types become GC heap types in the wasm type section, allocated by the
engine and collected when unreachable:

```wat
(type $Point (struct (field $x (mut i32)) (field $y (mut i32))))
(type $IntArray (array (mut i32)))
;; allocating/reading: struct.new $Point, struct.get $Point $x,
;; array.new $IntArray, array.get/set/len/fill/copy, ref.test/ref.cast
```

Consequences the backend must design for:

- **Type indices are a compiler responsibility.** Every Basalt struct/array
  type gets a type-section index; recursive types go in `rec` groups;
  subtypes/inheritance (if Basalt has it) map to `sub` types + `ref.cast`.
  Function signatures may now mention GC types — but the runner entrypoint
  must stay `() -> i32/void` numeric at the boundary, or Phase B needs its
  own runner entry convention.
- **Bounds/type errors become traps**, not UB: `array.get` out of range and
  a failing `ref.cast` trap. Basalt semantics can lean on that.
- **The host print ABI does not carry over.** A GC ref is not a linear-memory
  pointer, and JS has no generic API to dereference a GC struct/array.
  `print_str(ptr, len)` is meaningless for a GC string. Phase B needs a new
  boundary design, e.g. exported helper functions that copy a GC string's
  bytes into an exported linear memory for the existing host functions, or
  an `externref`-based ABI. Budget for this; it is a design cost, not a
  detail. (Keeping a small linear memory purely as the string/number
  transport layer is the cheapest migration path.)

### 3.2 Who emits GC types: clang does not (here)

Verified above for clang 18: C structs → MVP memory, no GC type section.
Context: LLVM's WASM-GC work was downstream/experimental (Igalia's effort
lost funding; upstream clang has no switch that turns C structs into GC
structs as of the 2022–23 status discussions). Re-run the §5 struct probe
before hard-wiring this assumption for any future clang, but **plan Phase B
as Basalt emitting GC itself**. Languages that ship WASM-GC today (Kotlin,
Dart, OCaml/wasm_of_ocaml, …) emit it from their own backends — that is the
precedent to copy.

### 3.3 Emitting the binary: WAT+assembler vs hand-encoded binary

| | Emit WAT, assemble with a tool | Hand-emit binary in Basalt |
|---|---|---|
| Readability/debug | Text diffs in tests; easy to inspect | Opaque bytes; need a printer tool anyway |
| Toolchain | Adds a pinned dependency. `wasm-tools parse` (Bytecode Alliance) is the recommended WAT→wasm path with GC support; Binaryen also suggested. WABT's `wat2wasm` GC support was incomplete/experimental (open issues through 2025–26) — verify before choosing it. **None are installed here today.** | No dependency; deterministic; works on the near-full disk |
| Error surface | Assembler reports many encoding errors with positions | Every mistake is a load-time `CompileError` with a byte offset |
| Effort | Type/codegen logic still ours; assembler is mechanical | LEB128, section ordering/sizes, type-index bookkeeping all ours |

Recommendation: prototype Phase B by emitting WAT from Basalt (same type
indexing/codegen logic a binary emitter would need) and assembling with
`wasm-tools` in the test environment. Only hand-roll the binary encoder if
the extra tool is unacceptable; reuse the WAT emitter's structure and keep
golden tests.

Pitfalls actually hit while hand-encoding the §5 GC probe (each cost a
debug cycle; a binary emitter must test for all of them):

- `0xfb`-prefixed opcodes are **prefix + sub-opcode + operands**:
  `struct.new` is `fb 00 <typeidx>` — forgetting the operand byte shifts
  every following instruction (`invalid struct index 379`).
- Valtype bytes are easy to flip: `i32 = 0x7f`, but `0x7b` is `v128` and
  `0x7d` is `f32` (`struct.new expected v128, found i32`).
- Export entries are `<len-prefixed name> <kind> <index>`; a wrong name
  length (`arrlen` is 6 bytes) corrupts the whole section.

### 3.4 Engine support

- **Node 22 / V8: supported, no flag** (verified §5; also no
  `--experimental-wasm-gc` flag exists in Node 22 — it shipped).
- Browsers (Web Platform Status / caniuse): Chrome & Edge **119**
  (2023-10-31), Firefox **120** (2023-11-21), Safari **18.2** (2024-12-11);
  GC reached cross-engine Baseline on 2024-12-11. Anything older fails at
  module compile — feature-detect with `WebAssembly.validate()` on a small
  known-GC module (the §5 probe works) instead of trusting version tables.
- Non-browser runtimes vary and must be checked per pinned version
  (e.g. WasmEdge added GC in 0.14, on by default in 0.16).
- Tooling lag is real: `llvm-objdump-18` here cannot disassemble GC modules.
  For Phase B inspection use `wasm-tools print` (or Binaryen `wasm-dis`)
  once available; treat `llvm-objdump` output as MVP-only until re-verified.

### 3.5 Phase B gates (in order)

1. Phase A merged and green (allocator decision in §1.4 made) — Phase A is
   the fallback and the semantic reference (same printed output).
2. One-feature GC prototype behind a flag: one struct type + one array
   type, numeric-only exports, printed via the §3.1 boundary workaround.
3. Golden tests: WAT/binary fixtures + `WebAssembly.validate()` +
   run under Node 22; add one non-V8 engine if browser support is a goal.
4. String ABI decision (§3.1), then migrate types one at a time.

Non-goals for Phase B v1: GC finalizers (the proposal has none — don't
design as if it does), threads/shared-everything, custom descriptors /
exact-type features added after the original GC proposal (re-check engine
support if ever needed).

## 4. Decisions to lock before coding Phase A

1. Allocator: generated-C bump allocator in Phase A, or stack/static only?
2. Float text: accept JS `String(f32)` formatting as the spec (§1.3)?
3. Entry name: `basalt_main` primary (recommended) — confirm no external
   caller expects `main`/`_start` semantics (args, exit codes).
4. Engine floor for Phase A feature flags (§1.2): MVP+sign-ext+
   mutable-globals assumed; confirm/map actual targets.

## 5. Reproduction (spike commands used for §"Verified")

```sh
# MVP spike (imports basalt.*, exports memory + basalt_main)
clang --target=wasm32 -nostdlib -Os -Wl,--no-entry \
  -Wl,--export=basalt_main -Wl,--export-memory spike.c -o spike.wasm
node tools/run-wasm.js spike.wasm
# expect: hi from wasm / 42 / 1.5 / true / false

# Clang-does-not-emit-GC probe: C struct+array -> TYPE section has only
# function signatures; get_sum() == 37 via MVP loads. Inspect with:
llvm-readobj-18 --sections struct.wasm   # do NOT expect GC types

# GC probe (70 bytes, hand-encoded; struct(i32) + array(i32)):
#   types: 5f 01 7f 01 | 60 00 01 7f | 5e 7f 01     (struct, func, array)
#   f:      i32.const 42; struct.new 0 (fb 00 00); struct.get 0 0 (fb 02 00 00)
#   arrlen: i32.const 99; i32.const 1; array.new 2 (fb 06 02); array.len (fb 0f)
node -e "const fs=require('fs');const b=fs.readFileSync('gc.wasm');
  console.log(WebAssembly.validate(b));            // true on Node 22.23.5
  const i=new WebAssembly.Instance(new WebAssembly.Module(b),{});
  console.log(i.exports.f(), i.exports.arrlen())"  // 42 1
```

All spike files were throwaway `/tmp` files and were deleted after testing;
nothing in `src/`, `examples/`, `tests/`, or the `Makefile` was touched.
