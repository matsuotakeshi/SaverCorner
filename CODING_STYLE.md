# SaverCorner coding style

This project adopts the applicable C11 conventions of the Liner Notes BBS v0.79
coding standard. Windows API names, resource identifiers and Windows-specific
types are preserved. The BBS-specific module boundaries and protocols do not apply.

## C and headers

- UTF-8 without BOM, LF, final newline, no trailing whitespace, four spaces.
- One statement per line and normally one variable per declaration.
- Opening braces on the declaration or control statement line. Include braces
  for all `if`, `else`, `for`, `while` and `do` bodies, even single statements.
- Use `snake_case` for internal functions, variables and members; PascalCase
  for new type aliases and UPPER_SNAKE_CASE for macros and enumerators.
- Format C and headers with the checked-in `.clang-format`, derived from Liner
  Notes. Do not reorder includes, rewrite string literals or insert braces
  automatically during a routine format operation.
- Aim for 100 columns, 80 lines per function, 1,000 lines per file and three
  levels of nesting. Review exceptions according to responsibility, not line count alone.
- Use meaningful names and units. Keep internal declarations `static`; make
  ownership, output validity, error paths and cleanup responsibilities explicit.
- Document non-obvious contracts with Doxygen, especially ownership, lifetime,
  parsed input and state transitions. Preserve existing behavior and ABI.
- Build as C11 with `-Wall -Wextra -Wpedantic -Werror`; run the self-test before
  submitting changes. A style-only change should not change generated instructions
  or behavior.

## Other files

PowerShell scripts and Windows resource scripts use four spaces and readable
statements. YAML uses two spaces; keep CI permissions and execution conditions
explicit. Generated resources and build output are not reformatted or committed.

## Quality checks

Use clang-format 18 with the project's configuration:

```powershell
.\format.ps1 -Check
.\format.ps1
.\build.ps1
```

Formatting is opt-in; `-Check` is read-only. The CI quality workflow checks C
formatting and rebuilds/tests the Windows executable independently of releases.

## Migration boundary

This style migration deliberately leaves the existing controller control flow
and release version unchanged. The main C translation unit and longer functions
are retained for now to keep the behavior-preserving patch reviewable; separate
responsibility-based refactoring, deeper static analysis and documentation
generation remain follow-up tasks rather than being mixed with formatting.

Current size exceptions: `saver_corner.c` exceeds 1,000 lines;
`poll_corners`, `window_proc` and `wWinMain` exceed the 80-line guideline.
The timer/suppression lifecycle, Windows message handling, and controller startup
are separate refactoring candidates. Do not compress statements to meet a size
target; review and test responsibility-based extraction separately.
