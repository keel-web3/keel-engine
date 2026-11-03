# Weft and Warp as the editor's panels

Checked 2026-11-01 at the owner's request, from `/Users/ravonus/dev/weft`. Weft is the owner's work and is moving, so re-check before E0. Addendum to [ui-stack](ui-stack.md), which scored React before Weft was suggested.

## What they are

- **Weft:** a fine-grained reactive TSX framework built for how coding agents reason. Components run once, and mistakes are compile errors with a code and a fix. `weft check --json` reports them.
- **Warp:** Weft's default toolkit. `@weft/ui-core` holds its CSS and behaviour with no framework tie, and `@weft/warp` is a thin binding on it. A binding for another framework can sit beside it (`docs/PLAN.md` §6.1).
- **State:** version 0.0.0, private in `package.json`, MIT licence, status "planning" though packages are built.

## Answers

| Question | Answer | Source |
| --- | --- | --- |
| Can Weft do native desktop? | No. Its native target is iOS and Android | `docs/PLAN.md` §5b |
| So does desktop mean a web shell? | Yes. Electron is the pick, for the reasons in ui-stack | ui-stack |
| Is it cheaper for agents? | Not yet. See below | `evals/results/` |
| Does Warp cover an editor? | Not yet. 24 components, no docking, tree, virtual table, node graph or code editor in the binding | `packages/warp` |
| Does the look carry? | Yes, if used dense and quiet. The specimens are made to show off | specimens |

## Eval results

Six-ticket app runs, total tokens at the end. All frameworks passed every hidden test.

| Run | Weft | React | Solid |
| --- | ---: | ---: | ---: |
| Sonnet | 98,329 | 92,281 | 87,552 |
| Haiku | 210,236 | 148,208 | 172,922 |

Sources: `evals/results/v4-weft-sonnet`, `v4-sonnet`, `v4-solid-sonnet`, `v4-weft-haiku`, `v4q-haiku`, `v4-solid-haiku`. Each is one run, so read this as "no shown advantage", not "worse". Runs may not share one setup: Haiku's React figure comes from a separate `v4q` run.

## What the editor needs from Weft

Ordered by need. These are requests, and this session changes nothing in the Weft repo.

1. A denser stop: `compact` is 24, 32 and 40 px, and the editor wants about 22 px rows.
2. Dock layout with splits, tabs and saved layouts.
3. Tree with virtual rows, keyboard use and drag.
4. Virtual table for a million rows.
5. Node graph on a surface, from flat arrays.
6. Sweep off for rows and fields, kept on action buttons.
7. Code editor binding, likely Monaco or CodeMirror.
8. Delegated events across documents. Weft listens on the main document only, so panels in a floating window need `editor/shell/src/delegate.ts`.
9. A compiler binary for Windows and Linux. Those systems use a page built on Mac for now.

## Fallback

If Weft fails E0, React binds to `@weft/ui-core`. The look, tokens and CSS stay. The cost is a thin binding and loss of fine-grained updates, which the canvas surfaces cover for the heaviest panels.

## Customisation test: KEEL Studio on Warp

Run 2026-11-01 at the owner's request. The mockup loads stock `warp.css`, `warp-components.css` and `warp-sweep.js`, copied unchanged from `docs/design/warp`, and themes them with Studio's tokens read from `studio.onkeel.io`.

| What | Result |
| --- | --- |
| Frame buttons | Worked with stock code and data attributes. The hover phase ran correctly at 22 px high after setting `--warp-frame-corner`, `-weight` and `-stroke` |
| Fonts | Worked by overriding `--warp-font-*` |
| Neutrals | Warp derives them, so Studio's exact hexes need app tokens on top. Seed values get close, not exact |
| Accent | **Weak spot.** One seed can't give Studio's pair: deep `#4553e6` for fills and light `#8d9bff` for text. Warp's dark theme derives a light fill, so both colours had to be pinned |
| Warp overrides | Beat stock rules with no `!important`, as designed |
| Small type | Keel Text's punctuation nearly vanishes at 12 px. That's the font, not Warp. The mockup excludes punctuation from it with `unicode-range` |
| Hover colours | Studio turns buttons white on hover. The frame sweep replaced that, as the owner asked |

Request to Weft: a way to set separate fill and text accents from a theme.

## Requests from E0

Found building the test shell. See [E0 results](../E0-RESULTS.md).

1. Select's floating label off in rows.
2. A warning when style objects use camelCase keys. They're ignored with no error today.
3. A compiler binary for Windows and Linux.
