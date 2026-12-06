## Summary

<!-- What does this PR change, and why? Link related issues. -->

## Checklist

- [ ] `make test` passes (examples run; `bad_*.bsl` still rejected; `good_*.bsl` output unchanged/correct)
- [ ] `make wasm` passes, if codegen or the runtime changed
- [ ] New expected-failure cases added as `tests/bad_*.bsl` / runnable cases as `tests/good_*.bsl`
- [ ] Docs updated where behaviour changed (`docs/SPEC.md`, `docs/MEMORY-MODEL.md`, `CHANGELOG.md`)
- [ ] No new compiler warnings (`-Wall -Wextra` stays clean for `src/basaltc.c`)
