# Sprint 1 evidence

Result: **gate met.** Everything ran at e24a5cd with keel-sdk f06fd46.

| Gate part | Result | Counts |
| --- | --- | --- |
| Module digests | Unchanged | 56 of 56 match `sprint-0/module-digests.json` on this Mac and on yuna-mbp |
| Engine tests | Same as sprint 0 | 1,987: 1,923 pass, 0 fail, 64 skip |
| modules:test | Pass | 56 modules, 227 vectors |
| modules:check, modules:reproduce, typecheck | Pass | |
| SDK and MCP on yuna-mbp, clean f06fd46 | Same as sprint 0 | 3,344: 3,251 pass, 2 fail, 91 skip. The same 2 tests fail |
| Vectors, Mac arm64 | Pass | Public 17,070 of 17,070 |
| Vectors, PC x64 clang | Pass | Public 17,070 of 17,070 |
| Vectors, PC x64 MSVC | Pass | Public 17,070 of 17,070 |
| Vectors, WebAssembly | Pass | Public 17,070 of 17,070, built on the Mac and on the PC |
| TypeScript | Pass | 17,070 on the Mac, 16,963 on the PC. The PC skips js-math, which pins Apple silicon |

With the companion plugged in, the same runners also pass its 37 Shardfall cases. MSVC wasn't built with it. All 18 rictus parity tests pass on the Mac.

The gate fails when it should. Built with `-ffp-contract=fast` on arm64, 67 cases fail. A changed vector is refused by its sha256, and with the sha256 updated too, that case fails.

## Files

- `raw/exit-codes.txt`: every Mac gate.
- `raw/vector-reports/`: a JSON report per platform.
- `raw/pc-run.log`, `raw/pc-typescript.log`: the PC.
- `raw/modules-reproduce-yuna.log`, `raw/sdk-mcp-summary-yuna.txt`: yuna-mbp.
