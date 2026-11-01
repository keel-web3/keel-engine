# KEEL editor performance research

How to make a desktop creative tool feel instant with huge data. Read 2026-11-01.

Evidence grades: **A** measured by the source. **B** vendor or author claim, method not shown. **C** forum, review site or search summary. **Mine** means my own reasoning or arithmetic, not a source. Numbers like [12] point to Sources.

## The short version

1. Draw only what is on screen, and keep data as flat bytes, not objects.
2. Never let input wait for work. Drop stale work.
3. Name every derived result by its content. Keep nothing you can't rebuild.
4. Recompute only what changed, and stop when a result comes out the same.
5. Budgets are gates. A number with no gate will rot.

## What the research says
### Perception and latency
- Nielsen: 0.1 s feels instant, 1 s keeps flow, 10 s keeps attention. Past 0.1 s users lose the sense of working directly on data. **A, 1993** [1]
- Doherty: the 1982 work measured real gains from faster response. The 400 ms line is disputed, and readers report it is not in the paper. Treat it as a rule of thumb. **C** [2][3]
- Dan Luu, key to screen: Apple IIe 30 ms, a 2014 PC 50 ms at 165 Hz and 60 ms at 120 Hz, a 2017 Windows PC 200 ms. Going from 24 Hz to 165 Hz cut about 90 ms. **A** [4] Keyboards alone add 15 to 60 ms. **A** [5]
- Pavel Fatin, editor processing only: IDEA zero-latency averaged 1.7 to 2.9 ms, IDEA default 24.7 to 69.2 ms, Atom 32.5 to 49.4 ms. Fatin asks for 1 to 5 ms. **A** [6]
- JetBrains traced typing lag to repaint and write locks. Draw the character before the model work. **B** [10]
- Zed: 120 FPS is 8.33 ms for state, layout and pixels. It states under 10 ms typing latency, method not shown. **B** [7][8]
- Drag is more sensitive than tap. Pen drag detection is near 2 ms, touch drag 5 to 10 ms, and performance suffers above 25 ms. A relative change of 8.3 ms shows when dragging. **C** [12][13]
- RAIL: handle input within 50 ms, make a frame in 10 ms, split idle work into 50 ms chunks. **A** [11]
- Mine, 120 Hz: input waits up to 8.33 ms, work takes up to 8.33 ms, the compositor holds about one vsync. So 25 ms event to photon is realistic, about 40 ms with a 15 ms keyboard.
### Lists, tables and timelines
- TanStack Virtual mounts 10 rows of a 100,000-row demo. **B** [14] Excel stops at 1,048,576 rows, so users know that scale. **A** [28]
- Browsers cap element size: Safari 33,554,428 px, Chrome near that, Firefox near 17.9M. **C** [15] Mine: 1M rows at 24 px is 24M px. That fails Firefox, and 2M rows fails everywhere.
- Canvas grids: Glide says millions of rows, Google Docs moved to canvas for speed, Perspective runs C++ in WebAssembly with Arrow. None publishes numbers I could find. **B** [26][27][29]
- Rerun: about 600,000 samples in view, under 30 ms log to render at 60 fps on an M1. A cache gave 20 to 30x. **A** [23] Invalidations batch at query time over Arrow chunks. **B** [24]
- Tracy targets billions of zones at 22 bytes each, in append-only 64 MB blocks. It folds zones under 3 px. Splitting search from draw gave 22x to 33x and about 10 ms frames. **A** [20]
- A mipmapped texture cut one Tracy cost but lowered framerate. Measure the whole frame. **A** [20]
- Perfetto: tabs cap near 2 GB, and traces inflate 2 to 4x in memory. **A** [22]
### Trees
- VS Code rebuilt its tree on a flat virtual list, with lazy children on top. On 20,000 items, collapse all went from 30,000 to 625 ms. The authors still call that too slow. **A** [17]
- One Unreal developer reports the Outliner fine past 250,000 actors. That stall was a 40 ms details rebuild against 31 ms key repeat. **A, one author** [32]
- Unity's runtime hierarchy cost is transform messaging: hundreds of messages per NPC per frame. Moving objects to the root gained about 10 FPS. **A** [33] Mine: keep the display tree apart from any transform tree.
### Level of detail for data
- M4 keeps min, max, first and last per pixel column. It is O(n), error-free for two-color lines, and cuts data up to two orders of magnitude. **A** [30]
- MinMaxLTTB runs MinMax before LTTB and is over 10x faster at similar quality. **C** [31] Mine: M4 for truth, MinMaxLTTB only for decorative sparklines.
### Node graphs
- UE-37659: Blueprint nodes are expensive to draw, about 30 FPS on a GTX 970 with the graph fully visible. Closed Won't Fix in 2021. **C** [35]
- React Flow publishes no node limit. **B** [36] flowgl claims SVG and Canvas 2D editors stop near 1,000 to 2,000 nodes, and 10,000 nodes at 60 fps on instanced WebGL2. **B** [37]
- cosmos.gl runs hundreds of thousands of points in shaders over flat typed arrays. **B** [38]
- Figma's WebGPU move helped some devices, with no numbers. It falls back mid-session and blocklists by fallback rate. **B** [39]
- Houdini records cook count and time per node, and loads asset contents just before first cook. **B** [83][41]
### Big scenes
- Assassin's Creed Unity: 64-triangle clusters and GPU culling, 2.3 ms GPU and 0.2 ms CPU on Xbox One, draw calls down one to two orders of magnitude. It needs compute, which WebGL2 lacks. **A** [45]
- ID picking: integer target, nearest depth wins. A blocking read costs about a frame. An async one-pixel read lands a frame late with no stall. **B** [43][44]
- KEEL's guide says instancing regressed on ANGLE/Metal and stays off in REDLINE. Measure first. [docs/OPTIMIZED_GAMES.md]
### Incremental computation
- rust-analyzer: typing in a function body never invalidates global data, and stale work is cancelled. **A** [46] Early cutoff: an unchanged result stops its dependents. **A** [47][48][49] Durability skipped about 300 ms of checks per edit. **A** [47]
- Buck2 DICE: equality per key, a version per change. Buck2 is about 2x Buck1 in Meta's tests. **B** [50][51] Turbopack caches per function and tracks only cells read. **B** [52] Next.js reports up to 96.3% faster updates. **B** [53]
- Adapton recomputes only what an observer demands, which fits panels. **A** [56] Figma ran dependency tracking in shadow mode, which exposed misses. **A** [40]
### Caches and SQLite
- Git names objects by content hash. **A** [58] ccache direct mode hits in 0.0048 s against 0.6988 s to compile, 145x. **A** [57]
- Unreal DDC is disposable and checked fastest tier first. **A** [59] Unity Accelerator shares imports and shaders, no numbers. **B** [60] Godot reimports on source MD5 change. **A** [61]
- Stale-while-revalidate serves old and refreshes behind. **A** [63] Freedesktop thumbnails use hashed names and a failed folder; I read only the version history. **C** [62]
- WAL: readers and writers do not block each other. One writer, same host. Pin 3.51.3 or the backports 3.44.6 and 3.50.7 for a corruption fix. **A** [64]
- 10 KB blobs are about 35% faster than files and use 20% less disk. Batch writes. **A** [65] Break-even is near 70 KB at 4 KiB pages, 100 to 150 KB at 8 to 16 KiB. **A, 2011** [66]
- Mine: 128 px RGBA is 65,536 bytes and fits. 256 px needs compression or a file.
### Data between processes, threads and optimistic UI
- Arrow gives true zero-copy in shared memory with O(1) access. **A** [67] FlatBuffers: 0.08 s against 302 s for Protocol Buffers LITE. **B** [68] Cap'n Proto also skips decode, no numbers. **B** [69] LMAX Disruptor ring: mean 52 ns per hop against 32,757 ns for a queue. **A** [70]
- Mine: per-frame values use a single-producer ring, rows use Arrow, commands use FlatBuffers. Arrow's metadata is FlatBuffers already.
- VS Code keeps the main process free, and message ports reach helpers directly. **A** [73]
- Linear updates memory at once, queues a transaction and rolls back on rejection. Reverse-engineered. **C** [71] Local storage alone does not guarantee speed. **B** [72]
### Startup
- VS Code's cost is largely V8 work on about 11.5 MB of script. It forces a code cache. **A** [73] It uses named marks and a perf bot on real hardware. **A** [74]
- V8 code cache cuts compile 20 to 40%, but page metrics moved 1 to 2%. **A** [76] Snapshots take context creation from 40 ms to under 2 ms. **A** [77]
- Figma loads one page plus dependencies: 33% faster for the slowest 5%, 70% fewer nodes in memory. Preloading cut 300 to 500 ms at p75. **A** [40]
- V8 items apply only if the shell runs JavaScript. The repo does not fix a shell yet.
### Measured editors
| Editor | Start | Idle memory | Grade |
| --- | --- | --- | --- |
| Zed | Under 1 s; reviews 0.12 to 0.4 s | About 600 MB vendor; 142 MB review | B, C [8][78] |
| VS Code | 3 to 5 s with extensions (Zed's words); reviews 1.2 to 3 s | 730 MB idle; 3.5 GB with extensions | C [8][78] |
| Godot | 2 to 3 s (beginner guide) | None found | C [79] |
| Unity | 30 to 60 s by project (beginner guide) | None found | C [79] |
| Unreal | None found; play-in-editor 5 to 15 s | None found | C [79] |
| Blender | None found | None found | Gap |
| Figma | 29 s to under 8 s, large file load | Tab cap near 2 GB, warns at 60% | C [42][80] |

These figures are weak. Methods differ and reviews disagree. Baseline them ourselves before quoting any comparison. Gist [9] shows the pattern: repeated timed launches, summed RSS.

## What to do per surface

All surfaces assume the five rules at the top. The terms `space`, seed grid, fit report and agent timeline are taken from the brief. They are not in the repo yet, so APIs below are proposals. `space` is treated as a pure function from a window to its rows.
### Scene view: ID target with one-pixel async readback
- Write a 32-bit logical ID in the existing G-buffer pass. Read one pixel per hover, async. Reuse last value until it lands.
- Instancing already preserves logical IDs in KEEL, so a pick maps to a row.
- Proof: no-stall reads one frame late [43][44]. Rerun ships a picking layer [44]. Culling stays generator-owned in KEEL; compute culling waits for a backend that has it [45].
### Hierarchy: a virtual row index over counts, not nodes
- Store only expand state and edits. Keep a count tree: for each expanded branch, how many rows are under it.
- Row N maps to a path in O(log n). Ask `space` for just that window, plus overscan.
- A generated row has no stored object. Its identity is space id plus coordinates. Store an override only when the user edits one.
- Own the scrollbar. Scroll position is a row number, not pixels.
- Selection is a set of ranges and rules, so "select all" costs nothing. **Mine**
- Search can't scan unmade rows. Search stored overrides and generator tags now, then stream hits from a worker.
- Proof: VS Code's list and tree split, 48x on collapse [17]. Browser size caps [15]. Figma's 70% fewer nodes [40]. Tracy's per-record discipline [20].
### Inspector: rebuild once per frame, latest selection wins
- Selection sets a flag. A tick builds the panel once, after input.
- A rebuild over budget is cancelled when selection moves on.
- Value edits apply to the local model at once, then recompile behind.
- Proof: Unreal's 40 ms rebuild against 31 ms key repeat is this exact bug and fix [32]. rust-analyzer cancellation [46]. Linear's optimistic writes [71].
### Node graph: instanced GPU quads with semantic zoom
- One draw for node bodies, one for wires, one for glyphs from an atlas. No widget per node.
- Only the node under edit gets live controls. Far zoom shows title bars, then colored blocks.
- Proof: GPUI's instanced rects and atlas [7]. The DOM ceiling near 500 to 2,000 nodes [37]. UE-37659 [35]. Flat arrays in cosmos.gl [38]. Treat flowgl's 10,000-node figure as a claim to beat, not a fact.
### Recipe tree: demand-driven queries with early cutoff
- Each node is a query keyed by digest. Molten `parts` already gives path, tags and digest per part.
- Only visible panels demand results. Compare output digests, and stop when one matches.
- Mark engine and stdlib inputs durable, so a recipe edit skips them.
- Run in shadow first: after each incremental update, compare with a full rebuild in CI. Any mismatch fails.
- Proof: 300 ms skipped by durability [47]. Cutoff in Salsa, DICE and à la carte [48][49][50]. Demand-driven Adapton [56]. Figma's shadow validation [40].
### Asset browser: content-addressed thumbnails in SQLite
- Key is hash of recipe digest, seed, arguments, renderer version and size.
- Show cached at once. Otherwise show a placeholder and generate on a worker pool, nearest the viewport first. Cancel what scrolls away.
- A seed is exact, so a hit never needs revalidation. Only a key change can miss. Unlike SWR, nothing is stale.
- Store 128 px raw or compressed in SQLite WAL at 16 KiB pages. One writer thread, batched transactions. Larger previews go to files.
- Record failures under the same key so a bad seed is not retried. The cache is disposable.
- Proof: 35% and 20% on small blobs [65]. Break-even [66]. ccache 145x [57]. DDC disposability [59]. Failure folder [62].
### Agent activity timeline: Tracy's model
- Each span is a fixed record under 32 bytes, in append-only blocks, on one track per agent. Prompts and payloads stay in SQLite by id.
- Fold spans under 3 px. Keep failures visible at every zoom, as Tracy keeps locks.
- Find visible spans on a worker. Draw on the render thread.
- Proof: 22 bytes, billions, 3 px, 33x [20]. Perfetto's 2 GB cap and 2 to 4x inflation [22].
### Replay scrub: state keyframes plus deterministic re-sim
- Today `keel-run@1` records a tape and checksums every `every` ticks. It has no state snapshots. Add them on the editor path only.
- On scrub, show the nearest keyframe in the same frame, then re-sim to the exact tick on a worker, then swap.
- Keep a sliding set of keyframes around the playhead. Evict by distance.
- Value graphs use M4 per pixel column, so a spike can't hide.
- Mine: with keyframes 120 ticks apart, exact re-sim in 8 ms needs 15 ticks per ms, 250x realtime at a 60 Hz tick. Most sims won't reach that, so the two-step display is required.
- Proof: Houdini's sliding Cache SOP [82]. Latest-at caching in Rerun [24]. M4 [30]. Tape determinism is proven in `packages/replay`.
### Fit report tables: Arrow columns with a canvas grid
- "Fit report" is not defined in the repo. I treat it as large numeric tables.
- Reports are Arrow files. Mapping one costs nothing, and a cell is O(1).
- Sort, filter and group run on a worker over columns. The grid gets a row index array back.
- Proof: Arrow [67]. Perspective's design [27]. Canvas grids [26][29]. No published row benchmark was found, so our gate is the proof.
### Log view: bytes plus a line-offset array
- Logs are raw bytes in a ring of blocks, plus a u32 or u64 offset per line. No line objects.
- Producers write to a shared ring. The UI drains once per frame, however many lines arrived.
- Format only visible lines. Search runs on a worker over bytes and streams hits.
- Proof: VS Code's old line array took 600 MB for a 35 MB file [18]. Typed tokens took 96 against 648 bytes [19]. Disruptor's 52 ns [70]. Rerun's 30 ms log to render [23].

## Targets for KEEL's editor

These are proposed targets, set by me from the anchors shown. Nothing here has been measured on KEEL. The first run sets the real baseline, and a target moves only by written decision.

Machines:

- **M4 Max**: 14 cores, 36 GB, this Mac. 120 Hz display required for frame gates.
- **M3 Pro**: 11 cores, 18 GB, `yuna-mbp`. Same display rule. Best gate host, since it is not shared with agents.
- **UHD 770**: Windows desktop, assumed 16 GB, 1080p 60 Hz. No such machine is confirmed. `windows` was offline on 2026-10-02 and its GPU is unknown.

Fixture `ref-1m`: a pinned project with a `space` of 1M rows, a 5,000-node graph, a 64-cell seed grid, 1M log lines and 100M timeline spans. Hash-pinned, seed-fixed.

| Metric | M4 Max | M3 Pro | UHD 770 | Anchor |
| --- | --- | --- | --- | --- |
| Cold start, launch to `ref-1m` interactive | 1.0 s | 1.2 s | 2.5 s | Nielsen 1 s [1]; Zed under 1 s [8] |
| Warm start, same, OS and asset caches warm | 250 ms | 350 ms | 800 ms | Mine |
| Idle memory, all processes, RSS, after 60 s | 400 MB | 400 MB | 500 MB | Between reviews of Zed and VS Code [78] |
| Event to present, p50 / p99 | 10 / 17 ms | 12 / 20 ms | 20 / 33 ms | Two frames, Mine |
| Input to photon, p50 / p99 | 30 / 45 ms | 35 / 50 ms | 50 / 80 ms | Best Luu machines 50 to 60 ms with keyboard [4] |
| Frame work, CPU+GPU, p50 / p99 | 4 / 8 ms | 6 / 8.3 ms | 12 / 16.6 ms | 8.33 ms [7]; RAIL 10 ms at 60 Hz [11] |
| Panel open, cached, p50 / p99 | 16 / 50 ms | 20 / 66 ms | 50 / 100 ms | Nielsen 100 ms [1] |
| Search, key to first results, p50 / p99 | 16 / 50 ms | 20 / 66 ms | 40 / 100 ms | RAIL 50 ms [11] |
| 1M-row scroll, frame p99 | 8.33 ms | 8.33 ms | 16.67 ms | [7] |
| 1M-row jump to end, real rows | 50 ms | 66 ms | 100 ms | [1] |
| Hot reload, constant edit, key to viewport, p50 / p99 | 100 / 400 ms | 150 / 400 ms | 300 / 1000 ms | Nielsen; Doherty rule of thumb; Flutter sample 978 ms [54] |
| Hot reload, one module, p50 / p99 | 250 / 1000 ms | 350 / 1000 ms | 800 / 2500 ms | Nielsen 1 s [1] |
| Seed thumbnail, cache hit to screen | 1 frame | 1 frame | 1 frame | [65] |
| Seed thumbnail, fresh 128 px, p50 / p99 | 30 / 100 ms | 40 / 130 ms | 120 / 400 ms | Mine; depends on recipe |
| Seed grid, 64 fresh, all done | 500 ms | 800 ms | 3 s | Mine |
| Graph 5,000 nodes, pan and zoom, frame p99 | 8.33 ms | 8.33 ms | 16.67 ms | flowgl 5K at 60 fps claim [37] |
| Graph 5,000 nodes, open cached | 100 ms | 133 ms | 300 ms | [1] |

Molten compile time and generator cost are unmeasured here. They could make the hot reload and thumbnail rows wrong in either direction. Measure them before accepting these rows.

## How each gate runs

One command, `editor-perf`, drives a real release build through a scripted trace. It writes `keel-editor-perf@1` JSON. Follow the rules in `docs/OPTIMIZED_GAMES.md`: exact source hash, machine, display mode, five alternating matched rounds, warmup excluded, readback and screenshots outside measured frames, fallback and cleanup tested.

Rules for every gate:

- At least 1,000 frames per round. That is about 8.3 s at 120 Hz. Fewer samples make p99 meaningless.
- Refuse to run if 1-minute load is above a quarter of the core count, or on battery, or if the refresh rate is wrong. A refused run is not a pass. **Mine**
- This Mac is shared and often loaded, so a run here is often refused. Make `yuna-mbp` the nightly gate. Clone to `~/work/<task>` and remove it afterward. Do not ship REDLINE from there.
- Two checks. The absolute target above must hold. The matched baseline must not worsen by more than 5% at p50 or 10% at p99. **Mine**

| Metric | How it is measured | Gate |
| --- | --- | --- |
| Cold start | Purge OS cache, launch by CLI, app stamps first interactive frame with named marks. Ten runs, median and worst | Nightly |
| Warm start | Same without purge | Every PR touching startup |
| Idle memory | Sum RSS of the process tree after 60 s idle. Report GPU bytes separately. Also check no growth over 10 min | Nightly |
| Event to present | Stamp OS event time, then the present callback on macOS, PresentMon on Windows [84]. Tracked per event in the app | Every PR |
| Input to photon | Screen-grab tool in the Typometer style [6][9] nightly. Photodiode or 240 fps camera monthly, to calibrate the software number | Nightly, monthly |
| Frame p50 / p99 | Per-frame CPU and GPU timers over a scripted pan, scrub and drag. Reject disjoint GPU samples | Every PR |
| Panel open | Marks from the open command to first full paint, each panel 50 times | Every PR |
| Search | Trace types a fixed query. Stamp first result painted and final result | Every PR |
| 1M-row scroll | Scripted fling, then jump to row 999,999. Assert mounted rows stay bounded and memory growth under 16 MB | Every PR |
| Hot reload | Script edits one `.mol` constant through the file watcher, watches for the pixel change via ID of a fixed probe tile. Compare final frame by hash | Nightly |
| Thumbnail | Empty cache then full cache, fixed 64 seeds. Assert hit rate 100% on the second pass and identical pixels | Nightly |
| Graph 5,000 | Generated fixture, scripted pan, zoom and node drag. Also assert one draw per layer stays constant as nodes grow | Every PR |
| Incremental truth | Random edit script. After each edit, compare incremental digests with a full rebuild | Every PR |

Add a scaling check: run lists at 10K, 100K and 1M rows, and graphs at 500, 5,000 and 50,000 nodes. Frame work must stay flat for lists. A growing line means something is O(n) that should not be.

## Gaps in this research

Web search hit its session limit partway through, so later items came from direct fetches of pages I already knew. Run a follow-up for these.

- No primary number for: Blender start or memory, Unreal editor start or idle memory, Unity or Godot memory, Zed startup engineering, Skip, Jane Street Incremental, Acar's original work, Bazel, sccache, Nix content addressing.
- The Chrome trace viewer's size limit was not confirmed. Perfetto stands in.
- UE-37659 was blocked. I used a search summary.
- UHD 770 specs were not read. The page I tried returned 404.
- The latency studies [12][13] came through search summaries, not the papers.

## Sources

All read 2026-11-01. "Summary" means search-result text, not the full page.

| # | URL | Supports |
| --- | --- | --- |
| 1 | https://www.nngroup.com/articles/response-times-3-important-limits/ | Three response limits |
| 2 | https://lawsofux.com/doherty-threshold/ | Doherty origin (summary) |
| 3 | https://newsletter.kentbeck.com/p/the-precious-eyeblink | 400 ms not a constant (summary) |
| 4 | https://danluu.com/input-lag/ | Key-to-screen table |
| 5 | https://danluu.com/keyboard-latency/ | Keyboard latency range |
| 6 | https://pavelfatin.com/typing-with-pleasure/ | Editor latency, pipeline, Typometer |
| 7 | https://zed.dev/blog/videogame | 8.33 ms, GPUI instancing and atlas |
| 8 | https://zed.dev/compare/vscode | Zed's start, memory, latency claims |
| 9 | https://gist.github.com/samdoidge/3bd408e872aacd24adb933fea469d024 | Baseline script pattern |
| 10 | https://blog.jetbrains.com/?p=25106%2F | Zero-latency typing causes (summary) |
| 11 | https://web.dev/articles/rail | RAIL budgets |
| 12 | https://webdocs.cs.ualberta.ca/%7Ewfb/publications/C-2014-GI-Latency.pdf | Drag thresholds (summary) |
| 13 | https://dcmpx.remotevs.com/com/tactuallabs/www/SL/papers/howMuchFasterIsFastEnoughCHI15.pdf | 8.3 ms relative change (summary, mirror) |
| 14 | https://tanstack.com/virtual/latest | Virtual list demo |
| 15 | https://bugs.webkit.org/show_bug.cgi?id=195158 | Element size caps (summary) |
| 17 | https://www.github.com/microsoft/vscode/wiki/Lists-And-Trees | Tree layers, benchmarks |
| 18 | https://code.visualstudio.com/blogs/2018/03/23/text-buffer-reimplementation | 600 MB line array |
| 19 | https://code.visualstudio.com/blogs/2017/02/08/syntax-highlighting-optimizations | Typed-array token cost |
| 20 | https://wolf.nereid.pl/posts/how-tracy-faster/ | Tracy zone size, folding, speedups |
| 22 | https://perfetto.dev/docs/visualization/large-traces | 2 GB cap, inflation |
| 23 | https://rerun.io/blog/fast-plots | 30 ms log to render, 20-30x |
| 24 | https://ref.rerun.io/docs/rust/stable/re_query/latest_at/struct.LatestAtCache.html | Chunk store and latest-at cache (summary) |
| 26 | https://github.com/tmcw/glide-data-grid | Canvas grid claims (summary) |
| 27 | https://github.com/finos/perspective/blob/asan-expr/README.md | Perspective design (summary) |
| 28 | https://support.microsoft.com/en-us/office/excel-specifications-and-limits-1672b34d-7043-467e-8e27-269d656771c3 | Excel row limit |
| 29 | https://workspaceupdates.googleblog.com/2021/05/Google-Docs-Canvas-Based-Rendering-Update.html | Docs canvas move |
| 30 | https://www.vldb.org/pvldb/vol7/p797-jugel.pdf | M4 aggregation |
| 31 | https://ar5iv.labs.arxiv.org/html/2305.00332 | MinMaxLTTB (summary) |
| 32 | https://larstofus.com/2024/12/01/gotta-go-fast-fixing-unreals-stalling-outliner/ | Outliner stall and fix |
| 33 | https://unity.com/blog/engine-platform/best-practices-from-the-spotlight-team-optimizing-the-hierarchy | Transform messaging cost |
| 35 | https://issues.unrealengine.com/issue/UE-37659 | Blueprint draw cost (summary, page blocked) |
| 36 | https://reactflow.dev/learn/advanced-use/performance | React Flow advice |
| 37 | https://flowgl-docs.pages.dev/guide/why-flowgl | Node count claims |
| 38 | https://github.com/cosmosgl/graph | GPU graph, typed arrays |
| 39 | https://www.figma.com/blog/figma-rendering-powered-by-webgpu/ | WebGPU rollout, fallback |
| 40 | https://www.figma.com/blog/speeding-up-file-load-times-one-page-at-a-time/ | Page loading numbers, shadow validation  |
| 41 | https://www.sidefx.com/forum/topic/92985 | Delayed sync (summary) |
| 42 | https://help.figma.com/hc/articles/360040528173 | Memory limit alert (summary) |
| 43 | https://foldit-org.github.io/viso/deep-dives/picking-and-selection.html | Async pick (summary) |
| 44 | https://ref.rerun.io/docs/rust/stable/src/re_renderer/draw_phases/picking_layer.rs.html | Picking layer (summary) |
| 45 | https://advances.realtimerendering.com/s2015/aaltonenhaar_siggraph2015_combined_final_footer_220dpi.pdf | GPU-driven culling timings |
| 46 | https://rust-analyzer.github.io/book/contributing/architecture.html | Salsa use, cancellation |
| 47 | https://rust-analyzer.github.io/blog/2023/07/24/durable-incrementality.html | Durability, 300 ms |
| 48 | https://docs.rs/crate/salsa/latest/source/book/src/reference/algorithm.md | Red-green, backdating (summary) |
| 49 | https://www.microsoft.com/en-us/research/uploads/prod/2018/03/build-systems-a-la-carte.pdf | Early cutoff, design space |
| 50 | https://buck2.build/docs/insights_and_knowledge/modern_dice/ | DICE design |
| 51 | https://engineering.fb.com/2023/10/23/developer-tools/5-things-you-didnt-know-about-buck2/ | Buck2 2x (summary) |
| 52 | https://turbo.build/pack/docs/core-concepts | Turbopack cells, aggregation tree (summary) |
| 53 | https://nextjs.org/blog/next-15 | 96.3% faster updates |
| 54 | https://docs.flutter.dev/tools/hot-reload | Hot reload sample, state rules |
| 56 | https://www.cs.umd.edu/~mwh/papers/hammer13adapton.html | Demand-driven computation (summary) |
| 57 | https://ccache.dev/performance.html | ccache hit times |
| 58 | https://git-scm.com/book/en/v2/Git-Internals-Git-Objects | Content addressing |
| 59 | https://dev.epicgames.com/documentation/en-us/unreal-engine/using-derived-data-cache-in-unreal-engine | DDC tiers |
| 60 | https://docs.unity.com/en-us/engine/current/manual/assets-and-media/importing-caching-assets/unity-accelerator | Accelerator scope |
| 61 | https://docs.godotengine.org/en/stable/tutorials/assets_pipeline/import_process.html | Godot import cache |
| 62 | http://specifications.freedesktop.org/thumbnail/latest/ | Thumbnail spec history |
| 63 | https://www.rfc-editor.org/rfc/rfc5861 | Stale-while-revalidate |
| 64 | https://www.sqlite.org/wal.html | WAL behavior, limits, bug |
| 65 | https://www.sqlite.org/fasterthanfs.html | Small blob speed |
| 66 | https://www.sqlite.org/intern-v-extern-blob.html | Blob break-even |
| 67 | https://arrow.apache.org/docs/format/Columnar.html | Arrow zero-copy, O(1) |
| 68 | https://flatbuffers.dev/benchmarks/ | FlatBuffers decode numbers |
| 69 | https://capnproto.org/ | Cap'n Proto claims |
| 70 | https://lmax-exchange.github.io/disruptor/disruptor.html | Ring latency |
| 71 | https://github.com/skcript/reverse-linear-sync-engine | Linear sync study (summary) |
| 72 | https://www.inkandswitch.com/essay/local-first/ | Local-first speed |
| 73 | https://code.visualstudio.com/blogs/2022/11/28/vscode-sandbox | Process layout, code cache |
| 74 | https://redirect.github.com/microsoft/vscode/wiki/%5BDEV%5D-Perf-Tools-for-VS-Code-Development | Marks, perf bot (summary) |
| 76 | https://v8.dev/blog/improved-code-caching | Code cache 20-40% |
| 77 | https://v8.dev/blog/custom-startup-snapshots | Snapshot context creation |
| 78 | https://toolchew.com/en/zed-vs-vscode/ and https://tech-insider.org/zed-vs-vscode-2026/ | Review figures (summary; per-site attribution unverified) |
| 79 | https://oceanviewgames.co.uk/blog/posts/unity-vs-godot-vs-unreal-for-beginners | Engine open times (summary) |
| 80 | https://www.figma.com/blog/figma-faster/ | 29 s to under 8 s (summary) |
| 82 | https://www.sidefx.com/docs/houdini/nodes/sop/cache.html | Sliding cache |
| 83 | https://www.sidefx.com/docs/houdini/ref/panes/perfmon.html | Cook statistics |
| 84 | https://github.com/GameTechDev/PresentMon | Windows frame and input latency |
