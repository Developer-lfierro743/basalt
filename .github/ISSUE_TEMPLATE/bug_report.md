---
name: Bug report
about: Report a bug in the Basalt compiler or language
title: "[bug] "
labels: bug
---

## Summary

<!-- One or two sentences: what goes wrong? -->

## Reproduction

<!--
Paste a MINIMAL .basalt program that triggers the bug (smallest useful case).
For checker bugs: the program that should fail but compiles, or vice versa.
For codegen bugs: the program whose native/wasm output is wrong.
-->

```basalt
make main function {
    // your reproduction here
}
```

## Build steps used

```sh
make
./build/basaltc <your-file>.basalt -o build/out.c   # or: --wasm, make test, make wasm
cc build/out.c -o build/out && ./build/out
```

## Expected behaviour

<!-- What should basaltc / the program do? -->

## Actual behaviour

<!-- Paste the exact error message or wrong output. -->

```
<basaltc errors / program output here>
```

## Environment

- OS / architecture:
- `cc --version` (or `clang --version` for wasm builds):
- Basalt commit (`git rev-parse --short HEAD`):

## Additional context

<!-- Anything else: related tests, docs sections, ideas about the cause. -->
