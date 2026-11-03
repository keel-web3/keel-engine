# KEEL Editor docs

Research, design and plan. Code so far: the E0 test in `editor/e0/`, and the real shell in `editor/shell/`, which shows every view on sample data. Open it with `editor/run-shell.sh`.

**Private, review before any public push.** These docs name private repos and unreleased code. `mockups/assets/` holds frames from the private test-bed game plus Studio's KEEL logo and fonts, and the mockup quotes `ship.mol`. Remove or replace these before this reaches public `main`. `mockups/warp/` is an unchanged copy of Weft's Warp files.

| File | What it is |
| --- | --- |
| [DESIGN.md](DESIGN.md) | Full design, led by the recommendations and owner decisions |
| [SPRINTS.md](SPRINTS.md) | Sprint plan with order, gates and dependencies |
| [PROTOCOL.md](PROTOCOL.md) | `keel-editor@1`, the contract between Core, shell and CLI |
| [E0-RESULTS.md](E0-RESULTS.md) | Test shell gate results and the shell recommendation |
| [E2-RESULTS.md](E2-RESULTS.md) | Core and shell gate results, speed baseline and system table |
| [E3-RESULTS.md](E3-RESULTS.md) | Viewport gate results: lag, tearing, cursors and limits |
| [mockups/index.html](mockups/index.html) | Clickable mockup. Serve the folder locally, since it loads `assets/` |
| [research/](research/) | Research notes with sources |
