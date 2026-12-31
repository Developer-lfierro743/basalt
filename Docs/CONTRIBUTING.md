# Contributing to Basalt

Thank you for contributing! This document outlines the workflow and standards.

## Getting Started

```bash
git clone https://github.com/Developer-lfierro743/basalt
cd basalt
make
# Run tests
for t in test*.basalt; do
  ./basaltc "$t" -o "${t%.basalt}.c" &&
  cc -std=c99 -O2 -Iruntime "${t%.basalt}.c" -o "${t%.basalt}" &&
  ./"${t%.basalt}"
done
```

## Development Workflow

1. **Fork** the repository
2. **Create a branch** — `git checkout -b feature/your-feature` or `fix/your-fix`
3. **Make changes** — keep commits focused and atomic
4. **Test** — `make && ./basaltc your_test.basalt ...`
5. **Push** — `git push origin your-branch`
6. **Open PR** — reference any related issues

## Code Standards

### C Code (src/*.c, runtime/*.h)
- **C99** — no C11/C23 features
- **Style** — 4-space indent, braces on same line for functions, new line for control flow
- **Naming** — `snake_case` for functions/variables, `PascalCase` for types
- **Headers** — include guards, minimal includes, forward declarations where possible
- **Memory** — use `arena_alloc()` from `arena.h`; no bare `malloc`/`free` in compiler logic

### Basalt Code (test/*.basalt, future stdlib)
- **Indentation** — 4 spaces, no tabs
- **Naming** — `snake_case` for variables/functions, `PascalCase` for structs
- **Comments** — `-- single line` only

### Commits
```
<type>(<scope>): <short description>

Longer explanation if needed.

Fixes #<issue>
```
Types: `feat`, `fix`, `refactor`, `test`, `doc`, `chore`, `perf`

Example:
```
feat(parser): add list literal syntax [1,2,3]

Parse bracketed expressions in primary, emit EXPR_LIST nodes.

Fixes #42
```

## Testing

### Required for PRs
- All existing tests pass (`make && run_tests.sh`)
- New feature → add `test_<feature>.basalt`
- Bug fix → add regression test

### Test Categories
| File | Purpose |
|------|---------|
| `test.basalt` | Hello world, basic print |
| `test_params.basalt` | Function params/returns |
| `test_list.basalt` | List literals |
| `test_type_err*.basalt` | Type checker errors |
| `test_full.basalt` | Combined features |

### Adding a Test
1. Create `test_myfeature.basalt`
2. Verify: `./basaltc test_myfeature.basalt -o out.c && cc -std=c99 -O2 -Iruntime out.c -o test_myfeature && ./test_myfeature`
3. Add expected output as comment at top of file

## Architecture Notes

### Adding a Language Feature
Touch these files in order:
1. `src/lexer.h` / `src/lexer.c` — token kinds, keywords
2. `src/ast.h` — ExprKind/StmtKind/DeclKind variants
3. `src/parser.c` — parse function, precedence
4. `src/typecheck.c` — type resolution, checking
5. `src/codegen.c` — C emission
6. `runtime/basalt_runtime.h` — if new runtime support needed

### Symbol Tables (typecheck.c)
Three environments:
- `types` — struct names → Type*
- `variables` — let-bound names → Type*
- `functions` — function names → FuncSig (return + params)

Each block creates child scope via `type_env_create(arena, parent)`.

## Review Checklist

Before requesting review, verify:
- [ ] `make` succeeds with no new warnings
- [ ] All tests pass
- [ ] New test added for feature/fix
- [ ] No `printf`/`fprintf` debug output left in code
- [ ] Commit messages follow convention
- [ ] README/Docs/FAQ.md updated if user-facing change

## Reporting Issues

Use the issue templates:
- **Bug report** — include `.basalt` source, `out.c`, compiler version, OS
- **Feature request** — describe use case, syntax proposal, alternatives considered

## Questions?

Open a Discussion or issue with label `question`.