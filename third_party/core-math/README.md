# CORE-MATH (subset, unmodified)

Correctly rounded binary64 `pow`, `sin` and `cos` from the CORE-MATH project, used by the
macOS/Linux port in place of the x87 transcendental instructions (`fyl2x`, `f2xm1`, `fsin`,
`fcos`). User decision of 2 November 2026: the dependency is approved **only** for these
functions. See docs/PORTING-STATUS.md ("Decisioni sulle istruzioni trascendenti e sui NaN").

- Origin: https://gitlab.inria.fr/core-math/core-math
- Commit: `660067dfd3e751c8f07acc31c899ff410aa7206e` (2026-11-01)
- License: MIT, see `LICENSE` (copied unchanged from the repository root).
- Files, byte-identical to `src/binary64/...` at that commit:

| File | SHA-256 |
|---|---|
| `LICENSE` | `81830875362f4d477637de58eecd6d458db108cc90c40904fca3694807b86de3` |
| `binary64/pow/pow.c` | `b14c65a1d1367f49a0d3e00e65370c3e9dd0fd004fe00e30cdad2a9887954562` |
| `binary64/pow/pow.h` | `8e28930b514f1f439011cb201c738c6b8940f321f03f4679362e7f6b7893fd6a` |
| `binary64/pow/dint.h` | `c62a9788d872c314c743a821602d6819e5c13113b70f6d4a5d0076695dc413ef` |
| `binary64/pow/qint.h` | `32de9c10388056e2294339e3302c3695cdf4abc87ca790ad48917d9794bfb6e4` |
| `binary64/sin/sin.c` | `c8a94aff114e7c2fa314b4f74575a0c2dfcdb8fb116c48a6244ab914304fb905` |
| `binary64/cos/cos.c` | `a64b819dc4e1b7da24dbe0f3076b389bd6f67d671f9c0708a13d89d6f888f259` |

Notes:
- The code needs GCC or Clang (`__builtin_*`, `unsigned __int128`); it is built only when the
  MASM sources are not used (`SGN_SOURCE_X64_ASM` off, see cmake/source_x87_portable.cmake),
  so the Windows MSVC build does not compile it.
- It honours the current rounding mode (`fegetround`); the game runs round-to-nearest.
- Built with `-ffp-contract=off` like the rest of the project; upstream states the code is
  correct with contraction either everywhere or nowhere.
- `pow.c` prints and calls `exit(1)` on an "unexpected worst-case", a path the authors prove
  unreachable; it is kept as is.
- To update: copy the same files from a newer commit, update the commit and hashes above, and
  re-run `core_math_contracts` on every platform.
