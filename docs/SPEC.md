# Basalt Language Specification — v0.1 (stage 0)

Basalt is a general-purpose, ahead-of-time compiled language. Source files
use the `.basalt` extension. This spec describes **what the stage-0 bootstrap
compiler (`src/basaltc.c`) actually implements today**. Anything marked
"later stage" is designed intent, not working code — the compiler rejects it
with a clear error rather than silently accepting it.

## 1. Goals and non-goals

Goals: English-readable syntax; a strict checker (type errors, use-before-assign
and use-after-move are compile errors, never runtime surprises); strict,
predictable memory rules (see `MEMORY-MODEL.md`); small enough for one person
to implement a bootstrap compiler alone; compile games and general programs
to native binaries today and WebAssembly (plain wasm32 now, Wasm-GC later).

Non-goals (deliberately excluded to stay lean): classes/inheritance, operator
overloading, macros, exceptions, implicit conversions, null/nil, reflection,
and a runtime interpreter. Every excluded feature is a thing Basalt refuses
to grow until a real program proves it is needed.

## 2. Lexical rules

- Comments: `//` to end of line.
- Identifiers: `[A-Za-z_][A-Za-z0-9_]*`.
- Whole literals: `123`. Fraction literals: `1.5` (digits, dot, digits).
- Text literals: `"..."` with escapes `\n`, `\t`, `\r`, `\"`, `\\`.
  (No embedded NUL in stage 0.)
- Keywords: `make function main constant let if else while return print
  break continue import and or not as true false list of`.
- Semicolons are tolerated after statements but never required.

## 3. Types

| Basalt    | Meaning            | C mapping   |
|-----------|--------------------|-------------|
| `whole`   | signed 64-bit int  | `int64_t`   |
| `small`   | signed 32-bit int  | `int32_t`   |
| `byte`    | unsigned 8-bit int | `uint8_t`   |
| `fraction`| 64-bit float       | `double`    |
| `truth`   | boolean            | `bool`      |
| `text`    | owned string       | heap struct |
| `nothing` | no value (void)    | `void`      |
| `list of T` | owned list (T = any value type except `list`/`nothing`) | heap array |
| `Name` (declared struct) | owned struct value | C struct |

There is **no null value** in Basalt. Absence must be modelled explicitly
(stage 2+ will design sum/option types; stage 0 simply has no way to say
"maybe a value", which is the point).

## 4. Top-level declarations

A program is a sequence of top-level forms. Exactly one entry point:

```basalt
import "other.basalt"                       // relative to importing file; merged
make constant LIMIT: whole = 100         // stage-0 constants: scalar literals only
make function add(a: whole, b: whole) -> whole {
    return a + b
}
make main function {                     // exactly one per program
    print add(1, 2)
}
```

- `import "file.basalt"` merges the imported file's constants/functions/structs
  into the program (the stage-0 merge model, unchanged). Import cycles and
  missing files are compile errors. A file imported twice via different
  paths is merged twice and will trip duplicate-declaration errors —
  import each file once.
- `import "file.basalt" as Name` (stage 2.2) loads the file under the
  namespace `Name` instead of merging it — see *Modules* below.
- Functions returning nothing use `-> nothing`. The `-> TYPE` annotation is
  required. `main` cannot be called.
- Constants (stage 0/1a): `whole`/`small`/`byte`/`fraction`/`truth` only, value
  must be a literal (optionally negated or cast literal). Text and list
  constants are a later stage and are rejected today.

**Modules (stage 2.2, namespaced imports):**

```basalt
import "math.basalt" as Math

make main function {
    print Math.add(20, 22)              // functions: Math.name(...)
    let p: Math.Point = Math.origin()   // struct types: Math.Name
    print Math.LIMIT                    // constants: Math.NAME
}
```

- Qualified access is the *only* access: a namespaced import does **not**
  merge the file's declarations into the global namespace, so plain
  `add(1, 2)` after `import "math.basalt" as Math` is an error.
- Reachable through the namespace: functions (`Math.f(...)`), structs (as
  types `Math.Point`, literals `Math.Point { x: 1, y: 2 }`). Constants
  are **not** reachable through a namespace yet — referencing
  `Math.NAME` is a compile error (stage-2.2 scope: functions and
  structs only). Struct *fields* keep their plain names
  (`p.x`, not `p.Point.x`).
- The namespace name must be unique per program: importing two files
  under the same alias is a compile error (`duplicate module alias`).
- Qualification is a single level: `Name.member` only — there is no
  `Name.sub.member` syntax (no nested namespaces).
- Both compilers implement this without merging: namespaced
  declarations live in per-namespace side tables (the dump shows
  qualified source text like `m.add(20, 22)` and `LET p:m.Point`), and
  generated C symbols are prefixed per namespace
  (`bsl_ns_m_fn_add`, `BasaltStruct_m_Point`, `BasaltListm_Point`) so
  same-named declarations in different namespaces cannot collide.
  Unknown members fail with the usual unknown-name errors.

**Structs (stage 2.1):**

```basalt
make struct Point {
    x: whole
    y: whole
}

let p: Point = Point { x: 1, y: 2 }   // literal: every field exactly once
print p.x                              // field access (owned fields copy)
p.x = 9                                // field assignment
```

- Structs must be declared before use (field types included); a struct
  cannot contain itself directly or indirectly (containment cycles are
  compile errors). Duplicate field names and empty structs are errors.
- Struct values are owned like `text`/lists: assignment, passing, and
  returning move them. Field reads of owned fields (`text`, lists,
  structs) return deep copies; scalar fields copy by value.
- Lists of structs work (`list of Point`); indexing returns a deep copy
  of the element.

## 5. Statements

```basalt
let x: whole = 5        // declaration with initializer
let y: whole            // declaration; must be assigned before any read
y = 6                   // assignment
xs[i] = 7               // index assignment (list must already hold i)
if cond { } else if cond2 { } else { }
while cond { }
return expr             // or bare `return` in a nothing function
print expr              // accepts whole/small/byte/fraction/truth/text
break                   // inside while only
continue                // inside while only
some_call(...)          // expression statement (discarded result)
```

Blocks `{ }` introduce a scope. A declaration in an inner block may shadow
an outer name; redeclaring the same name in the same scope is an error.
Statements after a definite `return` in a block are unreachable: the checker
does not check them and the code generator does not emit them.

## 6. Expressions and precedence

From loosest to tightest: `or`, `and`, `not` (unary), comparisons
(`== != < <= > >=`), additive (`+ -`), multiplicative (`* / %`), unary `-`,
postfix cast `expr as TYPE`, calls `f(...)`, literals and `( expr )`.

Rules the checker enforces:

- **No implicit conversions.** `whole` and `fraction` never mix silently;
  `let x: whole = 1.5` is an error suggesting `1.5 as whole`. The single
  exception is *fitting literals*: `let b: byte = 7` is fine, `= 700` is an
  error; a whole literal may stand where a `fraction` is expected, and may
  adapt to the other side of a numeric binary operator.
- Arithmetic `+ - * /` on numbers needs matching types (modulo the literal
  rule above). `%` needs a whole-family type; `%` on `fraction` is an error.
  Division/modulo by a literal zero is an error; division by a zero *variable*
  is stage-0 undefined behaviour (C trap on native, wasm trap in browser).
- `+` on two `text` values concatenates and moves both operands.
- `==`/`!=` compare `text` by contents (borrowed, nothing moves). Ordering
  comparisons on `text` are an error.
- `and`/`or`/`not` and `if`/`while` conditions require `truth`.
- Casts `expr as TYPE` convert between numeric types, or `text` to `text`.
  Casting to/from `text` otherwise is an error — use the builtins below.
- Function arguments must match parameter types (same literal rule) and count.

Builtins: `text_length(text) -> whole` (borrows its argument),
`whole_to_text(whole) -> text`, `fraction_to_text(fraction) -> text`
(formats like C `%.10g`).

**Lists (stage 1a, pulled forward from stage 2 by decision):**

```basalt
let xs: list of whole = [10, 20, 30]   // literal; [] takes its type from context
list_push(xs, 40)                      // append in place (xs must be a variable)
let n: whole = list_length(xs)         // borrows; xs stays usable
let second: whole = xs[1]              // indexing; bounds-checked at runtime
xs[0] = 5                              // index assignment
```

- List literals `[a, b, ...]` need one element type (from context or the
  first element); mixing types is an error. `[]` needs a list type from
  context (declaration, assignment, return, or parameter).
- `list_length` and indexing **borrow** the list. `list_get(xs, i)` is the
  builtin spelling of `xs[i]`; for `list of text`, indexing/`list_get`
  returns a *copy* of the element (the list keeps its original).
- `list_push(xs, v)` appends in place; its first argument must be a list
  variable. A `text` value argument is moved into the list.
- `list_clone(xs)` borrows and returns a deep copy (text elements are
  duplicated).
- Lists are owned values like `text`: assignment/pass/return moves them,
  scope exit frees the buffer and (for `list of text`) every element.
- There are no list operators: `==`, ordering, and arithmetic on lists are
  compile errors (compare lengths or elements instead). `print` rejects
  lists. Lists nest to depth 2 (`list of list of T`); deeper nesting is a
  compile error. Indexing a nested list returns a deep copy of the sublist,
  so mutating the copy never affects the parent (assign back with
  `grid[i] = new_row` to replace it).
- **Bounds:** indexing or index-assignment outside `0 ..< length` is a
  *runtime* trap (native: error message + exit; wasm: trap), not undefined
  behaviour. The checker cannot know lengths statically in general.

**Text/host builtins (stage 1a; all borrow their `text` arguments):**
`byte_at(text, whole) -> whole` (byte 0–255, bounds-trapped),
`text_of_byte(whole) -> text` (argument must be 0–255, trapped otherwise),
`text_slice(text, start, len) -> text` (fresh copy, bounds-trapped),
`read_file(path) -> text` and `write_file(path, content) -> nothing`
(native only today — in the wasm sandbox they trap; a missing/unwritable
file is a loud runtime error, never a silent empty result),
`arg_count() -> whole`, `arg_at(whole) -> text` (native: real CLI args,
`arg_at(0)` is the program name; wasm: count is 0 and `arg_at` traps),
`exit_with(whole) -> nothing` (native: exits with that status; wasm: traps).
Out-of-bounds access in any of these is a runtime trap (see above).

## 7. Checker rule catalogue (all are compile errors)

1. Unknown variable or function.
2. Duplicate declaration in the same scope; duplicate function; redefining a
   builtin name; assigning to a `constant`.
3. Type mismatch (no implicit conversions — see §6).
4. Use before assignment: a value-less `let` read on any path where it was
   not assigned on *every* path reaching the read. After `if/else`, a variable
   counts as assigned only if assigned before the `if` or in both branches.
   After a `while`, assignments inside the body do not count (the loop may
   run zero times).
5. Use after move of a `text`/list value (see `MEMORY-MODEL.md`), including
   the loop rule: a value alive at loop entry, moved inside the body, and
   not reassigned by the end of the iteration is an error. A value moved in
   only one branch of an `if` (or inside a `while` body) is *may-be-moved*
   afterwards and therefore dead — reassign before use. (Exception: a
   then-branch that always returns leaves the pre-`if` state intact.)
6. Wrong argument count or argument types.
7. Non-`truth` condition in `if`/`while`; non-`truth` operands for `and/or/not`.
8. `return` with a value in a `nothing` function; bare `return` in a
   value-returning function; returning the wrong type; a value-returning
   function that can finish without returning (if so, every branch must return).
9. `break`/`continue` outside a loop.
10. Missing or duplicate `make main function`; calling `main`.
11. Import cycle or missing import file; duplicate module alias (`import
    … as Name` used twice); unqualified use of a namespaced import's
    declarations; invalid `list of list …` /
    `list of nothing` types; indexing a non-list; mixing element types in a
    list literal; `list_push` on a non-variable; printing or comparing a
    list with operators; casting list values.

Errors print as `file:line:col: error: message`, the compiler exits nonzero,
and no output file is written.

## 8. Worked example

```basalt
make function greet(name: text) -> text {
    return "Hello, " + name + "!"
}

make main function {
    let who: text = "Basalt"
    print greet(who)        // who is moved into greet; not usable after this
}
```

## 9. Stage 0 vs later stages

| Feature | Stage 0/1a (now) | Later |
|---|---|---|
| Types whole/small/byte/fraction/truth/text/nothing | ✔ | |
| `list of T` (literals, indexing, push/length/get) | ✔ stage 1a | |
| `list of list of T` (depth ≤ 2, deep-copy on index) | ✔ stage 2.0 | deeper nesting later |
| Text byte access + file/argv host builtins | ✔ stage 1a (native IO; wasm traps) | wasm host FS |
| Structs/records | ✔ stage 2.1 (declare-before-use, acyclic containment) | forward refs later |
| Imports (merge model) | ✔ merge + namespaced (stage 2.2) | deeper module features later |
| Constants: scalar literals | ✔ | text constants later |
| Native C11 backend | ✔ verified | |
| Wasm32 MVP backend (`--wasm`) | ✔ verified in Node | browser host = same ABI |
| Native Wasm-GC emitter | — | stage 3 (`docs/wasm-gc-plan.md`) |
| Self-hosted compiler (in Basalt) | — | stage 1–2 (`docs/ROADMAP.md`) |
| `unsafe`/raw pointers, FFI to host engines | — | later, opt-in only |
