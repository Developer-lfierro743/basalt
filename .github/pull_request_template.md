## Summary

<!-- What does this PR change, and why? Link related issues. -->

## Checklist

- [ ] `make test` passes (examples run; `bad_*.basalt` still rejected; `good_*.basalt` output unchanged/correct)
- [ ] `make wasm` passes, if codegen or the runtime changed
- [ ] New expected-failure cases added as `tests/bad_*.basalt` / runnable cases as `tests/good_*.basalt`
- [ ] Docs updated where behaviour changed (`docs/SPEC.md`, `docs/MEMORY-MODEL.md`, `CHANGELOG.md`)
- [ ] No new compiler warnings (`-Wall -Wextra` stays clean for `src/basaltc.c`)
