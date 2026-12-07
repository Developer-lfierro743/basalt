# Basalt Language for VS Code

Declarative VS Code support for the [Basalt programming language](https://github.com/Developer-lfierro743/basalt)
(`.basalt` files, stage 2.1). No TypeScript, no runtime code — `package.json`
contributions only.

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

No semicolons are required in Basalt; nothing here adds them.

## Install

```sh
cd editors/vscode
npx --yes @vscode/vsce package   # produces basalt-lang-0.2.1.vsix
```

Then in VS Code run **Extensions: Install from VSIX...** and pick the
generated `.vsix`, or install from a terminal (full path — `code` resolves
relative paths against the current directory):

```sh
code --install-extension editors/vscode/basalt-lang-0.3.0.vsix
```

To eyeball the grammar without packaging, open `test-sample.basalt` /
`test-lib.basalt` from this folder in VS Code (or press `F5` on this folder for
an Extension Development Host).

## Setting

`basalt.compiler.path` — path to the Basalt compiler executable
(default `basaltc`). Reserved for future tooling; highlighting works without
it.

## Files

```text
package.json                       extension manifest (declarative, no "main")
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
