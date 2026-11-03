# Editor UI stack research

Question: which technology should KEEL's desktop editor use on Mac, Windows and Linux?
Date: 2026-11-01. Evidence is web pages, repo files and this repository. Nothing here was built or run.

## Answer

> Update 2026-11-01: Weft and Warp replace React. See [weft-warp](weft-warp.md) and `DESIGN.md`.

**Pick:** Electron with React and TypeScript for the editor shell. Run `keel_gpu` as a separate native viewport process.

**Second choice:** Qt 6, with Widgets for docking and inspectors and Qt Quick where it helps, under LGPL with dynamic linking.

**Why:** Agent-buildability is the heaviest criterion, and only the web stack has a full loop today:

- One rendering engine on every OS, a DOM and an accessibility tree, Playwright and CDP, hot reload, and the largest public corpus.

VS Code's own repo depends on Playwright. PlayCanvas's browser editor ships Playwright end-to-end tests and an MCP integration.

**Main cost:** memory, disk and a real airspace problem around the viewport. Electron does not win on smoothness, memory or size. It wins on the loop.

**Not proven:** The agent advantage is inferred from tooling and corpus size. No source measured it. The spike below measures it against a Qt control arm.

## Labels

- **[3P]** third-party measurement with stated method.
- **[Vendor]** claim by the project or vendor.
- **[Blog]** single author, weak or unknown method.
- **[Repo]** read directly from a repo file or API on 2026-11-01.
- **[Memory]** not verified in this session. Treat as a lead.

The search budget ran out late in the work. Items marked [Memory] are the gaps it left.

## Facts from this repository

- The licence is MIT. [Repo] `native/cmake/sdl3.cmake` targets SDL 3.4. [Repo] `native/gpu/src/gfx_sdl.cpp` line 130 picks MSL, else SPIR-V. [Repo]
- `native/gpu/test/gfx_smoke.cpp` line 427 asks SDL for MSL and SPIR-V only. [Repo] `SDL_gpu.h` says DXBC and DXIL are the D3D12 formats, and SPIR-V is for Vulkan. [Repo] So `keel_gpu` cannot select D3D12 today, though comments in `gfx.hpp`, `gfx_sdl.hpp` and `native/CMakeLists.txt` say it can. Windows will run on Vulkan until DXIL or DXBC is added.
- `SDL_gpu.h` shows no external-texture import, no IOSurface, no dmabuf and no native texture handle. [Repo] An SDL forum question on shared handles got the same reading: no route in the docs. [Blog] So zero-copy sharing is not free. It needs an SDL patch, a parallel Metal/Vulkan path, or readback.
- SDL3 window creation can wrap an NSWindow, NSView, HWND, X11 window or wl_surface. [Vendor] So in-process drawing into a host surface is supported. Cross-process needs more work. The repo already has `packages/react`, `packages/ui`, `packages/studio` and a TS engine. [Repo]
- The web stack reuses them. Other stacks do not.

## Published numbers

Few numbers are good. None use an editor-sized app.

| Source | Result | Quality |
|---|---|---|
| Elanis comparison, empty app, startup, release | Electron 153 ms Win, 582 ms Mac, 199 ms Linux. Tauri 576 ms Win, 1412 ms Mac, about 30 s Linux | [3P] GitHub CI, no GPU, noisy, no run dates. The Linux figure looks like a CI artefact |
| Same, process memory, release | Electron 279 MB Win, 364 MB Mac, 589 MB Linux. Tauri 307, 96, 94 MB | [3P] Same limits |
| Same, build size | Electron 296 to 385 MB. Tauri 3 to 5 MB | [3P] Unpacked size, likely not installer size |
| Hopp, six windows, Mac | Tauri 172 MB, Electron 409 MB. Bundle 8.6 vs 244 MiB. Startup gap under 1.5 s | [Blog] N=1, says so itself |
| tech-insider, July 2026 | Tauri 380 ms, Electron 1420 ms cold start | [Blog] SEO page. Contradicts Elanis |
| Zed vs VS Code | 180 ms vs 2.1 s cold start | [Blog] Second-hand. No method |
| GPUI 120 fps | Stated goal in blog posts | [Blog] No independent frame times found |
| Avalonia 12 | Up to 1,867% FPS gain on a 350,000-element scene | [Vendor] Gain against itself |
| Squish MCP 0.2 | 1,000+ element apps, 60% faster than 0.1 | [Vendor] |
| Electron offscreen, CPU mode | Max 240 fps | [Vendor] Shared-texture cap not stated |
| 1771 Technologies grid test | 10K to 500K rows, public code. Excludes canvas grids | [3P] by a grid vendor |
| Glide Data Grid | Millions of rows | [Vendor] No head-to-head |
| React Flow | No numbers. Docs only give tips | [Vendor] Gap |

What this means:

- "Tauri starts faster" is not established. Sources disagree in both directions. Tauri does use less memory on Mac and Linux. Windows is about even because WebView2 is Chromium. I found no measured frame times for Dear ImGui, Qt, Slint or egui on an editor workload.
- Claims that they are smoother are reasonable but unmeasured here.

## Corpus proxy for agent knowledge

I pulled these on 2026-11-01. [Repo] They measure public activity, not model skill.

| Stack | Stack Overflow questions | GitHub topic repos | npm weekly or stars |
|---|---:|---:|---|
| React | 473,726 | | 244.7M npm |
| Flutter | 178,574 | | 180,946 stars |
| Qt | 86,258, plus 12,154 QML | 11,672, plus 45,726 QML repos | |
| SwiftUI | 41,868 | | |
| Electron | 15,267 | 33,346 | 11.7M npm, 123,697 stars |
| GTK | 8,554 | | |
| wxWidgets | 4,253 | | 7,290 stars |
| Avalonia | 597 | 2,289 | 31,743 stars |
| Tauri | 468 | 19,148 | 4.0M npm, 112,411 stars |
| Dear ImGui | 304 | 2,611 | 76,922 stars |
| egui | 62 | 2,309 | 31,908 stars |
| Slint | 18 | 540 | 24,351 stars |

Related adoption:

- `@playwright/test` 104.2M npm weekly, `@xyflow/react` 19.5M, `monaco-editor` 13.1M. Octoverse 2025: TypeScript was GitHub's top language by contributors, at 2.64M monthly. GitHub links this to agents, but frames it as correlation. Stack Overflow 2025 usage: React about 47%. That figure is from a secondary write-up.

Caveat: Dear ImGui's knowledge lives in its GitHub issues and source, so Stack Overflow undercounts it. A small tag does not mean models are bad at it.

## Stack by stack

- **Electron.** Chromium plus Node, MIT. Same engine on all three OS, so one test suite and one rendering target. Wayland is on by default from 38.2. [Vendor] Some APIs still fail on Wayland: `setPosition` and global cursor position. Regressions were real in the 38 era. [Vendor, Blog] `sharedTexture` imports IOSurface, NT handles and Linux native pixmaps as `VideoFrame`. It is marked experimental. [Vendor] Docs say your own renderer needs a native module. [Vendor] Costs: memory, disk, and frame jitter from JS if the UI is careless.
- **Tauri 2.** Small and light, but three different webviews. WebKitGTK has NVIDIA blank windows, Wayland Error 71 crashes, and silent WebGL slowdowns. Tauri's own docs say so. [Vendor] Workarounds disable the fast rendering path. `tauri-runtime-cef` is at 3.0.0-alpha.6, October 2026, with no stable release. [Vendor] CEF inside Tauri gives Electron's size and memory back, so the gain would be the Rust shell, not lightness.
- **CEF plus SDL.** Chromium without Node. CDP still works through remote debugging. `OnAcceleratedPaint` hands shared textures to a native compositor. OBS ships it, using DMA-BUF on Linux. [Repo] That can flip the layering: engine window on top, web UI as a composited texture. No airspace. Cost: you own input, IME and accessibility in windowless mode. VL.CEF reportedly exposes nothing to screen readers. [Blog] CEF API churn is more hand work, and fewer agents have seen it.
- **Qt 6.** The proven DCC choice. Mature text, IME, accessibility, HiDPI, multi-window and native menus. [Memory on details] Qt Quick is LGPLv3 or GPLv2. Qt Quick 3D is GPLv3 or commercial. [Vendor] QRhi needs `Qt::GuiPrivate` and has limited compatibility guarantees. [Vendor] `QQuickRenderControl` can render Qt Quick into an app-owned texture. [Vendor] `QQuickRhiItem` composites offscreen output, but uses Qt's device, not SDL's. [Vendor] Agent story is middling. Squish MCP is commercial and the open sample is archived. qt-commander is a community injector. [Vendor, Blog] QTest exists. No DOM-like tree ships as a standard agent tool. C++ build loops are slow. QML hot reload needs tooling. [Memory] VFX Reference Platform stays on Qt 6.8.x for CY2026 and CY2027. [Vendor]
- **Dear ImGui, ImPlot, imnodes.** MIT. Very fast to iterate on and to embed. Tracy uses it. [Repo] `imgui_test_engine` runs headless, finds items by path, and captures screenshots and video. [Vendor] It is a C++ API. Python or remote driving is not there. [Vendor] Its licence is free for individuals, open source and firms under $2M. Others pay. [Vendor] Accessibility: none. Issue #8022 is open with no implementation. Blind users get a blank window. [Vendor] The FAQ does not mention RTL. Multi-viewport is on the docking branch. Mixed-DPI monitors remain unsolved. [Vendor] Best use here: in-viewport debug panels. Not the whole editor.
- **Slint.** The surprise of this review. It ships an embedded MCP server since 1.16. Element trees, accessibility properties, clicks, drags, keys and screenshots, plus `SLINT_BACKEND=headless`. [Vendor] But the server uses internal APIs and must be pinned to an exact version. [Vendor] No token or accuracy numbers. [Vendor] The corpus is tiny: 18 Stack Overflow questions. The royalty-free licence needs a Slint disclosure, and excludes embedded. [Vendor] The pricing page says attribution is optional, which conflicts unless it means a paid plan. Read the terms before use. Docking and node-graph parts: not verified.
- **egui.** MIT/Apache. Rerun ships on it: egui 0.37 and wgpu 30 in its `Cargo.toml`. [Repo] `egui_kittest` tests through AccessKit, so the same tree serves accessibility and tests. Best design in this list. [Vendor] But KEEL is C++ and SDL GPU. egui adds Rust and wgpu next to them. AccessKit's Linux adapter is not fully usable with Orca. [Vendor]
- **Rust: GPUI, Iced, Xilem, Floem.** GPUI is Apache-2.0, 0.2.2, and "still pre-1.0" with frequent breaking changes. [Repo] Its docs say to read the Zed source. [Repo] Zed proves it can be fast. A small team should not bet an editor on it yet. `gpui-component` helps but is young. Xilem calls itself experimental. Floem is smaller. Iced is active, with 31,885 stars. None has an editor-grade docking story that I verified.
- **Avalonia 12.** MIT, April 2026. Headless mode with frame capture and xUnit or NUnit. [Vendor] New AT-SPI2 backend on Linux. [Vendor] Wayland is only in private preview. [Vendor] That fails a hard requirement today. F12 devtools left the core; a community package restores them. [Blog] Stride chose it to escape WPF. [Vendor] Adds .NET as a third runtime next to C++ and TS.
- **Flutter desktop.** BSD. Stable 3.44.8 has no public multi-window API. It is `main` channel only. [Blog] That blocks floating panels, so it fails the Unity-style brief.
- **Native per platform.** AppKit or SwiftUI, WinUI, GTK. Best platform fit and best accessibility by default. [Memory] But three editors. Every agent change is three changes with three test tools. Rejected on agent cost alone. I did not research it deeply.
- **wxWidgets.** Wraps native widgets. 7,290 stars, still active. [Repo] Weak for custom docking, graphs and modern look. [Memory]
- **Noesis.** Commercial. Indie €195 per project under €100K. Pro from €9,000. [Vendor] Proprietary code does not fit a public MIT tree.
- **Ultralight.** Commercial and closed. Free tier under $200K, 60 FPS cap, no JIT. Source is Enterprise only. [Vendor] Same problem as Noesis.
- **RmlUi.** MIT with HTML/CSS-like docs, flexbox and data bindings. It has an SDL GPU renderer, so it could sit directly on `keel_gpu`'s SDL layer. [Vendor] IME only on SDL and Win32. Accessibility and RTL are not mentioned. [Vendor] Good candidate for in-game UI. Not the editor.
- **Editor drawn in `keel_gpu`.** Godot's route. Its FAQ gives hardware acceleration, consistency, no LGPL caveats, and dogfooding as reasons. [Vendor] Bevy is going the same way: the editor will be a normal Bevy app on Bevy UI and BSN. It has not shipped after years. [Vendor] Godot only added screen readers in 4.5, partly, and it is experimental. [Vendor] KEEL would have to build text, IME, RTL, accessibility, docking and a test tree. Agents would have no outside knowledge of it. Revisit only for the viewport overlay.

## Who ships what

| Product | UI tech | Evidence |
|---|---|---|
| VS Code | Electron, tested with Playwright | [Repo] `package.json` |
| Cursor | VS Code fork | [Memory] |
| Zed | GPUI | [Repo] |
| Warp | Custom Rust, Metal. Tried Electron briefly | [Vendor] |
| Figma | C++ to Wasm renderer, WebGPU. React UI reported | [Vendor] renderer. Desktop shell [Memory] Electron |
| Linear desktop | Electron | [Memory] |
| Godot | Own toolkit, in the engine | [Vendor] |
| Unity | UI Toolkit recommended for complex editor tools, IMGUI the alternative | [Vendor] |
| Unreal | Slate | [Memory] for editor use. The page fetched confirms Slate only |
| Blender | Own UI | [Memory] |
| Houdini | Qt | [Blog] SideFX forum |
| Maya | Qt 6 from Maya 2025 | [Vendor] |
| Substance | Qt | [Memory] |
| Rerun viewer | egui, wgpu | [Repo] |
| Tracy | Dear ImGui | [Repo] |
| RenderDoc | Qt 5 | [Repo] |
| O3DE | Qt Widgets | [Repo] |
| Flax | C++ and C#. Own UI | [Memory] for UI |
| Fyrox | Own `fyrox-ui` | [Repo] |
| Stride | WPF, moving to Avalonia | [Vendor] |
| Defold | Clojure, JavaFX, cljfx | [Repo] |
| GDevelop | React, Electron | [Vendor] |
| PlayCanvas | Browser, TS. Playwright tests. MCP. MIT | [Vendor] |
| Bevy | Own, unshipped | [Vendor] |
| Spline, Rive | Web tech | [Memory] |
| Godot web editor | Same engine UI in Wasm | [Memory] |

Pattern:

- Big DCCs use Qt. Big engines use their own toolkit, with decades of staff behind it. Newer tools, including AI-era code editors, use web UI over native or Wasm engines. Nobody lists agent-buildability as a reason. That criterion is new.

## Viewport embedding

Four designs. KEEL must pick by measurement.

| Design | How | Good | Bad |
|---|---|---|---|
| Native child surface | NSView, HWND child, wl_subsurface. SDL can wrap these | Lowest latency, near zero copy | Airspace: no HTML above it. Wayland and cross-process are hard |
| Shared texture | IOSurface, NT handle, dmabuf into UI compositor | HTML can sit above it. Clean clipping | SDL GPU has no export. Electron API is experimental. Adds a frame or so. Sync is on you |
| Readback | Engine reads pixels to shared memory, UI draws them | Simplest, works everywhere, gives agents pixels | 1080p60 is about 500 MB/s of copy. Worst latency |
| UI over engine | CEF or Electron offscreen, composited by the engine | No airspace. Engine owns the window | You own input, IME and accessibility |

Evidence:

- Godot always runs the game in a separate process. A game crash cannot take the editor down. [Vendor] Godot embedding arrived on some platforms in 4.4, macOS in 4.5. Wayland was a work in progress at 4.5. [Vendor] Later Wayland status was not verified.
- Godot's limits: no window-mode changes, and only the first instance embeds. [Vendor] Unity's Multiplayer Play Mode opens Virtual Players in separate windows, up to four, sharing the artifact database. [Vendor] I could not confirm that Unity's main Game view is out of process. It appears not to be.
- Chrome's GPU process is the classic crash-isolation model. [Memory] Wry's wgpu example renders GPU content under a child webview in one window. Native webviews always sit above as subviews. [Repo] Electrobun documents no punch-through inside transparent windows on Linux. [Vendor] Expect similar pain.
- WebGPU: caniuse lists Chrome 113+ as supported, Safari 26 as partial, and Firefox as off by default. [3P] WKWebView itself was not verified. Whether WebKitGTK has WebGPU: not verified.

Recommended path:

1. Separate process from day one, so a shader or GPU hang cannot kill the editor.
2. Start with a native child surface on Mac and Windows.
3. Draw gizmos and viewport overlays inside the engine, not in HTML.
4. Render dropdowns that cross the viewport in a small child window.
5. Add readback as the agent's eye and the Wayland fallback.
6. Add shared texture only if the spike shows child surfaces fail.

The Windows path must assume Vulkan until DXIL lands.

## Agent-buildability

Every option has one shared gap: agents cannot see inside the viewport through UI tooling. KEEL needs its own engine port whichever stack wins. It should expose scene tree JSON, frame capture and frame stats over a local socket, with an MCP on top. Editor actions should be commands, so an agent can call them without clicking.

| Stack | Headless | Tree | Screenshot | Drive from outside | Hot reload | Corpus |
|---|---|---|---|---|---|---|
| Electron | Xvfb on Linux [Memory] | DOM, ARIA snapshot | Yes | Playwright `_electron`, experimental, v21+. CDP | Vite HMR [Memory] | Largest |
| CEF | Same | Same | Yes | CDP only | Same | Web yes, CEF low |
| Tauri | Partial | DOM | Yes | Playwright on WebView2 via CDP. Linux and Mac via WebDriver or WDIO | Same | Large web, small Tauri |
| Qt | `offscreen` platform [Memory] | QObject tree, no standard agent tool | Yes | QTest, Squish paid, qt-commander | QML partial | Good |
| Dear ImGui | Yes | By path, no dump | Yes | C++ only | Rebuild | Medium |
| Slint | Yes | MCP, internal API | Yes | MCP | Live preview [Memory] | Tiny |
| egui | Yes | AccessKit | Yes, wgpu | In-process tests only | Rebuild | Small |
| Avalonia | Yes | Control tree | Yes, with Skia | xUnit, NUnit, Appium | Partial | Small |
| Flutter | Yes [Memory] | Widget tree | Yes | Dart MCP, runtime inspection | Very good | Large |
| keel_gpu | Would build it | Would build it | Yes | Would build it | Would build it | None |

Notes:

- Playwright MCP gives agents the accessibility tree, not pixels. No vision model is needed. [Vendor] It takes `--cdp-endpoint`, so it can attach to Chromium-family targets. [Vendor] Attaching to Electron is not in its README. Third-party MCP servers do it. Test this.
- Chrome DevTools MCP has snapshots and performance traces. Electron support is unconfirmed. [Blog] Playwright's WebKit is not the same as an app's WKWebView. No source shows Playwright driving Tauri on Mac. Tauri's Mac route is `@wdio/tauri-service`, or CrabNebula with a paid key. [Vendor]
- `_electron` is experimental. Pin versions, and keep CDP as the fallback. macOS tests need a logged-in session for real GPU windows. [Memory]

## Accessibility, text and desktop

| Stack | Screen reader | IME | RTL | Multi-window | Native menus | Wayland |
|---|---|---|---|---|---|---|
| Electron | Good, ARIA | Good | Good | Good | Yes | Default from 38.2, gaps |
| Tauri | Differs per webview | Differs | Differs | Good | Yes | NVIDIA problems |
| Qt | Good | Good | Good | Good | Yes | Good [Memory] |
| Dear ImGui | None | Windows note only | Not mentioned | Docking branch | No | Backend dependent |
| Slint | Partial [Memory] | Partial [Memory] | Unverified | Unverified | Partial | Unverified |
| egui | AccessKit, Orca gap | Partial [Memory] | Weak [Memory] | Yes | No | Yes [Memory] |
| GPUI | Unverified | Yes, Zed ships CJK [Memory] | Unverified | Yes | Yes, on Mac | Yes |
| Avalonia | Yes, AT-SPI2 new | Yes | Yes | Yes | Yes | Private preview |
| Flutter | Good | Good | Good | Not on stable | Partial | Yes |
| keel_gpu | Must build | Must build | Must build | SDL gives it | Must build | SDL gives it |

## Licence for a public MIT engine

- Electron MIT, React MIT [Memory], Monaco MIT, xyflow MIT, Playwright Apache-2.0 [Memory]. Clean. Chromium notices must ship. CEF: BSD [Memory]. Tauri: MIT/Apache, the repo reports Apache-2.0. Qt LGPL works with MIT code. Dynamic linking and relink rights are required. Do not use GPL-only modules such as Qt Quick 3D.
- Community sources also name Qt Charts as GPL. Check Qt Graphs before use. Slint needs a disclosure, and downstream forks inherit that. `imgui_test_engine` is a CI dependency with a turnover limit on downstream users. Keep it out of shipped binaries.
- Noesis and Ultralight do not belong in a public MIT tree. GPUI Apache-2.0, egui MIT/Apache [Memory], Avalonia MIT, RmlUi MIT. All fine.

## Scores

Scale 1 to 5. 5 is best. Scores are my judgement from the evidence above, not measurements.

Weights: Agent 30, Viewport 15, Smoothness 10, Large data 10, Startup 5, Memory 5, Desktop quality 10, Parts 10, Licence 5.

- **Agent:** build, test, inspect and change.
- **Desktop:** accessibility, IME, RTL, text, HiDPI, multi-window, menus, Wayland.
- **Parts:** docking, node graphs, code view, chat.

| Stack | Agent | View | Smooth | Data | Start | Mem | Desk | Parts | Lic | Total |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Electron + React + viewport process | 5 | 3 | 3 | 4 | 3 | 2 | 5 | 5 | 5 | 4.15 |
| Qt 6 (Widgets + Quick) | 3 | 4 | 4 | 4 | 4 | 4 | 5 | 4 | 3 | 3.75 |
| CEF host + SDL viewport | 4 | 4 | 3 | 4 | 3 | 2 | 3 | 4 | 5 | 3.70 |
| Dear ImGui + ImPlot + imnodes | 3 | 5 | 4 | 4 | 5 | 5 | 1 | 3 | 4 | 3.55 |
| Native per platform | 1 | 5 | 5 | 5 | 5 | 5 | 5 | 2 | 5 | 3.50 |
| Slint | 4 | 3 | 4 | 3 | 4 | 4 | 3 | 2 | 3 | 3.40 |
| egui | 3 | 3 | 4 | 3 | 5 | 5 | 2 | 3 | 5 | 3.30 |
| Tauri 2, system webviews | 3 | 3 | 3 | 3 | 3 | 4 | 2 | 5 | 5 | 3.25 |
| GPUI | 2 | 3 | 5 | 4 | 5 | 4 | 3 | 2 | 5 | 3.15 |
| Avalonia 12 | 3 | 3 | 4 | 3 | 3 | 3 | 2 | 3 | 5 | 3.10 |
| Editor drawn in keel_gpu | 2 | 5 | 4 | 3 | 4 | 4 | 1 | 1 | 5 | 2.90 |
| Flutter desktop | 3 | 2 | 3 | 3 | 3 | 3 | 1 | 3 | 5 | 2.75 |

Sensitivity:

- At Agent weight 30, Electron leads Qt 4.15 to 3.75.
- Moving 15 points from Agent to Smoothness flips it: Qt 3.90, Electron 3.85.
- If both score 4 on Agent, Qt wins 4.05 to 3.85. The Agent gap is the whole case, which is why the spike tests it.

## What would change my mind

- The Qt arm matches Electron on the agent tasks. Then Qt wins, for smoother UI and lower memory.
- Viewport input latency through Electron is over one extra frame and cannot be fixed. Then move to Qt or CEF with UI over engine.
- `_electron` and CDP both fail to give stable headless runs on any OS.
- A native-child viewport fails on Wayland and readback is too slow.
- React graph or list views miss targets even with canvas rendering.
- Tauri CEF goes stable with Rust IPC that beats Electron's native addon route. That would be a shell swap, keeping the React UI.
- Dear ImGui lands AccessKit, and an agent bridge exists. Then it becomes credible for internal tools.
- Slint gains a public MCP API, docking and real corpus. It already has the best native agent story.
- Accessibility turns out to be a non-goal for the project. That helps ImGui, but not enough alone.

## One-week spike

Goal: confirm or kill the pick. Thresholds are proposals, not sourced numbers. Set them before coding and do not move them after.

Hosts: Apple Silicon Mac, Windows with a discrete GPU, Linux on Wayland (GNOME and KDE, one NVIDIA).

The `windows` host was last seen offline. Without a Windows run and a Wayland run, the pick stays unconfirmed.

Heavy builds should go to `yuna-mbp` when this Mac is loaded. Load was about 78 while writing.

| Day | Work |
|---|---|
| 1 | Electron, Vite, React shell with docking. `keel_gpu` process with one test scene. IPC for commands and stats |
| 2 | Native child surface on Mac and Windows. Crash and reconnect. Wayland attempt |
| 3 | Readback path and agent port: scene JSON, frame capture, stats, MCP |
| 4 | Data views: 100,000-row list, 5,000-node graph, 1 MB Monaco file, chat stream |
| 5 | Agent tasks on Electron. Then the same tasks on a Qt arm with the same viewport process |
| 6 | Run on Windows and Linux. Fix or record failures |
| 7 | Report with raw numbers, then decide |

Pass or fail:

| # | Gate | Pass |
|---|---|---|
| 1 | Cold start to interactive shell, viewport excluded | Median of 20 at most 1.5 s Mac, 2.5 s Windows and Linux |
| 2 | Idle memory, all shell processes | At most 500 MB after 5 minutes |
| 3 | Viewport frame pacing with UI animating | Frame time p99 at most 20 ms at 60 Hz, on all hosts |
| 4 | Added input latency against a bare SDL window | At most 1 frame, by timestamp quad or camera |
| 5 | Crash isolation | `kill -9` of viewport leaves shell alive, reconnect within 2 s, no lost edits |
| 6 | Airspace | Dropdown over viewport works. Dock resize shows no gap over 1 frame |
| 7 | Large list | 100,000 rows, scroll p95 at most 16.7 ms |
| 8 | Node graph | 5,000 nodes, pan and zoom p95 at most 33 ms, canvas allowed |
| 9 | Headless CI | Full UI suite green 20 of 20 on Mac and Linux, no per-OS test branches |
| 10 | Agent loop | Fresh agent, no human help, completes at least 4 of 5 tasks, each under 15 minutes |
| 11 | Agent versus control | Electron beats the Qt arm by at least 30% on tasks done or on time |
| 12 | Agent sees viewport | Agent can read scene JSON and spot a planted visual bug from a capture |
| 13 | Licence | Dependency report lists no GPL item in shipped bits, on all hosts |

Agent tasks:

1. Add a typed field to the inspector, with undo.
2. Add a node type to the graph, wired to an engine command.
3. Add a virtualised asset list with filter.
4. Fix a planted layout bug from a failing test.
5. Add a viewport overlay toggle that crosses the process boundary.

Decision rule:

- Gates 3, 4, 5, 9, 10 and 11 are hard. Any hard failure with no fix inside the week moves the pick to Qt.
- If gate 11 fails alone, redo the scoring with measured results.
- Other misses go to a list with an owner, and do not kill the pick.

Do not add DXIL to the spike. Record Windows results as Vulkan.

## Sources

All read 2026-11-01. API pulls ran the same day. Lines group related sources by topic.

- https://github.com/Elanis/web-to-desktop-framework-comparison : CI startup, memory, size. | https://dev.to/gethopp/tauri-vs-electron-performance-bundle-size-and-the-real-trade-offs-1el4 : N=1 Mac memory and size. | https://tech-insider.org/tauri-vs-electron-2026/ : low-quality startup and memory figures.
- https://dev.to/arthurpro/zed-ide-is-10-and-the-electron-era-just-ended-4eak : Zed 120 fps goal, startup claim. | https://www.electronjs.org/docs/latest/api/shared-texture : experimental shared textures. | https://www.electronjs.org/docs/latest/api/structures/shared-texture-handle : handle types per OS.
- https://www.electronjs.org/docs/latest/tutorial/offscreen-rendering : native module need, 240 fps cap. | https://electronjs.org/blog/tech-talk-wayland : Wayland default and gaps, post of 2026-03-17. | https://github.com/IsmaelMartinez/teams-for-linux/issues/2508 : Electron 38 Wayland regressions.
- https://playwright.dev/docs/api/class-electron : experimental Electron support, v21+. | https://playwright.dev/docs/webview2 : Playwright on WebView2 over CDP. | https://raw.githubusercontent.com/microsoft/playwright-mcp/main/README.md : accessibility snapshots, CDP endpoint.
- https://playbooks.com/mcp/chromedevtools/chrome-devtools-mcp : Chrome DevTools MCP tools, via a directory. | https://github.com/mesomya/electron-driver : third-party Electron MCP over `_electron`. | https://raw.githubusercontent.com/microsoft/vscode/main/package.json : VS Code uses Playwright.
- https://tauri.app/develop/tests/webdriver : no WKWebView driver, WDIO service, CrabNebula. | https://v2.tauri.app/develop/debug/linux-graphics/ : WebKitGTK and NVIDIA problems. | https://docs.rs/crate/tauri-runtime-cef/3.0.0-alpha.5 : CEF runtime alpha line.
- https://github.com/tauri-apps/tauri/releases/tag/tauri-runtime-cef-v3.0.0-alpha.0 : first CEF runtime release. | https://docs.rs/crate/wry/latest/source/examples/wgpu.rs : GPU under child webview. | https://blackboard.sh/electrobun/docs/apis/browser/electrobun-wgpu-tag : native GPU child window limits.
- https://caniuse.com/webgpu : WebGPU support by browser. | https://docs.rs/crate/cef/latest/source/src/osr_texture_import/mod.rs : CEF texture import per OS. | https://github.com/obsproject/obs-browser/pull/453/files : OBS shared texture use.
- https://forum.vvvv.org/t/making-screen-reader-accessible-ui/22777 : VL.CEF exposes nothing to screen readers. | https://doc.qt.io/qt-6/qtmodules.html : Qt 6.12 module list. | https://doc.qt.io/qt-6/licensing.html : Qt LGPL and commercial terms.
- https://doc.qt.io/qt-6/qtquick-index.html : Qt Quick licence. | https://doc.qt.io/qt-6/qtquick3d-index.html : Qt Quick 3D is GPL or commercial. | https://doc.qt.io/qt-6/qquickrendercontrol.html : Qt Quick into app-owned textures.
- https://doc.qt.io/qt-6/ja/qquickrhiitem.html : QQuickRhiItem and GuiPrivate. | https://forum.pythonguis.com/t/pyqt6-licensing/1384 : Qt Charts reported as GPL. | https://www.qt.io/quality-assurance/squish-mcp : Squish MCP claims.
- https://github.com/TheQtCompanyRnD/squish-mcp : open sample archived. | https://glama.ai/mcp/servers/exbtrug5ng : qt-commander listing. | https://vfxplatform.com/ : Qt 6.8.x for CY2026 and CY2027.
- https://help.autodesk.com/cloudhelp/2025/ENU/Maya-DEVHELP/files/Whats-New-Whats-Changed/2025-Whats-New-in-API/Qt6Migration.html : Maya on Qt 6. | https://sidefx.com/forum/topic/99056/lofi : Houdini and Qt versions. | https://github.com/ocornut/imgui/issues/8022 : no screen reader support.
- https://raw.githubusercontent.com/ocornut/imgui/master/docs/FAQ.md : IME, DPI, multi-viewport. | https://github.com/ocornut/imgui_test_engine : test engine features. | https://github.com/ocornut/imgui_test_engine/blob/main/imgui_test_engine/LICENSE.txt : test engine licence.
- https://raw.githubusercontent.com/wolfpld/tracy/master/profiler/CMakeLists.txt : Tracy on ImGui. | https://slint.dev/pricing : Slint plans. | https://unpkg.com/slint-ui@1.17.1/LICENSE.md : royalty-free disclosure term.
- https://slint.dev/blog/slint-and-AI-MCP : Slint MCP, 2026-07-03. | https://cdn.jsdelivr.net/gh/slint-ui/slint@1.16.0/internal/backends/testing/README.md : MCP internals and pinning. | https://docs.rs/egui_kittest : AccessKit testing.
- https://github.com/cart/accesskit : AccessKit Orca limit. | https://raw.githubusercontent.com/rerun-io/rerun/main/Cargo.toml : egui and wgpu in Rerun. | https://raw.githubusercontent.com/zed-industries/zed/main/crates/gpui/README.md : GPUI pre-1.0.
- https://github.com/longbridge/gpui-component : GPUI components. | https://blog.warp.dev/how-warp-works/ : Warp's Rust and Metal UI. | https://avaloniaui.net/blog/avalonia-12 : Avalonia 12 claims, Wayland preview.
- https://docs.avaloniaui.net/docs/concepts/headless/ : headless tests and capture. | https://opencollective.com/stride3d/projects/editor-rewrite-avalonia : Stride moving from WPF. | https://startdebugging.net/2026/08/how-to-enable-multi-window-support-in-a-flutter-desktop-app/ : no public multi-window on stable.
- https://docs.flutter.dev/ai/mcp-server : Dart and Flutter MCP. | https://www.noesisengine.com/licensing.php : Noesis pricing. | https://ultralig.ht/pricing/ : Ultralight pricing.
- https://github.com/mikke89/RmlUi : RmlUi licence, backends, IME. | https://docs.godotengine.org/en/stable/about/faq.html : why Godot has its own toolkit. | https://docs.godotengine.org/en/stable/tutorials/editor/game_embedding.html : separate process, limits.
- https://godotengine.org/releases/4.5/ : macOS embedding, Wayland, partial screen reader. | https://docs.unity.com/en-us/engine/current/manual/uitoolkits/ui-system-compare : UI Toolkit recommended. | https://docs.unity3d.com/Packages/com.unity.multiplayer.playmode@2.0/manual/virtual-players/virtual-players-enable.html : Virtual Players.
- https://mp-docs.dl.it.unity3d.com/mppm/current/about/ : four-player limit, shared artifacts. | https://dev.epicgames.com/documentation/en-us/unreal-engine/slate-user-interface-programming-framework-for-unreal-engine : Slate framework. | https://bevy.org/news/bevys-sixth-birthday/ : Bevy editor plan.
- https://bevy.org/news/bevy-0-20/ : Feathers and BSN progress. | https://www.figma.com/blog/figma-rendering-powered-by-webgpu/ : C++ to Wasm renderer, WebGPU. | https://github.com/playcanvas/editor : browser editor, Playwright, MCP.
- https://raw.githubusercontent.com/4ian/GDevelop/master/newIDE/README.md : React and Electron. | https://raw.githubusercontent.com/defold/defold/dev/editor/project.clj : Clojure, cljfx, JavaFX. | https://raw.githubusercontent.com/baldurk/renderdoc/v1.x/docs/CONTRIBUTING/Dependencies.md : RenderDoc on Qt 5.
- https://raw.githubusercontent.com/o3de/o3de/development/Code/Editor/CMakeLists.txt : O3DE on Qt. | https://raw.githubusercontent.com/FyroxEngine/Fyrox/master/Cargo.toml : Fyrox own UI crate. | https://github.com/FlaxEngine/FlaxEngine : C++ and C# engine.
- https://wiki.libsdl.org/SDL3/CategoryGPU : SDL GPU formats and shadercross. | https://wiki.libsdl.org/SDL3/SDL_CreateWindowWithProperties : wrapping native windows. | https://raw.githubusercontent.com/libsdl-org/SDL/main/include/SDL3/SDL_gpu.h : shader formats, no external texture API.
- https://discourse.libsdl.org/t/sdl3-gpu-api-interoperability/55204 : shared handle question. | https://reactflow.dev/learn/advanced-use/performance : no node-count numbers. | https://www.1771technologies.com/blog/performance-benchmarks : DOM grid benchmark.
- https://github.com/tmcw/glide-data-grid : canvas grid claim. | https://github.blog/news-insights/octoverse/octoverse-a-new-developer-joins-github-every-second-as-ai-leads-typescript-to-1/ : TypeScript rise. | https://survey.stackoverflow.co/2025/technology/ : survey home for React usage.
- https://enstacked.com/stack-overflow-developer-survey-insights/ : React and Node percentages. | https://api.stackexchange.com/2.3/tags/reactjs;electron;qt;qml;tauri;flutter;imgui;avaloniaui;wxwidgets;swiftui;gtk;egui;slint/info?site=stackoverflow : question counts. | https://api.npmjs.org/downloads/point/last-week/react : npm counts, same path for other packages.
- https://docs.github.com/en/rest/search/search : repo topic counts and stars through `gh api`.
