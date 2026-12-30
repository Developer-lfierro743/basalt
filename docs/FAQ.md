# Basalt FAQ

Answers to the questions people actually ask — including the rude ones.
Short version: Basalt is a new, strict, English-readable programming
language that now compiles itself. It's also an early alpha: bugs exist,
the language can still change, and honest answers below say so where
that applies.

## Basics

### 1. What the fuck is Basalt?

A general-purpose programming language (`.basalt` files) designed to be
small, strict, and readable: English keywords, no implicit conversions,
compile-time checking of types/assignment/moves, and ahead-of-time
compilation to native C11 or WebAssembly. The compiler is written in
Basalt itself (self-hosted, fixed-point verified — see Q23).

### 2. Who made it, and why?

Basalt was created by Luis (Developer-lfierro743) after trying Rust, Go,
Kotlin Multiplatform, Java, and others for game development and finding
them bloated for the job. The goal: a lean language that compiles to
native and wasm, with rules the compiler enforces instead of conventions
you have to remember.

### 3. Is it production-ready?

**No.** Basalt is stage 2 of its roadmap, early alpha (0.3.x). The
compiler is tested and self-hosting, but bugs are expected, and breaking
language changes are possible before 1.0. Don't bet a production product
on it yet — do use it, break it, and report what you find.

### 4. Why does the world need another language?

It doesn't *need* one — but existing languages didn't fit one developer's
game work: too much ceremony, too much surface area, too many implicit
behaviours. Basalt explores the opposite end: minimal surface, maximal
checking. If that philosophy interests you, it's for you; if you need
the ecosystem, use Rust/Go/C# today.

### 5. Where does the name come from?

Basalt is the volcanic rock: hard, dense, unglamorous, everywhere.
The name started life as the author's earlier (incomplete) C project
codename, then became the language. Hard rock, simple rules.

### 6. What does Basalt code look like?

```basalt
make function add(a: whole, b: whole) -> whole {
    return a + b
}

make main function {
    let xs: list of whole = [1, 2, 3]
    list_push(xs, 4)
    print add(xs[0], xs[3])
}
```

Full tour: [`examples/hello.basalt`](../examples/hello.basalt) and
[`docs/SPEC.md`](SPEC.md).

## The language

### 7. What types exist?

`whole` (i64), `small` (i32), `byte` (u8), `fraction` (f64), `truth`
(bool), `text` (owned string), `list of T`, and `nothing` (void). No
null — see Q11. Structs and lists of lists exist (stage 2.0/2.1).

### 8. Is it fast to write in? Is it "rapid"?

Two meanings, both honest answers:

- **Compile speed:** yes. The full self-compile (the Basalt compiler
  compiling its own ~4,400 lines of Basalt source) takes about 2
  seconds; the whole test suite (including building everything three
  times over) runs in under a minute.
- **Development speed:** for small programs and game logic, yes —
  familiar syntax, no semicolons required, errors caught at compile
  time instead of at 2 a.m. But it's a young language: no package
  ecosystem, debugging is `print`. Rapid for prototypes
  and game logic today; not a productivity replacement for mature
  languages yet.

### 9. How strict is the checker, really?

Very. No implicit conversions (fitting literals only), use-before-assign
is an error, use-after-move is an error, missing returns are errors,
wrong argument counts/types are errors, duplicate declarations are
errors. `let x: whole = 1.5` fails at compile time. Eleven
`tests/bad_*.basalt` programs exist solely to prove these rejections.

### 10. How does memory work? GC? Rust-style borrowing?

Neither GC nor Rust-style borrows in user code. `text` and lists are
owned values with move semantics (like Rust): assigning/passing/returning
moves them, scope exit frees exactly once, and the checker tracks all
of it. Native backend = manual frees inserted by the compiler, exactly
once by construction. Wasm backend = bump arena (reclaimed at instance
teardown). Full rules: [`docs/MEMORY-MODEL.md`](MEMORY-MODEL.md).

### 11. There's no null? How do I say "maybe a value"?

Correct, there is no null/nil. Absence must be explicit — today that
means designing around it (sentinel values, separate `truth` flags,
length checks); proper sum/option types are a later-stage design task.
The upside: no null-pointer surprises anywhere, ever.

### 12. Is it object-oriented?

No classes, no inheritance — deliberately. Functions, lists, and (soon)
structs cover the design space Basalt targets. If you need OOP, Basalt
is the wrong tool today.

### 13. Exceptions? Try/catch?

No. Errors are either compile errors (the common case — the checker
catches most mistakes) or loud runtime traps (bounds violations,
missing files) that abort with a message and nonzero exit. `exit_with`
exists for tools. Structured error handling types are future work.

### 14. Can it read/write files? Take command-line args?

Yes (native): `read_file(path)`, `write_file(path, content)`,
`arg_count()`, `arg_at(i)`, `exit_with(n)`, plus `byte_at`,
`text_of_byte`, `text_slice` for text manipulation. In the wasm
sandbox, file/argv access currently traps (no host FS yet).

### 15. Can it call C, or be called from C/C++?

Not yet as a designed FFI. Native output is readable C11, so advanced
users can hack generated code, and a real host-function ABI is planned
for stage 4 (that's also how Strata will call into Basalt). No stable
FFI contract exists today — treat generated C as compiler output, not
an API.

## Performance & platforms

### 16. Is it fast? (Runtime performance)

Generated native code is plain compiled C11 with near-zero runtime
overhead (no interpreter, no GC pauses natively, no boxing). You get
roughly C speed for compute loops, minus what `cc -O2` gives you. The
Basalt compiler compiling itself in ~2s is a decent real-world data
point.

### 17. Where does it run?

Anywhere a C11 compiler exists (that's the bootstrap strategy), plus
plain wasm32 MVP today (Node-verified; same host ABI works in a
browser). A native Wasm-GC emitter is stage 3. Windows/macOS/Linux:
build `basaltc` with `cc` — see the README quick start.

### 18. Browser support — can I ship a Basalt game on the web?

Partially, today: `basaltc --wasm` (C basaltc) or the Basalt compiler's
`--wasm` mode emits wasm32 that runs under a host providing
`basalt.print_*` imports (`tools/run-wasm.js` is the reference Node
host). No filesystem/argv in wasm yet, the allocator is a 256 KiB bump
arena per instance, and there's no graphics/audio host binding — that's
the stage 3/4 work. Logic + text output: yes. A shipped web game:
not yet.

### 19. Why compile to C instead of emitting machine code directly?

Portability and bootstrap pragmatism: C11 exists everywhere, generated
C is debuggable, and the stage-0 bootstrap had exactly one backend to
get right. Direct Wasm-GC emission comes at stage 3 once semantics are
pinned by tests.

## Self-hosting & project

### 20. Wait — it compiles itself? Really?

Really. `make test` includes the fixed-point section: the C bootstrap
builds the Basalt compiler (gen1), gen1 compiles the compiler's own
sources (`src/bsl/`, ~4,400 lines), gen2 compiles them again (gen3),
and gen2/gen3 behaviour is diffed over the suite: identical. Sources:
`src/bsl/lexer.basalt`, `parser.basalt`, `checker.basalt`, `codegen.basalt`.

### 21. Which compiler should I use — the C one or the Basalt one?

They're behaviourally identical (that's the fixed-point). The C
`basaltc` is the reference bootstrap and the fastest path to a working
compiler from nothing; the Basalt `bsl_codegen` is the self-hosted one
and the future. Use whichever you can build; report divergences as bugs.

### 22. What can I actually build with it today?

Real programs in the covered subset: command-line tools (the compiler
tooling itself is the largest example), game logic/simulation (see
`examples/game_loop.basalt` — fixed-timestep loop in pure Basalt),
prototypes, and wasm logic modules. Missing ecosystem pieces (deeper
module features, graphics hosts) limit size for now.

### 23. Can it make games? What about Strata?

That is the point of the project: Basalt is the general-purpose
language, and Strata: Primordial (the author's voxel game) is planned
to use it as its game-language with an engine host ABI (stage 4).
Today you can write and run headless game logic; engine integration
(graphics, audio, input bindings) is designed in `docs/ROADMAP.md`
but not built yet.

### 24. Is it going to be faster than [Rust/Go/C#]?

Compiled Basalt ≈ compiled C for raw compute. Language-level speed
(compile times, iteration) is good for its size. Marketing comparisons
beyond that would be dishonest at this stage — measure your own
workloads.

### 25. What's the license? Can I use it in my project?

MIT (see [`LICENSE`](../LICENSE)). Use it, modify it, ship products
with it. No warranty — it's an early alpha, bugs are expected.

### 26. How do I report a bug or contribute?

File an issue with a minimal `.basalt` reproduction (the issue templates
walk you through it), or read [`CONTRIBUTING.md`](../CONTRIBUTING.md):
`make test` and `make wasm` must pass, expected-failure cases go in
`tests/bad_*.basalt`, runnable cases in `tests/good_*.basalt`.

### 27. What's next on the roadmap?

Stage 2: lists of lists, structs, and namespaced module imports —
built from inside Basalt now that it's self-hosted (2.0–2.2 done;
deeper module features remain). Stage 3: native Wasm-GC emitter.
Stage 4: engine host ABI + Basalt in anger inside Strata. Details and
exit criteria: [`docs/ROADMAP.md`](ROADMAP.md).

### 27b. Post-Quantum Cryptography (PQC) support?

Basalt's standard library (`basalt_std.basalt`) includes stubs for
NIST-standardized post-quantum algorithms, emitted as `extern C`
functions for `--wasm` / cross-platform FFI:

- **Kyber-768 (ML-KEM-768)**: key encapsulation — `bsl_pq_kyber_keypair_public`,
  `bsl_pq_kyber_keypair_private`, `bsl_pq_kyber_encaps`, `bsl_pq_kyber_decaps`
- **Dilithium-5 (ML-DSA-87)**: stateless signatures —
  `bsl_pq_dilithium_keypair_public`, `bsl_pq_dilithium_keypair_private`,
  `bsl_pq_dilithium_sign`, `bsl_pq_dilithium_verify`
- **Sphincs+-SHAKE-128s**: hash-based signatures —
  `bsl_pq_sphincspk_keypair_public`, `bsl_pq_sphincspk_keypair_private`,
  `bsl_pq_sphincspk_sign`, `bsl_pq_sphincspk_verify`

All functions return `whole` and emit as C-compatible `extern` symbols.
Real crypto would link against `liboqs` or OS crypto bindings; the stubs
are compile-verified and intended as FFI entry points for game engines.

See `basalt_std.basalt` for the full stub definitions and `docs/ROADMAP.md`
for the stage-4 integration plan with Strata.

### 28. Should I learn Basalt *instead of* Rust/Go/etc.?

No — learn the mature tools for production work. Learn Basalt if you
want to see (and shape) a small strict language being built in public,
or to write game logic/tools in it. It's early, it's honest about
being early, and it's moving fast.

**Why this matters for humans and ai agents!** Basalt was literally
designed to be read by both people and LLMs: English keywords, strict
and predictable rules, no implicit magic, and a frozen core (v0.1)
that won't secretly change out from under you. The README leads with
`**Basalt can be for humans and ai agents!**` for a reason — the
language syntax, checker, and memory rules are designed so an AI can
reason about them reliably, and a human can actually follow them without
a corporate HR department's worth of exception handling. That's the
whole point: less bullshit, more punch. If that philosophy clicks for
you, it's for you; if you need the Rust/Go/C# ecosystems, those are
available today and have their place.

### 29. Is this easy to type code with this programming language?

For most programs, yes. The syntax is familiar (braces, `if`/`while`,
functions), keywords are English words, semicolons are optional, and
the checker catches type/assignment/move mistakes at compile time
instead of at runtime — typos and type mix-ups surface immediately,
which makes writing code *feel* fast. `examples/hello.basalt` and
`examples/game_loop.basalt` are deliberately boring to read.

The honest friction: ownership moves. Passing a `text`, list, or struct
to a function moves it, so code that reuses a value has to be structured
around that (the compiler will tell you, precisely, when you get it
wrong — see Q9/Q10). Large programs also feel the missing pieces:
no classes, no exceptions, no package ecosystem yet (structs, nested
lists, and namespaced imports exist; deeper modules and FFI are
staged). Day-to-day game logic and
tools: easy to type. Compiler-scale plumbing: workable, more verbose
than Go — the self-hosted compiler in `src/bsl/` is the proof, and
also the evidence of where the friction lives.


---

Still curious? [`docs/SPEC.md`](SPEC.md) is the language spec,
[`docs/MEMORY-MODEL.md`](MEMORY-MODEL.md) the memory rules,
and the README quick start gets you compiling in minutes.
