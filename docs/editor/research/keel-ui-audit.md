# KEEL UI audit

Commit `968be99` on `claude/editor-research-548138`. Written 2026-11-01.

**[private]** means not on `main`. That covers `compiler/`, `native/`, `docs/MODULE-TRIAL.md`, `tools/trial/`, the companion repo `keel-engine-private`, rictus, keel-space docs and the `sprint/engine-line` branch. `packages/ui` is on `main`.

**Numbers.** "Measured" means I ran it for this audit on the M4 Max, while other sessions kept the load at 5 to 19. Treat those as rough. Scripts lived in the scratchpad. Nothing in the repo changed but this file. "Recorded" means copied from a doc.

## Short answer
- `keel/ui` is a good game UI. It's small, fixed and well tested. A static frame costs almost nothing.
- It can't draw a desktop editor. It has no text field, no shaping, no accessibility tree and no scrolling panel. All text is 1-bit pixels on a whole-number scale.
- There's no plain path. Hand-written screens work, but the theme, fonts and frames still come from generators, and that code can't be left out.
- The C++ port [private] already has the right split: it reads a baked pack and never generates. TS should copy that split.
- Molten's `screen` is the right top level. It says what is shown, not where. But no renderer for it exists on any modern target. The repo holds only a stub.

## 1. `packages/ui` (TS)
### What it is
A retained tree drawn into one RGBA layer at the screen size divided by a whole scale (`packages/ui/src/ui.ts:1-5`). Only changed rectangles redraw. A presenter shows the layer on a 2D canvas or as one GL quad (`present.ts:1-14`).

Size: 8,081 lines across `src/`. About 2,686 are core (tree, layout, text, paint, frames). About 4,957 are generators, imports and game helpers.
### Structure and API
Files: `ui.ts` 782 and `node.ts` 224 (tree, input, focus), `layout.ts` 244, `text.ts` 224, `font.ts` 130, `paint.ts` 461, `frames.ts` 301, `silhouette.ts` 243, `bitmap.ts` 129. Generators: `theme.ts` 411, `generate.ts` 448, `genfont.ts` 456, `icons.ts` 324, `iconfamily.ts` 223, `cursors.ts` 125. Imports: `src/import/*` 941. Data: `doc.ts`, `schemas.ts`, `records.ts`. Pure game helpers: `flow`, `menu`, `store`, `toasts`, `table`, `chrome`, `gauges`, `prompts`, `driving`.

API: `createUi`, then `load`, `set`, `on`, `update`, `render`, `resize`, `setTheme`, `setFont`, `registerIcon`, `toast`, `modal`, `close`, `dispose` (`ui.ts:279-361`, `466-487`). Input: `pointerMove/Down/Up`, `wheel`, `key`, `pad`, `hitTest`, `overUi`, `setFocus` (`ui.ts:511-665`). Also `generateHud`, `generateMenu`, `generateLoading`, `generateTheme`, `generateFont`, `createCanvasPresenter`, `createGlPresenter`.
### What it covers
| Area | Has | Lacks |
| --- | --- | --- |
| Widgets | 23 types (`node.ts:10-13`): row, col, grid, panel, button, label, icon, bar, list, tabs, slider, toggle, spinner, toast, modal, tooltip, minimap, portrait, image, driving | Text field, tree, table as a widget, menu bar, split pane, dropdown, checkbox group, scroll panel |
| Layout | Anchors, flex rows and columns, grids, `fit`, `fill`, `%`, whole pixels (`layout.ts`) | Clipping of children, scrolling, wrap, partial layout |
| Text | Rich runs, greedy wrap at ASCII space, align, ellipsis, kerning, tabular digits (`text.ts`) | Shaping, bidi, fallback fonts, grapheme clusters, tabs, selection, caret |
| Fonts | Generated, TTF, WOFF 1, BMFont, grids. OTF and WOFF2 through the browser only | Anti-aliasing. Every font ends as 1-bit |
| Input | Pointer, 3 buttons, keys, gamepad, wheel on lists | Key modifiers beyond shift, text events, multi-touch, drag and drop |
| Focus | Tab, spatial arrows, gamepad, modal trap, hotkeys (`ui.ts:604-697`) | Focus scopes, roving focus in widgets |
| Accessibility | Contrast tested over 6,000 themes (README). Worst ink 5.50:1 | No tree, roles or names for screen readers. A search of `src` finds no such code |
| Scale | Whole numbers only (`ui.ts:310`). Safe areas | Fractional scale, per-monitor scale in a single tree |

`@keel-engine/react`'s `KeelButton` and `KeelPanel` are real DOM (`packages/react/src/index.mjs:26-27`). That is the only accessible route today.
### Themes and generation
- A theme is stored as a recipe: a seed, a culture and sparse pins. The record is 27 bytes (measured).
- Each decision has its own named stream, so a pin changes only what it pins.
- Palette, frames, type scale, spacing, icon style and motion all come from the recipe.
- `generateMenu` and friends return a plain `ScreenDoc`, so a generated screen is just data (`generate.ts`).

### Cheap vs expensive
| Action | Cost | Source |
| --- | --- | --- |
| Static frame, 92-node HUD | 0.2 to 0.4 µs | Recorded, `packages/ui/README.md:415-417` |
| Animated frame, same HUD | 0.15 to 0.56 ms | Recorded, same table |
| Full redraw | 0.8 to 3.0 ms | Recorded |
| First frame | 7 to 48 ms (fonts, icons, atlas) | Recorded |
| Text change, same size | Repaint only (`ui.ts:329-332`) | Read |
| Text change, new size, 1,000 labels | 1.56 ms | Measured |
| Same, 10,000 labels | 27.9 ms, a whole 60 Hz frame and more | Measured |
| List 100,000 rows, first draw | 104 ms | Measured |
| List 100,000 rows, scroll | 0.4 ms (it draws visible rows only, `paint.ts:312`) | Measured |
| List 100,000 rows, items change | 183 ms | Measured |

- Any layout change walks the whole tree (`ui.ts:363-394`).
- Each dirty rectangle walks the whole tree again (`ui.ts:423-430`).
- A list measures every row, uncached (`layout.ts:107-111`).
- The layer is CPU pixels. 1080p at ×1 is 8.3 MB. Full redraw grows with pixels.
- The atlas takes 4 MiB per Ui, even for a small menu (`atlas.ts:37`, `ui.ts` constructor).
### Bugs
| # | Bug | Where | State |
| --- | --- | --- | --- |
| 1 | `crisp` never returns on NaN or a short `cov`. The outer test is false for NaN and `undefined`, the inner test is too, so `k` never moves | `raster.ts:92-94` | Confirmed: both cases hung until killed |
| 2 | The WASM kernel [private] has the same loop. The glue checks length, not NaN, so NaN reaches it | `native/parts/src/ui.cpp:82-86`, `native/parts/glue/ui.mjs:27` | Read, not run |
| 3 | Click a lone button, press Tab, and no focus ring shows. `setFocus` returns early and never sets `n.focus` | `ui.ts:660` | Confirmed: `focusVisible` true, `n.focus` false |
| 4 | Plain strings are parsed as markup. `src/{client}/a.ts` loses `{client}` and tints the rest. File names would break | `text.ts:29-52` | Confirmed |
| 5 | `load` and `close` don't clear `keyDown`, so a key held across a screen change can click a removed node | `ui.ts:284`, `487`, `615-616` | Read, not run |
| 6 | The GL presenter leaves the framebuffer at null and the active texture at 0. The comment says it restores what it changes. `present` leaves its texture bound | `present.ts:110`, `121-141` | Read, not run |
| 7 | `gauges` and `driving` read text by UTF-16 unit, not code point | `gauges.ts:17`, `81`, `driving.ts:116`, `120` | Read |


## 2. The C++ port [private]
### What and where
`keel_ui` is in `keel-engine-private/native/rictus/ui`, 4,464 lines. It stays private only because `.kuip` was defined in rictus (`README.md:11` there). `ENGINE-CONVERSION-SPRINT.md:45` already says publish both formats. Moving code still needs the owner's approval file by file.

The check `tools/check-native-origin.mjs:19` refuses `.kuip` and `.kcat` in the public tree.
### Coverage vs TS
| Part | TS | C++ |
| --- | --- | --- |
| Tree, layout, text layout, painters, frames, silhouettes, input, focus, modals, toasts, tooltips | Yes | Yes, ported exactly |
| Widgets | 23 | 22, no `driving` (`node.hpp`) |
| Theme, font and icon generators | Yes | None, by design (`pack.hpp` header) |
| Font imports | Yes | None. Fonts come from the pack or by hand |
| Atlas | Yes | None. It draws from glyph bits directly |
| Screen codec (`UI_SCREEN`) | Yes | None. JSON only (`ui.hpp`, `load_json`) |
| Level icons, `chrome`, `gauges`, `table`, `prompts`, `cursors`, `flow`, `menu`, `store` | Yes | None |
| `rect_of`, `screen_rect_of`, typed setters | Partly | Yes |
### Vectors
- `native/rictus/vectors/ui.json` is 438,106 bytes, with 120 cases and 11 packs.
- The test compares each frame's redrawn rectangles, layer hash, node rectangles, focus and events, exactly (`native/tests/keel/ui/test_ui.cpp:1-5`).
- I didn't rerun it. `STATUS.md` reports the private half passing.
- Public shared vectors don't cover it (`docs/MODULE-TRIAL.md:195`).
### What renders it
- Not public `keel_gpu`. It has no UI or text path. It does have `update_texture`, which is enough for a presenter.
- Only the rictus renderer draws it. `ScreenHost::draw` calls `render()`, copies the whole layer, then `ui_layer` copies it again and uploads the whole texture every frame (`rictus/native/crucible/src/screens.cpp:156-162`, `keel-engine-private/native/rictus/gpu/src/renderer.cpp:512`, `609-619`). That throws away the dirty rectangles: 921,600 bytes, twice, at 640×360.
- A fragment shader fetches texels nearest. Alpha 0 is a hole (`gpu/shaders/layer.frag`).
- The app is one user: CRUCIBLE native. Its screens are JSON plus `ui.kuip`, with small adapt rules per shape and hand (`screens.hpp:1-4`).
- No WASM build of `keel_ui` was found.
### Text, atlas, input
- Text is the same as TS: UTF-8 to code points, greedy wrap, 1-bit glyphs. No shaping.
- No atlas: glyphs blit from bits into the layer.
### `.kuip`
Layout is in `rictus/targets/ui-pack.ts:13-48`. It holds theme values, dither screens, fonts, icon masks and two colour tables, then sha256.

| Pack | Raw | Brotli | Dither screens | Glyphs | Icons |
| --- | --- | --- | --- | --- | --- |
| `ui-10` | 46,487 | 4,951 | 32,768 B | 366 | 2 |
| `ui-8` | 92,753 | 20,663 | 32,768 B | 452 | 25 (about 40 KB) |

Measured. Dither screens are 64×64 floats, so a third to two thirds of a pack compresses to little. It would be smaller stored as bytes.
### `.kcat`
An asset catalogue bundle (`rictus/catalogue/include/keel/catalogue.hpp:1-11`): objects, names, tags, text, recipes. It isn't UI. Its only UI link is that its strings feed screens in the app. The public sha256 header names it.
### Public kernel
`native/parts/src/ui.cpp` [private] holds only `rasterize` and `crisp`. Recorded in `docs/MODULE-TRIAL.md:66`, `163-164`: JS is 188,864 bytes raw, 61,327 Brotli. Dual adds 8,619 Brotli. `rasterize` runs 3.51x faster, `crisp` 1.89x.

## 3. Game UI across targets [private]
### Molten
- `screen` holds `title`, `note`, `text`, `tabs`, `table`, `list`, `alert`, `button`, plus `var`, `let`, `action` (`compiler/src/parse_member.cpp:28-29`).
- It says what, not where. No position, size, font or colour exists.
- `draw` and `show` belong to kinds and states. They place world things and HUD meters. They are plain engine calls per row (`lower_cpp.cpp:1505-1536`).
- `target x { screen Dock whole ... }` replaces a screen for one target (`compiler/examples/dock.mol`). That cut is the main tool for small screens.
### Lowering by target
| Target | `screen` becomes | State |
| --- | --- | --- |
| Native C++ | Calls to 7 host functions in `stubs::ui`: title, note, line, alert, cell, button, row (`runtime_header.cpp:495-503`, `lower_cpp.cpp:1570-1610`) | Only host in the repo is a stub (`compiler/test/screen/shop.host.hpp:1`) |
| WASM | Same C++ calls when the world is built. `lower_wasm.cpp` itself exports only `fn` and `show` | No UI host found |
| TS, browser native | `host["ui.title"](...)` (`engine-line:compiler/src/lower_ts.cpp:1521`) | Not on this branch. No browser `ui.*` host found |
| 8-bit tiles | `rt_line`, `rt_text`, `rt_number` into the window layer (`lower_c.cpp:424-438`, `runtime_gbc.cpp:288-335`) | Works on an emulator |
| 16-bit, early 3D | The same `rt_*` calls in each runtime (`engine-line:compiler/src/runtime_early3d.cpp:30-31`, `368-408`) | Passed on emulators, as reported |
| iOS, Android | Not traced. A dock shot exists in `STATUS.md`, and I couldn't find what drew it | Not verified |

Limits I found:
- A screen's own `var`, `let` or `action` stop the lowering (`lower_cpp.cpp:1552`). So the base `dock.mol` screen fails `--target cpp` with MOL0601. Measured.
- `tabs` and the `back` flag are dropped with no error. `screen_lines` ends in `default: break` (`lower_cpp.cpp:1608`), and `back` is parsed at `parse_member.cpp:183` and never lowered. The compiler's own message says pieces are never dropped silently.
- Screen buttons pass a string action name and doubles. The host must route them.
### GBC and tiles
- A retro screen is text lines only (`lower_c.cpp:431`), at most 15 lines (`:435`), 19 columns (`runtime_gbc.cpp` `rt_text`).
- Only A to Z, 0 to 9 and blank exist. Lowercase and punctuation turn blank with no error (`runtime_gbc.cpp:318-321`).
- One line draws per frame, with at most 24 tile writes (`:362`). A full screen arrives over a few frames. This keeps a tick safe.
- A 360-byte shadow skips writes that change nothing (`:288`, `:295`).
- Meters: 8 window tiles, redrawn only when the lit count changes (`:410-422`).
- Input on a text screen is hand-written game rules. Nothing links a button to the pad.
### NES and other 8-bit machines
- These have no window layer. Each meter is four 8×16 sprites (`engine-line:compiler/src/runtime_tiles.cpp:662-664`).
- `hud: 8` in `recipes/targets/nes.json` takes those sprites out of the budget (`engine-line:compiler/src/class_tiles.cpp:449-450`).
- Screens write over the background and restore it a row per frame (`runtime_tiles.cpp:536-546`).
- `nes.json` says it isn't inside one frame yet.
### `keel_gbc_ui.c` [private]
35 dense lines that draw four fixed scenes pixel by pixel. They generate tiles on the cartridge. It names a game (`retro/keel_gbc_ui.c:11`) and has no link to Molten or `keel/ui`. It shows a neat trick but isn't a UI system. Bytes weren't measured.
### Other packages
- `packages/react`: an optional host. `themeTokens` turns a `keel/ui` theme into CSS variables (`src/design.ts:10-17`). `keel-react-catalog` and the theme tool expose the same data. It's the seed of a DOM route. It does not reproduce frames or fonts (`design.ts:8`).
- `packages/targets`: resolves an age against a device. No UI (`src/index.ts`).
- `packages/handheld`: a 3D console model. Its prints use canvas `fillText` at load (`src/prints.ts:50`, `60`). No link to `keel/ui`.
- `packages/tiles`: terrain tile atlases. Nothing for UI, despite the name.

## 4. A plain, cheap path
**There isn't a clean one.** What exists:
- A hand-written `ScreenDoc` works with no `generateMenu`.
- `generateTheme` is still required (`UiOptions.theme`). No fixed theme ships.
- Fonts default to generated. `fonts` can override them.
- `ui.ts:24-27` imports `generateFont`, `iconBitmap` and frames directly. Tree shaking can't remove them.
- `createUi` alone bundles to 111,915 bytes, 39,075 Brotli. Measured with esbuild.
- With presenters and generators: 135,200, 46,414 Brotli. The full package: 245,518, 82,748 Brotli.
- `createFlow`, `createMenu`, `createToasts`, `createStore` are pure models with no drawing. Those are truly standard. They sit apart from the node tree.
### One menu on each path
A title and four buttons. Measured, at 1080p layer ×3, then ×1. "Hand" has no panel or backdrop, so it does less painting than "generated". The C++ uses a different theme, so pixels don't match.

| Path | Code | Screen data | Theme data | Runtime memory | First frame | Hover | Full redraw |
| --- | --- | --- | --- | --- | --- | --- | --- |
| TS generated | 135 KB, 46 KB br | 963 JSON, 305 codec | 27 B | 0.9 or 8.3 MB layer + 4.2 MB atlas | 7 to 11 ms | 0.03 ms | 0.6, 4.2 ms |
| TS hand doc | 112 KB, 39 KB br | 563 JSON, 177 codec | 27 B | Same | 2 to 3.5 ms | 0.01 ms | 0.05, 0.16 ms |
| C++ pack [private] | 376 KB bench binary, stripped. 215 KB of objects at `-Os` | 563 JSON | 46 to 93 KB pack (5 to 21 KB br) | 0.9 or 8.3 MB layer | 0.1 ms, plus 1.4 to 1.9 ms to load the pack | 0.003 ms | 0.02, 0.10 ms |
| GBC Molten [private] | 94 B over a 4,915-byte runtime | In code | None | 411 B WRAM | About 5 frames, one line each | No cursor | n/a |
| DOM with React | Not measured | | | | | | |
| NES, 16-bit, phones, browser native | Not measured. NES whole game is 21,783 B, 1,726 B WRAM | | | | | | |

Static frames are near zero on every path: 0.02 to 0.2 µs in TS, under 0.01 µs in C++.


## 5. Could the editor be drawn with this?
**Not today.** It would suit a small tool panel, a theme preview, or in-game debug. It can't be the editor's main surface.

| Need | TS `keel/ui` | C++ `keel_ui` [private] | Size to add | Note |
| --- | --- | --- | --- | --- |
| Text editing | None. No field, caret, selection, undo | None | L | Code panes alone are a large product |
| IME | None | None. No text events in engine, private code or CRUCIBLE | M to L | DOM gives it free |
| Shaping | None. One glyph per code point | None | L | HarfBuzz or similar |
| RTL, bidi | None. Always left to right | None | L | Layout mirroring as well |
| CJK | Fallback `?` (`font.ts:85`). Wrap only at ASCII space (`text.ts:111`). 1-bit is poor for CJK | Same | L | Atlas clears whole page when full (`atlas.ts:67`), so big sets thrash |
| Latin accents | Generated fonts have 113 glyphs. `é` is missing. Measured | Pack dependent | S to M | Imported fonts help |
| Accessibility tree | None | None | L | AccessKit looks like the fit, from memory |
| DPI | Whole scale only | Same | L | 1-bit layer can't do 125% or 150% cleanly |
| Multi-window | One layer per Ui. Ids and focus are per Ui. Could run one per window | Same | M | No window code. Public branch has only a test SDL setup. Phones make one window (`engine-line:native/platform/*`) |
| Virtual lists | `list` draws visible rows, but measures all rows and holds one string array. No tree or table | Same | M | |
| Scroll panels | None. `wheel` works on `list` only (`ui.ts:595-600`). No child clipping | Same | M | |
| Docking, splits, tabs drag | None | None | M | |
| Clipboard | None | None | S | SDL has it, not wired |
| Drag and drop | Slider and minimap only | Same | M | External file drop not wired |
| Native menus | None | None | M, per OS | I recall SDL has no menu bar API. Not checked |
| Context menus, dropdowns, popups | None | None | S to M | `modal` is the only overlay trap |
| Modifiers, shortcuts | Hotkey is a single key. Only `shift` is passed (`ui.ts:604`) | Same | S | |
| Scale of content | 10,000 labels costs 28 ms to lay out | Better by a factor, not by design | M | Partial layout needed |
| Translucency, shadows, soft edges | Dither only. Pixels are on or off (`present.ts:65`) | Same | L | A style choice for games, a limit for an editor |
| Text as plain data | Braces are markup (bug 4) | Same (`text.hpp`) | S | |
| Runs on all editor hosts | TS yes | Needs a public presenter | S | |

SDL 3.4 is the pinned dependency (`native/cmake/sdl3.cmake`). From memory, it has text input, clipboard, drops, display scale, popups and file dialogs. I didn't check them against 3.4 here, and none is used.

## 6. Verdict
### What works
Seeded themes (27 bytes, deterministic, tested). Retained tree and dirty rectangles. `ScreenDoc` as plain data agents can write. Exact TS and C++ match through vectors. The pack split in C++. Molten `screen` as intent, and `whole` cuts per target. Retro discipline: bounded writes per frame, budgets that count HUD sprites.
### What's weak
No plain path, since generators are welded in. The best design, the pack, is private. Molten screens reach no real renderer on modern targets. Three UI paths share no model: `ScreenDoc`, `stubs::ui` calls and `rt_*`. Silent drops: `tabs`, `back`, retro lowercase. Editor text is missing outright. C++ layer upload ignores dirty rectangles.
### Changes, ranked
| # | Change | Size | Why first |
| --- | --- | --- | --- |
| 1 | Decide: editor shell uses DOM (web and a webview), with the engine in a canvas. Keep `keel/ui` for in-game UI and in-viewport overlays | Decision | Avoids building a text stack first. The DOM gives IME, shaping, bidi, accessibility, clipboard and DPI |
| 2 | Fix bugs 1 to 7, and the NaN guard in the kernel | S | Cheap and known |
| 3 | Make silent drops into errors: `tabs`, `back`, retro characters | S | Compiler's own rule |
| 4 | Upload dirty rectangles in `ScreenHost`, add a small public `keel_gpu` presenter | S | Gets the design's own saving |
| 5 | Add a `Skin` interface and split generators out of `ui.ts` | M | Unlocks the plain path |
| 6 | Publish `.kuip` and `keel_ui`, with owner approval | M | Already decided in the sprint doc |
| 7 | Add a plain skin: one baked font, fixed palette, plain frames | S, after 5 | A real default |
| 8 | Lower Molten `screen` to a `ScreenDoc` plus bindings | M | One model |
| 9 | Add `field` with caret and selection for ASCII-style game input | M | Name entry, search |
| 10 | Add scroll panels, child clipping, a virtual list and table | M | Needed by games too |
| 11 | Add partial layout | M | Only when a real screen needs it |
| 12 | Tile presenter driven by the same doc, with cursor and pad focus | M | Retro gets real menus |
| 13 | Second text path: shaped, anti-aliased glyphs, fractional scale | L | Only if a native editor is chosen |
| 14 | Accessibility tree for native games and tools | L | Consoles and stores may ask for it |
### One model: cheap standard UI and generative UI
Rule: **a screen says what. A skin says how it looks. A presenter says how it reaches the machine.** Generation is one way to fill a skin, never a requirement.

**Layer 1, the declaration.** Molten `screen`, in the same words on every target.

```molten
screen Menu when game.menu {
  title "KEEL"
  list items {
    each item in menu_items key item.id
    button item.name = game.pick(item.id)
  }
  slider "Volume" = game.volume
  field "Name" = game.name
  meter game.hp of game.hp_top tone good
  button "Quit" = game.quit back
}
```

Only `slider`, `field`, `meter`, `tone` and `each` over a menu list are new or extended. Optional hints may follow: `group`, `row`, `size small`, `anchor`, `priority`. No pixels. A target cut stays the escape hatch.

**Layer 2, the data.** The compiler writes a `ScreenDoc` and a binding table. The doc is the static tree. Bindings say which node shows which field and which action a node fires. Today's `UI_SCREEN` is the base, extended with the new widget types inside its 64-code room. An agent or a generator can write the same doc by hand, so `generateMenu` stays valid. Nodes keep ids, so vectors and tools see one tree.

**Layer 3, the skin.** One interface in TS and C++, the shape `pack.hpp` already has:

```
Skin { palette, spacing, type sizes, font(role), frame(kind, state), icon(name, size), motion }
```

| Skin | Filled by | Ships |
| --- | --- | --- |
| `plain` | Hand-made, checked into the engine | One small pack. No generator code |
| `seed 7 culture industrial` | Generators at build | A baked pack. No generator code |
| Same, live | Generators at run time, where a target's `generate: live` allows | The theme recipe, 27 B, plus generators |
| Art | Artist files, through the importers | A baked pack |
| Retro | A skin baked to tiles: font tiles, 9-slice tiles, meter cells | ROM data |

So "standard" and "generated" differ only in what fills the skin. The `generate` field in target profiles already says when.

**Layer 4, the presenter.** Picked by target profile.

| Presenter | Targets | Layout | Text |
| --- | --- | --- | --- |
| Pixel layer | Games on TS, WASM, native, phones | Shared `arrange` | Pixel fonts |
| DOM | Browser native, React, the editor | CSS from the doc | Browser text |
| Vector, later | Native tools | Shared `arrange`, fractional | Shaped text |
| Tiles | 8-bit and 16-bit | Fixed grid rules at build | Tile font, one line a frame |
| Sprites | NES-style HUD meters | Budgets from the profile | None |
| Early 3D | N64, PS1, DS, Saturn | Fixed rules | Existing `rt_*` text |

Fit rules: `molten fit` checks each screen against the target. Too many lines or columns gives an error that names a `whole` cut. Unsupported characters are an error too.

Events are shared: a presenter reports `action id` and `value`. Pointer, touch, pad and keys all go through focus rules from `ui.ts`. Retro uses pad focus only.

Test: one `.mol` screen, built for pixel layer, DOM and tiles, must give the same node ids, focus order and actions. Vectors compare those per target. Pixels compare only inside a presenter, as they do now.


## What I couldn't verify
- What drew the dock screen on iOS and Android. I found no `stubs::ui` host outside the test stub.
- Whether `.kuip` vectors pass today. Not rerun.
- Bugs 2, 5 and 6 are from reading, not from a run.
- Phone, browser and console costs for a menu. All my numbers are Node or native on the M4 Max, under load.
- GPU upload time. My C++ bench stops at the CPU layer.
- NES menu bytes. My small test program didn't build there, so I have the whole game only.
- `keel_gbc_ui.c` size.
- The design's sizes and syntax are proposals. Nothing was built.
- Facts about SDL, AccessKit and HarfBuzz are from memory, not checked for this audit.
