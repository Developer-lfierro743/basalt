# Basalt Language for VS Code

VS Code support for the [Basalt programming language](https://github.com/Developer-lfierro743/basalt)
(`.basalt` files): **live compiler diagnostics**, syntax highlighting,
snippets, a build task, bracket matching, and folding. Plain JavaScript, no
build step, no dependencies.

## What it highlights

A TextMate grammar (`source.basalt`) covering:

- `//` line comments
- text literals with the `\n` `\t` `\r` `\"` `\\` escapes
- whole (`123`) and fraction (`1.5`) literals
- all keywords: `make function main constant let if else while return print
  break continue import ... as ns and or not as true false list of struct`
- builtin types: `whole small byte fraction truth text nothing`, plus
  `list of T` (including nested `list of list of T`) and declared struct names
  in type positions (after `:`, after `as`, after `->`, in `list of T`, and in
  struct literals `Point { ... }`)
- all 15 builtins: `text_length whole_to_text fraction_to_text list_length
  list_get list_push list_clone byte_at text_of_byte text_slice read_file
  write_file arg_count arg_at exit_with`
- entity names after `make function` / `make struct` and constants after
  `make constant`
- field access (`p.x`) and namespace-qualified names (`lib.label()`)
- punctuation `( ) { } [ ] , : ; .` and `->`, operators
  `== != < <= > >= + - * / % =` and the word operators `and or not as`

Plus bracket matching, auto-closing pairs, code folding (declaration, `if`,
and `while` blocks), and snippets: `main`, `function`, `struct`, `if`,
`while`, `let`, `import`, `print`, `list`, `literal` (struct literal),
`constant`.

## Live diagnostics (v0.4.0)

When a `.basalt` file is open, the extension runs the compiler's checker
(`basaltc --check`) on open, change (debounced), and save, and shows every
error as a squiggle in the Problems panel — with the file, line, and column
the compiler reports. Import errors resolve relative to the checked file,
since Basalt imports are file-relative.

The compiler is looked up from the `basalt.compiler.path` setting
(default `basaltc` on your PATH). If the binary cannot be found, you get one
warning with instructions instead of noise. Disable the whole feature with
`basalt.diagnostics.enable: false` — highlighting and snippets never depend
on the compiler.

## Build task

`Terminal → Run Build Task…` (or `Tasks: Run Task`) offers **"Basalt:
compile active file"**, which runs the compiler on the current file with
`-o <name>.c` and reports compiler errors through a problem matcher, so
failed compiles land in the Problems panel with clickable locations too.

No semicolons are required in Basalt; nothing here adds them.

## Install

```sh
cd editors/vscode
npx --yes @vscode/vsce package   # produces basalt-lang-0.4.0.vsix
```

Then in VS Code run **Extensions: Install from VSIX...** and pick the
generated `.vsix`, or install from a terminal (full path — `code` resolves
relative paths against the current directory):

```sh
code --install-extension editors/vscode/basalt-lang-0.4.0.vsix
```

To eyeball the grammar without packaging, open `test-sample.basalt` /
`test-lib.basalt` from this folder in VS Code (or press `F5` on this folder for
an Extension Development Host).

## Settings

- `basalt.compiler.path` — path to the Basalt compiler executable
  (default `basaltc`). Used for live diagnostics and the build task;
  highlighting and snippets work without it.
- `basalt.diagnostics.enable` — run the checker on open/change/save and show
  errors in the Problems panel (default `true`).

## Files

```text
package.json                       extension manifest (diagnostics, tasks)
extension.js                       diagnostics provider (plain JS, no build)
language-configuration.json        comments, brackets, folding, word pattern
syntaxes/basalt.tmLanguage.json    TextMate grammar (source.basalt)
snippets/basalt.json               snippets for .basalt files
icons/basalt-icon.png              128x128 extension icon
icons/basalt-icon.svg              SVG source of the same mark
icons/file-icon.svg                16x16 .basalt file icon
test-sample.basalt / test-lib.basalt     sample code for eyeballing the grammar
```

## License

MIT — same as the Basalt repository (see `LICENSE` in this folder and the
repo root).
