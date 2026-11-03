# Engine foundations for an editor

What KEEL already offers that an editor would build on, read on 2026-11-01. Commit `968be99`.

Path prefixes:
- No prefix: this worktree.
- `P:` `/Users/ravonus/dev/wt/keel-engine-pipeline` at `efa8559` [private].
- `M7:` `/Users/ravonus/dev/wt/keel-engine-m7` at `1b6c858` [private].
- `S:` `/Users/ravonus/dev/keel-sdk`.
- `X:` `/Users/ravonus/dev/keel-engine-private` [private].

`[private]` means private or unreleased. `origin/main` of keel-engine holds no `compiler/`, `native/` or `recipes/`, so everything in those folders is [private] for now, even without the tag. `packages/` is on `origin/main`.

## Short answers
- An editor already exists: KEEL Editor, an Electron app in `S:apps/desktop`. It knows modules and token projects. It knows nothing about Molten.
- `packages/studio` isn't an editor. It's a product-shot renderer.
- The native renderer owns no window, so it can be embedded. No shared-texture path exists yet.
- `check` takes about 30 ms. Anything that runs code compiles with clang, about 1 to 15 s cold, with no daemon and no hot swap.
- Part ids reach the G-buffer and stop there. Clicking a pixel gets you a draw index at best.
- `file` and `derive` work in `native/generate`, not in Molten syntax. `agent` and `blender` are a comment.

## 1. Packages and the existing editor
### The five packages
| Package | What it is | Editor use |
| --- | --- | --- |
| `packages/studio` | Live product-shot renderer: GGX, procedural studio light, glass, bloom, two tiers (`packages/studio/src/index.ts:1-3`). Only user here is `packages/handheld` | Keep apart. The name collides with KEEL Studio |
| `packages/builder` | Voxel and character authoring by op list (`packages/builder/README.md:1-20`). Sessions, undo, `applyOp`, `streamOps`, `runOps` (`packages/builder/src/ops.ts:286`, `:625`, `:677`, `:696`). Op schema for agents (`ops.ts:844`). Live chunk remeshing (`packages/builder/src/live.ts:37`) | Reuse the idea: one op list for hand and agent |
| `packages/runtime` | Module registry: manifests, dependency resolution, packs, entities, attributes (`packages/runtime/src/index.ts`, `manifest.ts:8`, `engine.ts:49`) | Reuse for module graph views |
| `packages/capture` | Stills, WebM, GIF, offline MP4 from a canvas (`packages/capture/src/capture.ts:137`). `film` steps frames, so a seed gives the same clip | Reuse for web previews and trailers |
| `packages/import` | glTF, OBJ, STL, .vox into builder data plus an op list (`packages/import/README.md:1-40`). No game ships it | Reuse as the `file` intake. It makes voxels and ops, not Molten levels |

The builder's own README says its editor UI lives in `S:apps/desktop` (`packages/builder/README.md:6-7`). Import's README says the same (`packages/import/README.md:5-6`).

### The editor concept that exists
**KEEL Editor, Electron 44, React 19, tRPC** (`S:apps/desktop/README.md:1-6`, `S:apps/desktop/package.json:46`). The app declares itself `private: true`.

- Its window title is KEEL Editor (`S:apps/desktop/src/main.ts:624`). Projects live in one SQLite row of JSON with a revision (`S:apps/desktop/src/workspace.mjs:75-79`). Compare-and-save at `:89-93`. `projectSchema` (`workspace.mjs:24-40`): title, intent, files, objectIds, runtimeModules, contractIds, creation, presentation, listing, metadata, publication. Source files sit inside the row.
- `creation.template` includes `game` (`workspace.mjs:36`). A game setting is only `{ id, seed, pixels }` (`S:apps/desktop/src/game-engine/game-project.mjs:9-15`). The Game tab shows the module graph and sizes, and runs the game in a sandboxed iframe (`S:apps/desktop/src/game-engine/game-workspace.tsx:1-5`, `:83`).
- Builder, level, sound and codec panels exist in `S:apps/desktop/src/game-engine/` (about 2,500 lines of panels). Engine work runs in a Node worker against a local checkout. The worker is recycled when sources change (`S:apps/desktop/src/game-engine/game-engine-service.mjs:2-6`). This is the only source-change reload in the system. It needs `KEEL_GAME_ENGINE_ROOT` or a checkout, so it's a development feature (`game-engine-service.mjs:5`, `:13`).

**`keel-editor-project-*` MCP tools.** Four tools: list, read, update, open (`S:packages/mcp/src/editor-tools.ts:4-22`). They talk over a private socket to the desktop workspace (`S:apps/desktop/src/workspace-service.mjs:10-36`, `:39`). `update` needs the latest revision and an allowed field (`workspace-service.mjs:9`, `:20-23`). `game` is in the allow list, so an agent can set which module a project plays.

**`keel-studio-*` MCP tools.** These drive the hosted site at studio.onkeel.io [private]: connect, capabilities, project, intake, draft, stage-project, media, access (`S:packages/mcp/src/tools.ts:1900-1905`, `S:packages/mcp/src/studio-private-tools.ts:20`, `:47`). They cover release drafts, staging and wallet review. They aren't an authoring surface. The server's guidance says hosted Studio is the default and Desktop is optional (`S:packages/mcp/src/studio-wallet-guidance.ts:1`).

`S:apps/studio` has no site source, only viewer scripts and a package file. I didn't find the site's source. `/Users/ravonus/dev/keel-site` mentions the URL and may hold it. Not verified.

**Stale docs.** `docs/ARCHITECTURE.md:217` names `packages/editor-kit` and `:219` names `packages/mcp`. Neither folder exists. Molten doesn't appear in `S:apps/desktop/src`, `S:packages/mcp/src` or `S:packages/game-engine` (searched, no hits).

**Plan of record.** The editor reads the same manifests agents read, and saves plain Molten files. It's not scheduled (keel-space `docs/ENGINE-CONVERSION-SPRINT.md:242-244`).

### Reuse or keep apart
| Reuse | Keep apart |
| --- | --- |
| Op list pattern, for edits by hand and by agent | The name Studio. It means the package, the hosted site, its MCP tools |
| Revision-checked updates, socket client (`S:packages/sdk/src/editor-client.ts:5`, `:12`) | Publication, wallets, receipts. The socket refuses them already (`workspace-service.mjs:8-9`, `:22`) |
| `packages/import`, `packages/capture`, `packages/runtime` | The SQLite project format. Molten source must stay plain files, which it can't be inside a JSON row |
| Sandboxed iframe preview for web targets | Voxel data as a source of truth. It would be a second format beside Molten |
| Agent chat, review cards, memory (`S:apps/desktop/AGENT_WORKSPACE.md:1-30`) | `packages/studio` renderer. It's a different look from the mesh pass |

Open choice: a new app, or a new mode in KEEL Editor. This audit can't decide it. A Molten project could link to a folder from a desktop project.

## 2. Native engine: `native/keel`, `native/gpu`, `native/generate` [private]
### Backends
`keel::gpu::Gfx` is the one interface (`native/gpu/include/keel/gpu/gfx.hpp:1-9`, class at `:141`). It has two backends, `sdl` and `gl`. SDL GPU gives Metal, Vulkan and D3D12 (`gfx.hpp:4`, `native/CMakeLists.txt:7`). It runs embedded SPIR-V and MSL only. `create_program` refuses text (`gfx.hpp:182`). GL gives WebGL2 and desktop GL 4.1 core or later (`native/gpu/include/keel/gpu/gfx_gl.hpp:1-6`). It compiles text live. `keel_gpu_core` has no SDL and no GL. A WASM build pulls no SDL (`native/gpu/CMakeLists.txt:1-8`). SDL 3.4 source, or an installed SDL3 of 3.2 or later (`native/cmake/sdl3.cmake:1`, `:13`). Direct Metal or Vulkan code: none. They're only reached through SDL. `keel::gpu::MeshPass` is the renderer (`native/gpu/include/keel/gpu/mesh_pass.hpp:1-21`). Cull, shadow, G-buffer, paint, bloom, plus volumes, particles and sprites. Threading: one thread, the one that owns the device (`gfx.hpp:29`).

### Windows and embedding
- Nothing in `native/` creates a window. A search for `SDL_CreateWindow` found none. The host owns it. `native/keel` has no platform code (`native/README.md`, table, and `native/keel/CMakeLists.txt:24`). Only `X:native/space/tools/play_native.cpp:30` makes one [private], an SDL GL window. `make_sdl_gfx(device)` takes the caller's device (`native/gpu/include/keel/gpu/gfx_sdl.hpp:12-13`). `make_gl_gfx` takes the caller's current context (`gfx_gl.hpp:1-2`, `:20`).
- `sdl_wrap_texture` adopts a texture it doesn't own, such as a swapchain's (`gfx_sdl.hpp:15`). `sdl_use_command_buffer` records into the caller's command buffer (`gfx_sdl.hpp:17-20`). `MeshTarget.colour` is any colour-target texture (`mesh_pass.hpp:237-256`). `default_target()` exists on GL only (`gfx.hpp:223`). GL has no twin of `sdl_wrap_texture`. A foreign GL texture can't be wrapped today.

So a viewport could go in another app today in these ways:

1. A web view: a WebGL2 canvas through `keel_gpu_gl` under emscripten. `gfx_smoke` does this (`native/gpu/test/gfx_smoke.cpp:390-394`).
2. A child native surface owned by the host, with `SDL_GPUDevice` and a swapchain. SDL has window-from-native-handle support as far as I know. Nothing here tests it.
3. CPU readback into a bitmap. Slow but works now.

### Shared textures
IOSurface, DXGI shared handles, dmabuf, CAMetalLayer: none in `native/` (searched). `sdl_wrap_texture` takes an `SDL_GPUTexture*`. It doesn't help unless the SDL texture wraps a shared one. I couldn't verify whether SDL 3.4 can import an external texture. Check this first. If it can't, the path is CGL `IOSurface` on Mac through GL, or a Metal, D3D12 or Vulkan side path. The SDL backend is a single file of 471 lines (`native/gpu/src/gfx_sdl.cpp`), so a small addition is feasible.

### Headless
`native/keel` builds and tests headless (`native/keel/CMakeLists.txt:24`). `gfx_smoke` draws a real frame through SDL GPU offscreen, with no window (`native/gpu/test/gfx_smoke.cpp:1`, `:427`). `keel::exact` is Level 3: integer triangles on the CPU, same pixels anywhere (`native/exact/include/keel/exact/raster.hpp:1-2`). `keel_generate_tool` drives generation from a shell, one line of JSON an answer (`native/generate/tools/main.cpp:1-8`).

### Readback
`Gfx::read_rgba8` copies a colour texture to memory, top row first (`gfx.hpp:225-232`). It blocks on a fence (`native/gpu/src/gfx_sdl.cpp:372-394`). No async form exists. SDL takes rgba8 or bgra8. GL takes rgba8 only, not the default target (`native/gpu/src/gfx_gl.cpp:497`). It refuses under `sdl_use_command_buffer` (`gfx_sdl.cpp:374`). So an embedded viewport on the caller's command buffer can't read back through it. `MeshPass::read` wraps it (`mesh_pass.hpp:351`).

### Picking
Part ids are in the mesh and the G-buffer, then lost.

- `LookMesh.attrs` is `[slot, u, v, part]` per vertex (`mesh_pass.hpp:46-56`). `MeshPass` keeps rest bounds per part (`native/gpu/src/mesh_pass.cpp:731-737`). The G-buffer stores `(draw << 16) | part` (`native/gpu/shaders/keelmesh_gbuffer.frag:230`). 16 bits each. That texture is private and rgba32ui (`native/gpu/src/mesh_pass.cpp:593`). `read_rgba8` can't read that format. `MeshStyle.ids` paints ids into colour (`mesh_pass.hpp:206-207`, `native/gpu/src/mesh_pass.cpp:1152-1153`).
- That id is the draw only: `vId = gb.y >> 16` (`native/gpu/shaders/keelmesh_paint.frag:400`, `:183`). The part is dropped. So today: a second draw with `ids` to an rgba8 target, then a blocking read, gives a draw index up to 16 bits. No part. Selection look has a start: `MeshDraw.marked` and `MeshStyle.mark_filter` (`mesh_pass.hpp:140`, `:220`). `before_meshes` puts depth ahead of the meshes (`mesh_pass.hpp:204`). It could serve gizmos. `compiler/src/tools_see.cpp:133` keeps a part column in its CPU raster, but `see` reports no per-pixel part.

At sim level a hit does return a path: `mol::path_of(rows, number)` (`compiler/src/runtime_header.cpp:411-416`), proved by `compiler/test/evidence/hits_compare.cpp:53`. It comes from collision spheres, not pixels.

Does a recipe's `number` equal the mesh's `part`? `MOLTEN.md:418` wants it. Compiler output never names `LookMesh` or `MeshPass` (searched). The join is in private host code, which I didn't trace.

### Replay and determinism
`packages/replay`: input tapes, checksums, transcript hash chain. `molten-replay@1`: seed plus inputs (`compiler/AGENTS.md`, "A run file"). `molten-snapshot@1` with an FNV digest over tick and tables (`compiler/protocol/game.ts:13-22`). `-ffp-contract=off` everywhere (`native/CMakeLists.txt:29`). C++, WASM and TS replays are compared on M7 (`M7:compiler/test/protocol/`) [private]. I didn't rerun them.

### Generation modes and pools
Four modes: `live`, `on_load`, `first_run`, `build` (`native/generate/include/keel/generate/plan.hpp:23`, `engine.hpp:1-8`). `Engine::resolve`, `begin`, `get`, `Job`, `Loader` for slices with real progress (`engine.hpp:92`, `:121`, `:177`). `Engine::report()` gives target, digest, pool and counters as JSON (`engine.hpp:147`). `Stats` counts generated, pool, cache, pack, bad, evicted (`engine.hpp:85`). Pool: per-path budgets, least-recently-used trim (`native/generate/src/engine.cpp:188`). The Molten runtime has `Shared<Key,Value>` (`compiler/src/runtime_header.cpp:418`). TS has `createMeshPool` (`packages/bake/src/mesh-pool.ts`). Web: `native/generate/web/main.cpp`, `keel-loader.mjs`.

### Hot reload of anything
| Thing | State |
| --- | --- |
| Meshes | `set_mesh(key, mesh)` replaces by key (`mesh_pass.hpp:322`). Works by design, not tested as reload |
| Looks | `set_looks` replaces (`mesh_pass.hpp:327`) |
| Generated bytes | `begin_scene`, `begin_load` clear results (`native/generate/src/engine.cpp:267`, `:275`). A new `Engine` is needed for a new target: `Config` is set at construction (`engine.hpp:109`) |
| Shaders on GL | `create_program` takes text live. On SDL, no: embedded only |
| Shaders by file watch | Design only (`docs/SHADER_SYSTEM.md:471-477`). `packages/shader` doesn't exist |
| Molten code | Nothing. See section 3 |
| TS engine | Desktop recycles its worker. No game state survives |

## 3. Compiler [private]
C++20, no dependencies, about 19,500 lines with tests (`compiler/README.md:1-3`). The dispatch is `compiler/src/main.cpp:588-614`.

### Tools, shapes and time
Measured 2026-11-01 on this Mac (M4 Max) at 1-minute load about 7, on `compiler/examples` and a scratch copy. Compiler built `-O1`, from a clean object dir in 4.6 s on 8 jobs. One run each unless noted. Cold means the source hash was new. Warm means the cached exe ran. `--target gbc` costs include GBDK. Load rose above 40 after these, so I stopped measuring.

| Tool | Cold | Warm | `--json` shape |
| --- | --- | --- | --- |
| `check` | 30 ms (first run 150) | 30 ms | `{ok, diagnostics[]}`. Each has `code, severity, file, span{line,col,endLine,endCol}, title, message, why, fix, safe` |
| `fmt` | not timed | | Keeps comments and tail comments (tried) |
| `outline` | 26 ms | | `{file, kind, name, line, sig, members[]}` |
| `impact` | 25 ms | | `{path, kind, type, declared, reads[{in, kind, at, line}], ...}` |
| `why` static | 26 ms | | `{path, chain{name, kind, at, equation, reads[], writtenBy[], calls[]}}` |
| `why` recipe | 76 ms | | `{path, recipe, tail, reaches[]}` |
| `why --replay` | 14.6 s | 305 ms | `{path, frame, row, chain{value...}, inside[]}`. Cold is a probe build |
| `explain` | 76 ms | | `{path, kind, at, source, cpp, note}`, or code entry |
| `codes`, `agents` | 20 ms | | catalog, guide |
| `parts` | 1.2 s | 29 ms | `{recipe, parts[]}`. See section 4 |
| `see` part | about 1.2 s after edit | 35 ms | `{path, image, pixels, view, parts, triangles, coverage, bounds}` |
| `see` run | 224 to 414 ms warm | | `{path, frame, count, field, image, pixels}` or `{..., series[]}` |
| `diff` recipe | | 51 ms | `{path, pixelsChanged, parts[], same, image}`. Exit 3 when they differ |
| `step` | 2.4 to 2.7 s | 32 ms | `{frame, tick, digest, rows, failures, always[], replay}` |
| `snapshot` | as step | 32 ms | `molten-snapshot@1` |
| `replay` | 1.7 s | 40 ms for 601 frames | `{replay, ok, marked, frames, tick, digest, sourceChanged, stamped, failures, firstFailure, diagnostics}` |
| `try` art | 5.3 s | 5.4 s | `{path, pixels, bounds, matches, numbers[{number, written, in, line, at1.25x, parts}]}` |
| `try` value | 5.5 s | | `{path, frame, value, want, matches, tried, crashed, numbers[{..., nudged, solved, exact}]}`. 828 numbers tried |
| `fit` gbc | 6.3 s | 3.8 s | Section 5 |
| `build --target cpp` | 30 ms | | Writes `.hpp`, `.module.json`, `.parts.json`, `shared.json`, `molten_world.hpp` |
| `build --target wasm` | 1.5 s (tiny module) | | Adds `.wasm`, `.mjs`, `.wasm.cpp` |

`test` gave 28 to 51 ms refusals on the examples I tried, so I have no passing time. `melt` wasn't run. `targets` is pipeline only: see section 5. `help` lists `try`, but `compiler/README.md` doesn't. `compiler/AGENTS.md` does.

### One-line recompile
On a scratch copy. One number in `ship.mol`'s `Ship.cool`: `check` 52 ms, `build --target cpp` 30 ms, `step` 2.4 to 2.7 s, mostly clang, then `replay` of 601 frames 37 ms. One number in `ships.mol` art: `check` 25 ms, `parts` 1.26 s, `see` after that 38 ms.

Every change rebuilds the one run file. There's no incremental compile below it (`compiler/src/tools.cpp:143`, `compiler/src/main.cpp:530`). The exe is cached by a hash of all source (`tools.cpp:129`, `main.cpp:520-523`, in `$TMPDIR/molten-run`).

### Daemon, watch, language server
None. No `serve`, `watch`, `--stdio` or LSP code exists (searched `compiler/src`, `tools`). Every command loads and checks the project from disk, in a new process. At 30 ms this is fine for `check`.

### Protocol
`compiler/protocol/game.ts` is one file: `Input`, `Table`, `Snapshot`, `GameEngine`, `Digest`. Two calls: `game_snapshot()` and `game_step({ticks, inputs})` (`:25-28`). C++ answers at `compiler/src/run_header.cpp:422`, `:457`. Inputs are `set`, `send`, `spawn` and `action` (`:6-10`). It's a contract, not a wire format. Nothing serves it over a socket. A run process reads a replay file, plays from frame 0 and exits (`run_header.cpp:640-655`).

### Hot swap
| Kind | State |
| --- | --- |
| Host-side (recompile, restart, replay to the frame) | Possible today with tools. 2.5 s plus replay |
| dylib | None. No `dlopen` or shared build (searched) |
| WASM swap | No. Each `.wasm` is exports over a scratch array of f64 (`compiler/src/lower_wasm.cpp:1-3`). State lives inside the instance, with no export of a world to carry across |
| Data only | Closest thing: a probe build reads numbers by source position from `MOLTEN_TRY` (`compiler/src/run_header.cpp:690-694`, `compiler/src/tools_try.cpp:1-2`). One compile serves many trials. It's read at start, in a tool build, so not live |

`World` is a plain struct of tables (`compiler/src/lower_cpp.cpp`, `world_header`, line 2354). `step(World&)` is one tick. So copying columns across a compatible rebuild looks doable while the fields match. M7's `.ts` output may be the easiest live swap in a browser. I didn't test it.

Web targets on M7: `lower_ts.cpp` (2,302 lines), `--engine ts` on the run tools, a Chrome tester (`M7:compiler/testers/chrome/`) [private].

### Things that block an editor here
- Run tools need `clang++` on the machine (`tools.cpp:143`, `main.cpp:530`). A shipped editor doesn't have that.
- The compiler isn't built to WASM yet, though `MOLTEN.md:118` plans it. `check`-class tools don't shell out, so they're the easy half.
- No edit command. `fix` text in diagnostics is prose, and `safe` is a flag from the catalog (`compiler/src/diag.hpp:22`).

## 4. Manifests, `fix`, `try`, and pixel to source
### Part manifest [private]
Written by `recipe_manifest` (`compiler/src/lower_cpp.cpp:2316`) to `NAME.parts.json`, as `molten-recipe@1`:

```json
{
  "schema": "molten-recipe@1",
  "id": "space.hull/ship",
  "args": [{"name": "size", "type": "f64", "range": ["0.5", "2"], "default": "1"}],
  "tags": [], "author": null, "licence": null, "origin": null, "previews": [],
  "levels": ["full"],
  "parts": [{"path": "gun", "each": "identity.hardpoints", "kind": "generated",
             "tags": ["weapon"], "values": {"kind": "it.weapon"}, "parent": "it.mount",
             "levels": ["full"], "size": null, "digest": null}]
}
```

- This is the open form. It's for any key, so each part's `size` and `digest` are null when generated.
- `kind` is `generated` or `file`. File facts come from `file_facts` (`lower_cpp.cpp:66`).
- `tags`, `author`, `licence`, `origin`, `previews` at top level are hard-coded empty (`lower_cpp.cpp`, `recipe_manifest`).
- `levels` per part repeats the recipe's list of names. A part can't have its own levels: a `level` in a part block is a syntax error (tried).
- Source of each level isn't in it. Nor is any source span, or any cost beyond `size`.

`molten parts RECIPE --seed N --ARG V --json` gives the pinned form, one key:

```json
{"recipe":"ship","parts":[{"path":"hull.aft","kind":"generated","number":0,"parent":-1,
 "size":3072,"digest":"c18bc5afcafc6be0","tags":["structure"],"values":{}}]}
```

- `size` is bytes of art. `digest` is FNV-1a 64 of that art (`compiler/src/runtime_header.cpp:347-361`).
- `parent` is a number here and a path in the open form. `path` here carries the expanded index.
- No args, no levels, no triangles, no spans, no milliseconds.
- `MOLTEN.md:354` promises a cost per part. There's no generation time anywhere, in compiler or `Stats`.

**Bug.** `molten parts box crate.mol --seed 7` fails with MOL0601 (`compiler/src/main.cpp:509`). The `if constexpr (requires ...)` sits outside a template, so a recipe whose identity has no `colours` won't compile. `crate.mol` is the example with a `file` part. I reproduced this.

### `fix`
There are two systems, and they don't meet.

**In Molten.** Parsed at `compiler/src/parse_decl.cpp:416` into `DK::Fix` inside a `target` block. `apply_target` runs when a project loads with an active target (`compiler/src/target.cpp:332`). `apply_fix` (`target.cpp:266-295`) rewrites the AST by path:
- `.rule.NAME = value`: replaces that rule's body with its one assign (`target.cpp:93-117`).
- `.art.level[x] = value`: replaces or adds a level (`:127-145`).
- `.art view: ...`: records a `SpriteFix` for a baked sheet (`:147-205`, `compiler/src/project.hpp:22`). `size` must be 16 and `colours` 3 (`:173`, the same on the pipeline branch).
- `.anim...`, camera: writes the `_frames` and `_views` consts (`:222-262`). Newer than `MOLTEN.md:500`, which says refused.
- `.texture`: MOL0601, not lowered (`target.cpp:276-279`).

**In `native/generate`.** A target profile holds lines (`plan.hpp:50-56`, `native/generate/src/plan.cpp:110`). `Engine::resolve` sorts matches by specificity, sets args and may swap the source (`native/generate/src/engine.cpp:101-113`). The cache key then includes them. GEN208 refuses what it can't reach.

The compiler never reads a profile's `fix` lines. Neither `compiler/src` nor `P:compiler/src/targets.hpp` has a field for them.

`molten check` plays each `target` block through and checks it (`compiler/src/main.cpp:162-172`). `molten see --target` is promised (`MOLTEN.md:193`) and doesn't exist: `see` sets no target unless a replay names one (`compiler/src/tools.cpp:174`).

### `try`
A probe build gives each number in the source a key `file:line:col` (`compiler/src/lower_cpp.hpp:94-101`). `MOLTEN_TRY=key=value;...` overrides it at run (`compiler/src/run_header.cpp:690-694`). Same bits when nothing is set (`compiler/src/tools_try.cpp:1-2`).

- `try PATH=VALUE --replay R`: runs up to 8 trials at once (`tools_try.cpp:37-71`), then solves for the value. 828 numbers in 5.5 s.
- `try RECIPE_PATH [--pixels HEX]`: nudges each number 1.25x, reports what moved (`numbers[].at1.25x`, `parts`).
- `--set NUMBER=VALUE` holds a value. `NUMBER` is `file:line:col` or a const name (`tools_try.cpp:17-26`).

So `file:line:col` and `in`, the enclosing fn or const, already exist per number. That's the seed of inspector sliders.

### Click a pixel, get path, span and argument
| Step | State | Needed |
| --- | --- | --- |
| Pixel to draw | `ids` pass, blocking read | Async read. Keep ids off the main picture |
| Pixel to part | In G-buffer, not readable | Read `gB.y`, or a paint mode that writes draw and part |
| Draw to thing | Host must keep a table | `draw` to kind, row and recipe key, kept by the host or a Molten draw list |
| Part number to path | `path_of` at sim level, for spheres | Prove mesh `part` = manifest `number`. Then a compact map per recipe |
| LOD merge | Spec only (`MOLTEN.md:421`) | Keep the map from low level to full paths |
| Path to source span | Parts have spans in the AST, and none in any output. `why` recipe gives line numbers of what's reached | Add `span` to the manifest and `parts` |
| Path to recipe argument | Args are in the manifest. Which args reach which part isn't | A probe that traces arg to part, like `try` but by argument |
| Path to number | `try` output, 5 s a run | Keep the probe alive between asks |

`see` already has a CPU path with a part column (`compiler/src/tools_see.cpp:133`). A cheap first step is a `see --at X,Y` that answers with a part, with no GPU work. It's in a flat 320 px raster, not the game's picture.

## 5. Target pipeline [private]
Files on branch `sprint/target-pipeline`. This worktree has 9 profiles with `builder: none`. The branch has 41.

### Profile, `keel-target@1`
Fields (`P:recipes/targets/README.md`): `id, label, route, generate, forms, builder, class, lane, toolchain{name, host, version, env, probe}, tester, proven[], budgets{rom, ram, tiles, sprites, palettes, lines}, machine{...}, pack, borrow, maxBytes, poolBytes, limits, judgedOn, prepare[], fix[]`. Examples: `P:recipes/targets/nes.json`, `steam.json`. Inherits from nothing. Read by `P:compiler/src/targets.cpp:60-110`, and by `native/generate/src/target.cpp`.

### Classes
Seven, in `P:compiler/src/targets.cpp:21-31`: `tiles-8` (cut `gbc`), `tiles-16`, `early-3d`, `fixed-gpu`, `early-shaders`, `modern-gpu`, `browser`. Only `tiles-8` shares a cut and C output.

### Builder
`struct Builder { name, ready(), compile() }` (`P:compiler/src/targets.hpp:69`). `compile` fills `Compiled{rom, ram, symbol_bytes, artifact}`. Only GBDK is built (`P:compiler/src/builder_gbdk.cpp`). Packs add builders from `keel-target-pack@1` (`P:compiler/src/targets.cpp:112-120`). TGT304 refuses a target with no builder, TGT306 a locked one (`:225-231`).

### Tester and replay gate
Contract: `play.sh ROM OUT_DIR NAME FRAMES`. It leaves `OUT_DIR/NAME.sav` and a picture of the last frame (`P:compiler/testers/sameboy/play.sh:2`). SameBoy runs on yuna-mbp, with the replay inside the ROM. ares is second (`P:compiler/testers/ares/`).

Gate: `P:compiler/test/replay_gate.sh TARGET ENTRY REPLAY OUT_DIR [FRAMES...]`. Build with the replay, play, compare checkpoints to the same cut's native run (`replay_compare.mjs`), then take pictures at named frames. Replays must hold only `input.pad`, and their `target` must equal the cut (`P:compiler/src/class_tiles.cpp:488-491`).

### `molten targets --json`
`{targets:[{id, label, class, lane, builder, toolchain, present, tester, locked, proven[], pack?, testerCmd?}]}` (`P:compiler/src/targets.cpp:235-263`). `builder` is the built name or `none`. `present` is `here` or `not set up`.

### `fit --json`
`{target, cut, unit, limits[{name, used, budget, room, how}], kept[], lowered[], dropped[]}`. A piece is `{path, tier, rank, bytes, sprites, else?}` (`P:compiler/src/class_tiles.cpp:590-597`). `path` is source text such as `Ship: draw sheet(...)`, not a Molten path. The `lines` limit is `used: null` until `--measured REPORT` gives `mostLines` (`:571-580`). Bytes come from the link map, tiles and sprites from the plan. A target with `borrow` measures on another and says so.

`fit --target nes` took 3.2 s. MOL0512, MOL0513 and MOL0517 cover overruns and ties.

### What an editor needs that doesn't exist
- **Per-target `fix` on the 8-bit cut.** Every `tiles-8` target loads `target gbc` (`P:compiler/src/class_tiles.cpp:483`, `:533`, `load_cut`). I added `target nes { fix ... }` and got MOL0504: `nes` isn't a target. The checker's list (`compiler/src/check_decl.cpp:14`) is fixed and doesn't match the 41 profiles. So one game can't have a different sprite on NES and GBC.
- **Profile `fix` lines** don't reach Molten output.
- **Line cost per piece.** `lines` is one worst figure for the whole replay. Pieces have bytes and sprites only.
- **`fit` for other classes.** `fit --target n64` asks for a `target n64` block, then needs a builder. Most profiles have `builder: none`.
- **`see --target`.** No preview of a cut, in any form. The ROM and its emulator picture are the only view.
- **Stable paths in `fit`.** A piece can't link to a manifest path.
- **Sheet sizes.** 16 pixels and 3 colours only.
- **Progress.** Builders and testers print on finish. There's no stream.
- **Live emulator frames.** Testers are batch runs, over ssh for SameBoy.

## 6. Levels: `file`, `derive`, `agent`, `blender`
| Source | In `native/generate` [private] | In Molten syntax |
| --- | --- | --- |
| `file` | Works. `.glb` by digest, named nodes become parts, refuses other forms (`levels.hpp:3-6`, `:45`, `native/generate/src/glb.cpp:150`, GEN210, GEN211) | `part x = file "..."` only (`compiler/src/parse_member.cpp:246-249`). `level low = file "x"` is MOL0110 (tried) |
| `derive` | Works. `lod`, `sprite` with view, `tiles` (`levels.hpp:50-70`, `native/generate/src/derive.cpp:80`, `:123`). Sprites go through the exact renderer | `derive.sprite(...)` is MOL0201 (tried). A `level` value is any expression, so it means a function call |
| `agent` | Comment only (`levels.hpp:6`) | `level t = agent "x"` is MOL0110 (tried) |
| `blender` | Comment only (`levels.hpp:6`) | None |

- `keel-levels@1` is the table format (`levels.hpp:12-20`). `add_levels` reads it (`native/generate/src/levels.cpp:97`). `check_levels` reports gaps and sources (`levels.cpp:115`). No Molten tool calls it. The compiler's `check_levels` is a different function, for order of levels (`compiler/src/check_decl.cpp:203`). The compiler neither writes nor reads `keel-levels@1` (searched). Molten generated levels are real expressions (`compiler/examples/hull.mol:22`).
- `crate.mol:24` is the only `file` part in the examples, a `.bin`. The manifest records no level source. No approve flow, stored digest flow, or Blender runner exists. A search for `blender` hit only `levels.hpp`.

## 7. Gaps, ranked
Size: S under a week, M weeks, L a month or more, for one agent-driven stream. Rough.

**Must have, for a first useful editor**
| # | Gap | Where | Size |
| --- | --- | --- | --- |
| 1 | Long-lived compiler service over stdio: project in memory, `check`, `parts`, `see`, `why`, `impact`, JSON-RPC | `compiler/src/main.cpp`, tools | M |
| 2 | Source edit ops: set a number by `file:line:col`, add a `fix` line, add a part, through the formatter | New, beside `format.cpp` | M |
| 3 | Span in manifest and `parts`: part, level, kind members | `recipe_manifest`, `main.cpp:511` | S |
| 4 | `parts` joins the manifest: args, levels, triangles, source | Same | S |
| 5 | Fix `molten parts` for identities with no `colours` | `main.cpp:509` | S |
| 6 | Part id readback: readable draw and part at a pixel | `mesh_pass.cpp`, `keelmesh_paint.frag`, `gfx.hpp` | S to M |
| 7 | Molten to renderer bridge in public code: recipe art to `LookMesh`, `number` = `part`, draw table | New. Private code does part of it today | M |
| 8 | Run session: a process that stays up, takes `game_step`, answers snapshots on a pipe | `run_header.cpp`, `protocol/game.ts` | M |
| 9 | Molten in KEEL Editor or a new app: project kind, plain files on disk | `S:apps/desktop` or new | M |
| 10 | MCP tools for Molten. None exist | `S:packages/mcp` | S to M |

**Needed soon after**
| # | Gap | Where | Size |
| --- | --- | --- | --- |
| 11 | Data-only live tweak: `try` numbers on a running game | Probe build, session from 8 | M |
| 12 | Code hot swap with state carried across: WASM or dylib, and a rule for changed columns | Lowering, `world_header` | L |
| 13 | Faster rebuild: cached engine headers, a lower opt tool build, or an interpreter for tool runs | `tools.cpp:143` | M to L |
| 14 | No clang on a user's machine: bundle, or interpreter, or compiler service | Packaging | L |
| 15 | Compiler to WASM for `check`-class tools | `compiler/CMakeLists.txt` | M |
| 16 | Non-blocking readback, and readback under a caller's command buffer | `gfx_sdl.cpp`, `gfx_gl.cpp` | M |
| 17 | Shared texture: IOSurface first, then DXGI, dmabuf. Test SDL's import first. GL wrap at least | `native/gpu` | M each, L total |
| 18 | Scrub: snapshots in memory instead of replay from 0 | `run_header.cpp` | M |
| 19 | Per-part cost: generation ms, triangles, GPU bytes | `native/generate`, manifest | M |
| 20 | Level sources in syntax, `keel-levels@1` emitted, source in manifest | Parser, `lower_cpp.cpp` | M |
| 21 | `see --target`, on cuts, with the real renderer as well as the raster | `tools_see.cpp` | M |
| 22 | Per-target `fix` for all profiles, target list from profiles | `check_decl.cpp:14`, `class_tiles.cpp` | S to M |
| 23 | One `fix`: join Molten's AST rewrite and the profile's arg lines | `target.cpp`, `engine.cpp` | M |

**Later**
| # | Gap | Where | Size |
| --- | --- | --- | --- |
| 24 | `agent` levels: request, approve, store by digest | New | M |
| 25 | `blender` levels: a runner through the user's Blender | New | L |
| 26 | Arg-to-part trace, for the inspector | Probe build | M |
| 27 | LOD merge map back to full paths | Recipes, manifest | M |
| 28 | Line cost per piece in `fit`, with a stable path | `class_tiles.cpp`, testers | M |
| 29 | Sheet sizes beyond 16 by 3 colours | `target.cpp:173`, `class_tiles.cpp` | M |
| 30 | Builders and `fit` for other classes | `P:compiler/src/` | L each |
| 31 | `.texture` fixes, `from` and part swaps | `target.cpp:276`, `parse_member.cpp` | M |
| 32 | Live emulator stream in a viewport | Testers | M |
| 33 | Shader reload on SDL builds. Use GL in the editor until then | `gfx_sdl.cpp` | M |

Small cleanups, all S: `compiler/README.md` lacks `try`; `outline.cpp:11` doesn't handle `Anim` or `Fix`; `docs/ARCHITECTURE.md:217-219` names folders that don't exist; `MOLTEN.md:500` is out of date on `fix`.

## What I couldn't verify
- Whether SDL 3.4 can import external GPU textures, or host in a child native view here. I didn't test either. How the private game maps recipe art to `LookMesh`, and whether `number` equals `part`. I read only the window line of the private host. Any native renderer frame. I built nothing under `native/`, so `gfx_smoke` and all `native/generate` behaviour are from reading code and comments.
- Metal, Vulkan, D3D12 and GL frame costs. None measured. M7 cross-engine equality, and TS output as a hot-swap path. `test` with a passing replay, `melt` timing, and `fmt` timing.
- `pack` and `keel_generate_tool` timing. The tester and replay gate. I read them and didn't run them. The hosted Studio site's source.
- Size estimates are judgement, not measured.
