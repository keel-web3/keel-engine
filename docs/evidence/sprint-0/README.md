# Sprint 0 evidence

Result: **gate met, with one gap: no Linux run.** The owner accepted the current output for the 3 unexplained vectors in keel/studio and keel/handheld on 2026-10-31. See `vector-audit.md`.

Results are at a9668f9 on this Mac (arm64, Node 22.22.1), with keel-sdk beside it at f06fd46 plus uncommitted work from another session. modules:test and modules:check were rerun after the owner accepted the 3 vectors.

| Gate | Result | Counts |
| --- | --- | --- |
| typecheck | Pass | 0 errors |
| tests | Pass | 1,987: 1,923 pass, 0 fail, 64 skip |
| modules:check | Pass | Pipeline files and catalog current |
| modules:test | Pass | 56 of 56 modules, 227 vectors, after the owner accepted 3 |
| modules:reproduce | Pass | 56 modules, identical digests on both builds |

Not gates, but recorded:

| Suite | Result |
| --- | --- |
| tests with both references | 1,987: 1,975 pass, 2 fail, 10 skip |
| quality:test | 6 of 6 pass |
| test:plugins, including React | 7 of 7 pass |
| keel-sdk with MCP, on yuna-mbp | 3,344: 3,251 pass, 2 fail, 91 skip |

The SDK run used a clean copy of f06fd46. Its 2 failures are gzip size checks. yuna-mbp's Node uses zlib 1.2.12 and this Mac's uses 1.3.1, and both test files pass here. Most of its skips need sibling repositories.

The 2 reference failures compare keel/render with the frozen proof of concept. The engine has moved past it on purpose (tapered wedge shader; `linkProgram`), and these tests skip by default.

## Files

- `module-digests.json`: the digest reference, 56 modules. All 56 output digests also matched on yuna-mbp against a clean SDK.
- `vector-audit.md`: why each vector changed, or didn't.
- `raw/`: logs. `test.tap`, `modules-test.log` and `modules-check-index.log` are the baseline at 33af2f8. `final-*` are the results above.

The full SDK log and the with-references TAP are kept out of this repository for size and live in the session's hand-over folder.

## Commands

Needs `../keel-sdk` beside the repository, built.

```bash
pnpm install --frozen-lockfile
npm run typecheck
npm test
npm run modules:check
npm run modules:test
npm run modules:reproduce
npm run quality:test
pnpm test:plugins
# with references
KEEL_POC=/path/to/keel-pixel-engine NOCTURNES=/path/to/keel-nocturnes npm test
# SDK and MCP: needs ffmpeg-static's install script run, and packages/game-engine/node_modules/@keel-engine links
KEEL_TEST_CONCURRENCY=5 node scripts/test.mjs
```
