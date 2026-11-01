# Editor models: what to take and what to avoid
Research for the KEEL editor. Read on 2026-11-01. Codes like [U1] point to the Sources list at the end.

The owner's wish: like Unity and Unreal, but refined so users can see what their agents are doing. More Unreal, with drag flows, clicks and views. Mostly click UI, because most people won't code, with a way to break into the code. Quality must be A++++.
## Findings first
1. No tool studied joins a real engine editor to a legible agent. Game engines bolt a chat panel on. Code tools show text diffs. KEEL can own the gap by showing agent work on the world itself.
2. Every agent tool has a hole in its undo. Claude Code doesn't restore most subagent edits or Bash-only files [A1]. Cursor's forum has reports of lost work [C5]. KEEL can close this: send every edit from every actor through one log.
3. The override model is the core of the editor. Unity's rules have hidden exceptions and context traps [U2][U11]. Godot's editable children desyncs [G6]. Figma's is the cleanest because it refuses structure edits [F2].
4. Waiting is the top complaint about the big engines [U5][E10]. Unreal's UI can stop responding during shader compiles [E10]. Blender's rule fits: never block [B1].
5. The best inspection comes from live node tools. Houdini, TouchDesigner and Blender show state on the node itself [H1][T1][T2][B5].
6. Molten already names much of an inspection surface: `see`, `diff`, `why`, `impact`, `explain`, `fit`, `replay`, `parts` [K3]. The editor should be built on these. Check each one's real output first.
## Evidence limits
Search ran out at its limit, so some gaps stayed open. A follow-up message can continue them. Blender's manual and developer pages refused direct reads. Those claims rest on search excerpts of the official pages. Each source is marked R (page read) or X (search excerpt only). X claims need a recheck before they become law. Weak or thin: Rosebud, Coplay, Moonlake, and Linear's sync internals. Those come mostly from secondary or vendor text. Not evidenced this pass: Unity UI Toolkit and docking, Unreal Details panel and Outliner, Blender areas and asset browser, seed browsing tools, editor typography studies, node-graph comprehension research. Statements on these are marked "design call". Forum reports are user claims. They show pain, not frequency. `docs/MOLTEN.md` lives in keel-space and was not read. The KEEL mapping rests on the compiler source here.

# Per tool
## Unity 6
- **Great:** Overrides are visible in place: bold label, blue line, plus and minus badges [U2]. Apply and Revert work at every scale: all, selected, one [U2]. Variants store only differences, and a variant can base another variant [U1]. Build Profiles are saved assets, so they can go in version control [U9]. Search finds items, edits many properties and runs menu commands [U8]. Shader Graph has a Heatmap colour mode for estimated node cost. Unity calls it a starting point, not a measurement [U10]. Unity AI has Ask, Plan and Agent modes, with an autonomy setting from read-only to full [U14].
- **Hurts:** Play mode edits are thrown away on exit [U6]. Domain reload wait: forum reports run from 15 seconds to a reported 406 seconds [U5]. Turning reload off trades accuracy for speed, and statics leak between runs [U3]. MethodReload (2026-10-22) helps, but only tagged method bodies change, with a C# subset [U4]. Overrides depend on the edit context, and the Hierarchy may not show which context applies [U11]. Position and rotation are silently not overrides [U2]. That exception must be learned. Variant data loss has happened. One regression ignored nested overrides on import [U12]. Undo must be registered by each tool [U7]. A tool that forgets breaks undo. Visual Scripting: users report graph windows that slow the editor and little progress since Bolt [U13].
## Unreal 5
- **Great:** Drag a wire into empty space and a filtered list of compatible nodes appears [E3]. This is the drag flow the owner wants. C wraps a selection in a comment. Double-click on a wire adds a reroute [E12]. Breakpoints, pin watches and an execution trace work in play [E2]. Older docs show pulsing wires [E2]. Current behaviour not confirmed. Multi-User has presence avatars, lasers, teleport, and undo limited to your own actions [E5]. Multi-User edits sit in a virtual layer until persisted [E5]. Niagara stacks modules, and a double-click drops into a graph [E6]. That is a stack that opens into nodes. One File Per Actor saves actors separately, not in one level file [E8]. Good for merges. PCG reached production-ready in 5.7, with its own editor mode [E7]. Its debug view gained a filterable object tree in 5.6 [E7]. Motion Design's Animators are parameter-driven and need no keyframes [E9].
- **Hurts:** Blueprints are binary, so a conflict usually means choosing one file and losing the other [E4]. Live Coding handles small edits. Big structural edits behave unpredictably without reinstancing and usually crash [E1]. Shader compiles can freeze the UI [E10]. Users report material applies hanging about 60 seconds [E10]. Spaghetti is managed by convention and plugins, not by the tool [E11]. A third-party market exists for wire layout [E11]. Verse and Scene Graph are code-centred. Forum users ask for visual scripting because many creators aren't engineers [E13]. No official plan found.
## Godot 4
- **Great:** During play, a Remote tab beside Local lets you inspect and change running nodes [G1]. Two toggles replicate scene and script edits into the running game [G1]. One-click deploy shows platform icons in the editor once a preset is marked Runnable [G3]. Web deploy needs no device. It starts a local server and opens the browser [G3]. Signals connect from a tab beside the Inspector, and the callback is written for you [G5]. A margin icon on the script shows the connection, tying code back to the editor [G5]. Each scene has its own undo history, plus a global one [G4]. The editor uses the engine's own UI, and game code can run in it as a tool [G2].
- **Hurts:** Editable children cuts an instance off from later source changes, per forum reports [G6]. Proposal 3248 on this had 115 upvotes and is about four years old, per a forum post [G6]. Undo history scope is guessed from the first operation and can be wrong [G4]. 3D has fewer built-in tools than 2D [G2].
## Blender
- **Great:** Three written rules: non-overlapping, non-blocking, non-modal [B1]. Select then operate, with no tool mode to set first [B1]. Adjust Last Operation lets you tune an action after it ran [B2]. The modifier stack is non-destructive and order matters. Apply makes it permanent [B3]. Shift-Ctrl-click sends any node to the viewer [B4]. Spreadsheet shows Evaluated or Original data, with row filters [B6]. Inspection includes socket hover values, node warnings and node timings [B5]. Warnings can be set to rise, or not rise, out of a node group [B5]. That hides noise inside assets.
- **Hurts:** Socket values log only for nodes wired to the output [B5]. Node timings are approximate [B5]. Applying a lower modifier ignores stack order, with surprising results [B3]. A new change truncates undo history at that point [B2]. Branches are lost. Repeat History clears after undo, as a known limit in a 2022 report [B7]. The keymap fight of 2.8 ran for years in the forums [B8]. Shortcut identity is expensive to change later.
## Figma
- **Great:** Multiplayer is last-writer-wins per property, ordered by a server [F1]. No clever merging. Editing different properties can't conflict [F1]. Undo rule: undo a lot, copy, redo to the present, and the document must not change [F1]. Overrides are limited to look and content, and the structure stays intact [F2]. Reset works for one property or all. The menu lists only what's overridden [F2]. Push a change from an instance to the main component, in the same file [F2]. Dev Mode compare has side by side, overlay with slider, layer labels (Edited, Added, Deleted), property values and code diff [F3]. It can also compare a detached or overridden instance with its base [F4].
- **Hurts:** Layer order and positions can't be overridden, so users must detach or edit the main [F2]. Detaching loses the link. Override survival on swap depends on matching layer names [F2]. Rename breaks it. Make Designs was pulled after output looked like Apple's weather app [F5].
## Houdini
- **Great:** The display flag moves anywhere, so you can view any stage [H2]. Bypass passes input through, for testing a node's effect [H2]. Lock freezes and caches a slow node [H2]. Badges show error, warning, needs-to-cook, locked and unlocked asset, and time dependent [H1]. Each badge can be hidden, normal or large [H1]. Node info opens on a held middle mouse. It lists attributes and can diff them against the input [H3]. Diff colours: new green, deleted pink, metadata purple, value yellow [H3]. Digital assets promote inner parameters to one outer interface [H4]. A locked asset is synced. Unlocking allows editing. Match Current Definition discards local changes [H4]. Versioned names let old nodes keep working [H4].
- **Hurts:** Attribute diff can be slow on large geometry [H3]. Asset upgrades reach other users only if a studio builds that system [H4]. Unlocked instances drift. SideFX advises against auto-unlocked instances in production [H4].
## TouchDesigner
- **Great:** Cooking is pull-based. A node cooks only with a request and a reason [T1]. Dirty is separate from cooked [T1]. Animated dashed wires show the upstream node is cooking [T1]. Node viewers can go active and interactive on the node [T2]. Middle-click shows last cook time and cook count. A rising count means it's live [T1]. Probe draws 10 time slices per node. Colour and size encode milliseconds [T3]. Performance Monitor lists every cook in a frame and can trigger on slow frames [T4].
- **Hurts:** A viewer sends cook requests, so looking costs time. Turning viewers off is a known speedup [T4]. Probe itself costs time, sometimes a few milliseconds [T4].
## Linear
- **Great:** Speed is designed in: local data, instant local update, background sync [L3]. Details are from secondary write-ups. Theme went from 98 variables to 3: base, accent, contrast [L1]. LCH keeps same-lightness colours looking equally light [L1]. The contrast variable gives high-contrast themes for accessibility [L1]. "Simple first, then powerful" [L2]. Redesign was stress-tested by view type, tested from condensed to spacious, and flagged during rollout [L1].
- **Hurts:** Sync conflict handling is the hard part, per a reverse-engineering write-up [L3]. Its rigid workflow rule suits a tracker. A creative tool needs more freedom.
## Cursor
- **Great:** Plan Mode makes a markdown plan you can edit before one click to build [C2]. Its advice: if output misses, revert, tighten the plan and rerun, rather than patch mid-run [C2]. Checkpoints appear in the chat timeline. Click to preview, then restore [C1]. The Agents Window runs many agents at once, across local, worktree and cloud [C3]. `/best-of-n` runs one task on several models and compares outcomes [C4]. Design Mode selects UI elements in the browser and sends them to the agent [C3].
- **Hurts:** Reports of edits applied without review, and of diffs missing [C5]. Reports of a restored checkpoint rolling back chat but not files [C5]. Reports of agents or the IDE discarding uncommitted work [C5]. A reported `/best-of-n` fallback to a single agent [C4]. Staff advise committing to git before each task, so the safety net isn't trusted alone [C5].
## Claude Code
- **Great:** Rewind offers code, conversation or both [A1]. Fine control in a small menu. Plan mode reads and proposes before touching files [A3]. Rules run deny, ask, allow, and each tool type has a stated approval rule [A2]. Subagents have isolated context, and background ones name themselves when asking approval [A4]. A panel lists running subagents, and transcripts stay open [A4].
- **Hurts:** Rewind misses files changed only by Bash, and most subagent edits [A1]. It keeps 100 checkpoints per session, with snapshots deleted after about 30 days by default [A1]. Terminal text can't show a world.
## Replit Agent
- **Great:** A checkpoint captures files, conversation, environment, agent memory and database [R1]. Each shows a description, timestamp, scope and billing [R1]. Cost per step is a trust feature. Rollback warns first, and database restore is opt-in [R1]. Each completed plan task makes a checkpoint [R2]. App Testing drives a real browser with visual feedback [R3].
- **Hurts:** New changes after a rollback branch history, and the rolled-off future becomes an alternate branch [R1].
## v0
- **Great:** Design Mode gives direct edits for copy, padding and delete, with no prompt [V1]. It proves small edits shouldn't need the model.
- **Hurts:** A user reports Apply now routes through chat and costs credits [V2]. Vercel's blog says edits don't burn credits [V3]. Current rule unclear. Announced for Tailwind and shadcn/ui only [V1]. Editing narrows to what the tool understands.
## AI game editors
- **Rosebud.** Chat writes browser game code, and a beginner guide runs prompt, publish, play [M1]. Templates start users off [M1]. Evidence is mostly vendor text. Independent reviews are thin. Don't rely on it.
- **Unity AI, Bezi, Coplay.** Unity AI's autonomy ladder and AI-generated asset metadata are worth taking [U14]. Unity's MCP server lets outside agents read scene state and trigger editor actions [U14]. Still open beta. Unity warns features may change [U14]. Bezi applies by default, then you keep or undo [M2]. Coplay shows reasoning steps and raw action results [M3]. Approval flow not confirmed. Vendor claim.
- **Ludus.** Every change that touches a project is staged for approval first [M4]. Prompts have a countdown, and rules can auto-approve [M4]. The docs read don't say what staged changes look like [M4]. A countdown pushes a rushed choice. Avoid it for anything that matters. What expiry does wasn't stated. Reviews are mixed, and credit cost is a complaint [M5].
- **Moonlake.** Open beta for its world-modeling agent in February 2026 [M6]. Coverage says it coordinates several specialised models [M6]. A competitor says Moonlake now focuses on robotics simulation [M7]. Unverified. Speed claims are company claims. Treat as market signal only.
## Inspectors
- **Rerun.** Layout: blueprint tree left, views centre, selection right, time bottom [I1]. Views are data. They can be set from code and saved [I2]. Latest-at queries show the newest value of each component at the cursor [I3]. Visible ranges can be relative to the cursor, so a window follows playback [I2]. 0.38 added an end-of-timeline button to follow live data [I2].
- **Tracy.** Frame graph above a timeline of zones, locks and plots [I4]. Find Zone and Statistics summarise by zone, limited to a time range [I4]. Compare diffs two runs, with statistics such as coefficient of variation [I4]. v0.14.0 added an MCP server, so assistants can load and compare captures [I4].
- **RenderDoc.** Each event has an ID, and default view shows only actions [I5]. Bookmarks jump on Ctrl-1 to Ctrl-0 [I5]. Pipeline state shows state after the selected action [I6]. Relevance filter shows only slots shaders use [I6]. Empty bindings turn red, which can reveal an unbound read [I6].
- **Chrome DevTools Performance.** Tracks can be reordered and hidden. Overview holds CPU and network [I7]. Hover on the overview shows the screen at that moment [I7]. Zoom makes nested breadcrumbs [I7]. Insights lists issues and collapses what passed [I7].
- **Replay.io.** Debug data is computed at replay time, not at record time [I8]. That allows print statements added after the fact [I8]. Most compute is deterministic, so recording stays cheap, per Replay [I8]. Molten's stated identity is "same seed, same ship, to the bit" [K4], and it has `replay`. KEEL may be able to do this. Prove it first.

# Cross-cutting patterns
## Take
| Topic | Take | From |
|---|---|---|
| Layout | Non-overlapping panes, named layouts stored as data that agents can set | Blender, Rerun [B1][I1][I2] |
| Scene view | Edit and running views side by side, with Local and Remote | Godot [G1] |
| Hierarchy | State badges on rows, not only in panels | Houdini, Unity [H1][U2] |
| Inspector | Provenance on each field, reset per field | Unity, Figma [U2][F2] |
| Node graphs | Drag to empty space for a filtered menu. View any node by a key. Live previews on nodes, drawn only when visible | Unreal, Houdini, Blender, TouchDesigner [E3][H2][B4][T2] |
| Node graphs | Stack first, open into a graph. Auto layout, ELK if nesting matters | Niagara, React Flow, CALM [E6][X1][X2] |
| Data flow | Dashed motion only on what is cooking now | TouchDesigner [T1] |
| Cook state | Separate dirty, cooking, cached, locked, error | Houdini, TouchDesigner [H1][T1] |
| Cost | Cost as a colour mode, labelled an estimate | Shader Graph, Probe [U10][T3] |
| Undo | Your undo touches only your actions. Adjust after the action. Redoing to the present changes nothing | Multi-User, Figma, Blender [E5][F1][B2] |
| Play | Edit the running game, then choose what to keep | Godot [G1] |
| Hot reload | Small edits instantly, refuse big ones with a reason | Live Coding, MethodReload [E1][U4] |
| Device | Icons appear when a target is ready, one click to run | Godot [G3] |
| Build | Targets are files in version control | Unity [U9] |
| Search, assets | One palette for commands, assets, nodes, docs. Results drag straight into a field | Unity, VS Code [U8][X3] |
| Overrides, assets | Show only what differs, compare with base. Promote inner parameters to one simple panel | Figma, Unity, Houdini [F4][U2][H4] |
| Data | Evaluated and Original toggle, with filters | Blender [B6] |
| Time | One cursor drives every view | Rerun [I2][I3] |
| Compare | Before and after on real runs | Tracy, Figma [I4][F3] |
| Agent | Editable plan document. Autonomy ladder with named steps. Rules for trusted actions | Cursor, Unity AI, Claude Code, Ludus [C2][U14][A2][M4] |
| Agent | Checkpoint per plan step, with cost | Replit [R1][R2] |
| Agent | Select in the view to attach context | Cursor, v0 [C3][V1] |
| Non-coders | If-then logic in plain words. Prompt, generate, inspect, playtest, refine | GDevelop, Roblox write-up [X4][X5] |
| Theme | Few inputs, perceptual colour | Linear [L1] |
## Avoid
| Trap | Why | From |
|---|---|---|
| Binary graph files | Conflicts force one side to be lost | Blueprints [E4] |
| Long blocking compiles and whole-world reloads | UI stops and waits grow with project size | Unreal, Unity [E10][U3][U5] |
| Silent loss of play edits | Users learn this the hard way | Unity [U6] |
| Hidden override exceptions and context-dependent meaning | Users can't see the rule or the level | Unity [U2][U11] |
| One-way detach | Link to source is lost | Figma, Godot [F2][G6] |
| Matching overrides by display name | A rename breaks them | Figma [F2] |
| Undo as each tool's duty, guessed scope, truncated history | One forgetful tool, a wrong guess or a new edit loses trust or work | Unity, Godot, Blender [U7][G4][B2] |
| Checkpoints with holes | Users trust them, then lose work | Claude Code, Cursor [A1][C5] |
| Approval on every step, countdowns on approval | Users click without reading, and pressure replaces judgement | Practitioner posts, Ludus [X6][M4] |
| Text-only diffs and chat as the only view of work | Non-coders can't read them, and scroll isn't a state view | Design call |
| Paying for small edits | Credits on a padding tweak angered users | v0 [V2] |
| Output that copies others | Trust loss, feature pulled | Figma [F5] |
| Previews with no budget | Viewers cost cook time | TouchDesigner [T4] |
| Fake precision | Timings and cost are estimates | Blender, Unity [B5][U10] |
| Copy-paste tutorials | Users learn nothing | Roblox forum [X5] |
| Two scripting tiers with no bridge | Creators get stranded at the wall | UEFN [E13] |

# KEEL mapping: prefab, variant, override
This is the critical model. It needs a language decision before UI work.

What the repo says today:
- `from` is reserved. The parser fails with MOL0601, "not lowered yet". Its two reserved meanings are starting from a recipe and swapping a part in [K1].
- `fix` exists. It sits inside a `target` block and reads `fix path options` or `fix path = value` [K1][K4].
- Applying a target runs on the syntax tree before checking [K2]. So a fix is checked as what it becomes.
- `check` plays each target through to judge fixes [K1].
- Recipe targets inherit from nothing [K5]. A change there reaches one target.
- In the builder, pinned choices win and every unpinned choice comes from the seed [K6].
So `fix` today is a per-target override, not a per-instance one. It differs from Unity. The UI must not call it a prefab override until the owner decides.

| Other tools | KEEL | UI meaning |
|---|---|---|
| Prefab asset, main component, HDA | Recipe | Library item with a generated preview |
| Variant, inherited scene | `from` a recipe (not lowered) | "New from this" keeps a live link |
| Instance override | Open. `fix` inside a target today | Field marked as changed here, reset per field |
| Platform override | `fix` in a `target` block | Field marked with the target's name |
| Swap nested prefab | Part `from` (not lowered) | Swap menu on a part row |
| Seed-driven value | Unpinned choice | Dice mark, with a re-roll |
| Pinned value | Pin | Pin mark. Survives re-roll |
| Unused override | Fix whose path no longer exists | Orphan list. Never drop silently |
| Apply to base | Move a `fix` into the recipe | Explicit action with a preview of what else changes |
| Unpack, detach | Copy the recipe | Allowed, with a warning. Prefer never needing it |

Field states, shown the same way everywhere:

| State | Mark | Meaning |
|---|---|---|
| Inherited | Plain text | Comes from the base |
| Seeded | Dice | Drawn from the seed |
| Pinned | Pin | Held across seeds |
| Fixed here | Bar and bold | Differs here |
| Fixed for target | Bar and target icon | Differs on one target |
| Orphan | Warning | Its target is gone |

Model rules:
- Point fixes at stable paths or IDs, never display names. Figma's name match shows the risk [F2].
- No hidden exceptions. If position isn't a fix, the UI must say so [U2].
- One screen shows every fix on a thing, grouped by target, with the chain: base, then this one, then target.
- Show which target a change will write to before it is written [U11].
- Warn about the blast radius of a base edit, using `impact` if it fits [K3].
Questions for the owner:
1. Is `from` single base only? Chains are powerful but Unity's context trap comes from chains [U11].
2. May a variant change structure? Figma says no, Unity says yes [F2][U2].
3. Is there a per-instance override at all, or only recipes, seeds and targets? The smallest model may be the best.
4. Does a pin live in the language, the builder, or both?

# Agent UX proposal
Design call, built from the evidence above.
- **Agent Timeline.** A lane under the viewport, sharing the time cursor. Each agent has a coloured lane. Each step is a block with a title, scope and cost [R1][I2].
- **Plan.** An editable checklist. Steps link to things in the world. Approving is one click [C2][U14].
- **Live marks.** A thing being edited gets the agent's outline and a small label in the view and the hierarchy, like Multi-User presence [E5]. One key jumps the camera to what an agent is touching [E5].
- **Non-code diffs.** Before and after in side by side and overlay with slider. Then Added, Edited, Deleted rows, then property values, then code [F3]. Mesh: overlay. Graph: added nodes tinted. Number: old to new. Performance: Tracy-style compare [I4]. Whole-scene runs decide performance claims, per AGENTS.md.
- **Approvals.** Sort by reversibility [X6]. Reversible edits apply, then review. Publishing, signing, spending and deleting always stop. Agent grants never authorize signing [K7]. No autonomy setting may cross this.
- **Attach context.** Select anything, press one key, and it becomes a chip in the prompt [C3].
- **Honest status.** Show thinking, working, waiting for you, blocked, done. Waiting for you is the loudest. Each change links to the step that made it, like Godot's margin icon links code to a connection [G5].
- **Several agents.** Separate branches of the op log, then compare outcomes [C3][C4].

# Design rules
Each rule lists its evidence. Numbers are proposed targets.

| # | Rule | Evidence |
|---|---|---|
| 1 | Nothing blocks. Compiles, cooks and agents run behind a working UI, with cancel. | [B1][E10] |
| 2 | Input answers within 100 ms. Viewport work aims at 16 ms. Above 1 s shows progress. | [X7][E10] |
| 3 | Every edit by a person, agent or script is one logged op. No tool writes around the log. | [U7][A1] |
| 4 | Undo covers only your own actions. Agent undo is separate. | [E5][F1] |
| 5 | History branches. It never truncates. | [B2][R1] |
| 6 | Checkpoints cover all an agent can touch. State plainly any exception. | [A1][R1][C5] |
| 7 | Every field shows where its value comes from, and resets alone. | [U2][F2] |
| 8 | Override rules have no silent exceptions. | [U2] |
| 9 | Every view shows which level or target an edit writes to, before writing. | [U11] |
| 10 | Graphs store as merge-friendly text, and layout never changes meaning. | [E4][E8] |
| 11 | Dragging a wire into space opens a menu filtered to what fits. | [E3] |
| 12 | Auto-tidy is built in. Comment boxes and reroutes are one key. | [E11][E12][X1] |
| 13 | Any node can be viewed, bypassed or locked with one key. | [H2][B4] |
| 14 | Nodes show state with shared badges: dirty, cooking, cached, locked, warning, error. | [H1][T1] |
| 15 | Motion on wires means real work now. Idle graphs are still. | [T1] |
| 16 | Live previews are budgeted, drawn only when visible, and their cost is shown. | [T4] |
| 17 | Cost numbers name their kind: measured or estimated. | [U10][B5] |
| 18 | One time cursor drives viewport, data, graph values, and agent lane. | [I2][I3] |
| 19 | Running game is inspectable and editable, with an explicit Keep for each change. | [G1][U6] |
| 20 | Hot reload says exactly why it can't apply a change, then offers the restart. | [E1][U4] |
| 21 | Three doors onto one truth: Click, Flow, Code. No door loses data. | [E6][G5][E13] |
| 22 | Direct edits never need a model call or credits. | [V1][V2] |
| 23 | Agent changes appear on the world, with a before and after, not only in chat. | [F3][C3] |
| 24 | Gate by reversibility. Irreversible and paid actions always stop. No countdowns. | [X6][M4][K7] |
| 25 | One palette reaches every command, asset, node and doc, and shows the shortcut. | [U8][X3] |

Rule 21 is the hardest. No studied tool proves lossless click, graph and code round trips. Niagara and Godot show paths between layers, not full equality. Prototype this first.
## Layout and views (design call)
Default: hierarchy left, viewport centre, inspector right, time and agents bottom, as Rerun does [I1]. Non-overlap by default. Allow floating panes for a second monitor [B1]. Named workspaces: Build, Flow, Play, Inspect, Ship. Workspaces are data, so an agent can open the right view [I2].
## Non-coders (design call, partial evidence)
The first screen is a running world, not an empty scene. Offer starters and a prompt. Empty panels state one next action, with a button. Tutorials build real things and explain why [X5]. Logic reads as plain sentences: when, if, do [X4]. Code is one click away from any node, and always shows the same thing. Words stay plain and stable. Keep one word per idea [L2].
## Seeds (design call)
A contact sheet shows many seeds at once, using `molten parts` or `see` if they fit [K3]. Pin what you like, then re-roll the rest [K6]. Star seeds. Compare two seeds side by side. Preview generation in a worker, cancellable, and never at a cost to the frame.
## Keyboard
Mouse complete, keyboard complete. Both are first class. Pick shortcuts once, carefully. Blender's fight shows the cost [B8]. Offer Unity and Unreal keymaps, since many users arrive with habits. Design call. Hold a key to peek at a node's info, as in Houdini [H3].

# Visual language proposal

> Update 2026-11-01: superseded by the Visual language section of `DESIGN.md`, which uses Warp themed as KEEL Studio.
Values below are proposals. Test them on real screens, at target densities, before freezing.
## Typefaces
| Role | Candidate | Licence | Notes |
|---|---|---|---|
| UI | Inter | OFL-1.1, reserved name [Y1] | Tabular numbers and slashed zero [Y1]. Linear uses it [L1]. First pick. |
| UI alternative | IBM Plex Sans | OFL-1.1 [Y2] | Has Condensed, for dense inspectors, and many scripts [Y2]. |
| UI alternative | Geist Sans | OFL-1.1 [Y3] | Repo describes it mainly for display use [Y3]. Test at 12 px. |
| Code | JetBrains Mono | OFL-1.1, source Apache-2.0 [Y4] | Tall x-height helps small sizes. NL build has no ligatures [Y4]. First pick. |
| Code alternative | Geist Mono, IBM Plex Mono | OFL-1.1 [Y3][Y2] | Pair with the matching sans. |

Turn on tabular numbers in every data view. Values must not jitter. Modified fonts can't keep a reserved name [Y1]. Have the bundling plan checked.
## Density
| Token | Value |
|---|---|
| Base grid | 4 px |
| Row: compact, default, comfy | 24, 28, 32 px |
| Text: small, body, heading | 11, 12.5, 14 px |
| Number and code text | 12 px |
| Radius: control, panel | 4, 8 px |
| Hit area minimum | 24 px |
| Panel gap | 1 px line, not a gutter |

Default to dense, like Linear tested [L1]. Keep a comfy mode for new users and big screens.
## Colour
Three theme inputs: base, accent, contrast [L1]. Use a perceptual space [L1]. Use Radix's 12-step roles as the structure [Y5]. Its text steps target APCA Lc 60 and Lc 90 on step 2 [Y5]. Our scales must be rechecked to hold these.

| Token (dark) | OKLCH | Use |
|---|---|---|
| `bg.app` | 0.17 0.006 260 | Window |
| `bg.panel` | 0.20 0.006 260 | Panels |
| `bg.control` | 0.24 0.007 260 | Inputs |
| `bg.hover` | 0.27 0.008 260 | Hover |
| `bg.select` | 0.31 0.040 255 | Selected |
| `line.subtle` | 0.28 0.006 260 | Separators |
| `line.control` | 0.36 0.008 260 | Control edges |
| `text.dim` | 0.72 0.008 260 | Labels |
| `text.main` | 0.93 0.004 260 | Values |
| `accent` | 0.72 0.14 245 | Focus, primary |
| `state.fixed` | 0.75 0.13 230 | Changed here |
| `state.seeded` | 0.76 0.11 300 | From seed |
| `state.cooking` | 0.80 0.13 85 | Cooking |
| `state.ok` | 0.76 0.13 155 | Passed |
| `state.warn` | 0.80 0.14 75 | Warning |
| `state.error` | 0.68 0.19 25 | Error |
| `agent.1` to `agent.4` | 0.75 0.14 at 190, 330, 130, 50 | One hue per agent |

The viewport keeps neutral chrome, so scene colour reads true. Colour is never the only signal. Every state also has a mark or a word. Agent hues must stay apart from state hues. Check for colour-blind safety. Light theme comes from the same inputs.
## Motion
Duration steps follow Material's 50, 100, 150, 200, 300 ms scale, read through a third-party token port [Y6]. Official page didn't render.

| Token | Time | Use |
|---|---|---|
| `t.none` | 0 ms | Anything under the hand: drag, scrub, typing, selection |
| `t.hover` | 50 ms | Hover, press |
| `t.fast` | 100 ms | Menus, tooltips |
| `t.base` | 150 ms | Panels, tabs |
| `t.move` | 200 ms | Docking, view changes |
| `t.reveal` | 300 ms | Agent change appearing |

Easing: `cubic-bezier(0.2, 0, 0, 1)` as Material's standard curve in that port [Y6]. Motion shows cause and place. It never decorates. Motion must not delay input. Next action may interrupt it. Honour reduced motion, and keep wire activity as a static mark there.
## Micro-latency budgets
| Action | Target |
|---|---|
| Key, click or hover feedback | One frame, hover under 50 ms |
| Palette open and first results | Under 50 ms |
| Field edit shown in viewport | Under 100 ms when possible, or a dirty mark at once |
| Node preview refresh, and anything over 1 s | Async, never on the UI frame. Progress, cancel, UI stays free [X7] |

Measure these in CI with percentiles. Follow Linear's direction: read from local state first, then sync [L3].
## Icons
Base set: Lucide. ISC, with Feather-derived icons under MIT [Y7]. Alternative: Phosphor. MIT, six weights, 1,248 icons at the time of reading [Y8]. Use one 16 px grid and one stroke. Pick one set. Draw our own for seed, pin, fix, recipe, cook and agent. Pair icons with labels by default, since most users aren't coders. Hide labels only at compact density.

# Sources
All read on 2026-11-01. R is page read. X is search excerpt only.

| ID | URL | Supports | Date | Via |
|---|---|---|---|---|
| U1 | https://docs.unity.com/en-us/engine/6000.3/manual/working-with-gameobjects/prefabs/prefab-variants | Variant model | 2026-11-01 | R |
| U2 | https://docs.unity.com/en-us/engine/6000.3/manual/working-with-gameobjects/prefabs/override/prefab-instance-overrides | Override display, exceptions | 2026-11-01 | R |
| U3 | https://docs.unity3d.com/6000.6/Documentation/Manual/configurable-enter-play-mode.html | Play mode options, trade-off | 2026-11-01 | X |
| U4 | https://discussions.unity.com/t/skipping-domain-reload-faster-iteration-using-the-methodreload-feature/1740090 | MethodReload limits | 2026-11-01 | R |
| U5 | https://discussions.unity.com/t/long-time-stuck-on-completing-domain-after-any-code-change/896012?page=3 | Reload wait reports | 2026-11-01 | X |
| U6 | https://docs.unity3d.com/6/Documentation/Manual/GameView.html | Play edits reset | 2026-11-01 | R |
| U7 | https://docs.unity3d.com/6/Documentation/ScriptReference/Undo.html | Undo registration | 2026-11-01 | R |
| U8 | https://docs.unity3d.com/6/Documentation/Manual/search-overview.html | Search actions, drag results | 2026-11-01 | R |
| U9 | https://docs.unity.com/en-us/engine/6000.3/manual/building-and-publishing/build-settings/build-profiles | Build Profiles | 2026-11-01 | R |
| U10 | https://docs.unity3d.com/Packages/com.unity.shadergraph@17.0/manual/Color-Modes.html | Heatmap cost mode | 2026-11-01 | X |
| U11 | https://discussions.unity.com/t/prefab-overrides-not-being-detected/1652665 | Override context trap | 2026-11-01 | X |
| U12 | https://issuetracker.unity3d.com/issues/overrides-in-nested-prefabs-are-ignored-when-importing | Nested override regression | 2026-11-01 | X |
| U13 | https://discussions.unity.com/t/performance-troubles-unity-visual-scripting-compared-with-unreal-blueprints-and-direct-c/883750 | Visual Scripting complaints | 2026-11-01 | X |
| U14 | https://unity.com/en/blog/unity-ai-how-to-get-started | Ask, Plan, Agent, MCP, beta | 2026-11-01 | R |
| E1 | https://dev.epicgames.com/documentation/en-us/unreal-engine/using-live-coding-to-recompile-unreal-engine-applications-at-runtime | Live Coding limits | 2026-11-01 | R |
| E2 | https://dev.epicgames.com/documentation/en-us/unreal-engine/blueprint-debugger-in-unreal-engine | Breakpoints, watches, trace | 2026-11-01 | X |
| E3 | https://dev.epicgames.com/documentation/en-us/unreal-engine/connecting-nodes-in-unreal-engine | Drag to filtered menu | 2026-11-01 | X |
| E4 | https://www.diversion.dev/knowledge-center-articles/how-to-solve-blueprint-merge-conflicts-in-unreal-engine | Binary conflicts (vendor) | 2026-11-01 | X |
| E5 | https://dev.epicgames.com/documentation/en-us/unreal-engine/multi-user-editing-overview-for-unreal-engine | Presence, locks, own undo | 2026-11-01 | R |
| E6 | https://tokeru.com/cgwiki/Niagara.html | Stack opens to graph (community) | 2026-11-01 | X |
| E7 | https://forums.unrealengine.com/t/unreal-engine-5-7-preview/2658958 | PCG status; 5.6 debug via 5.6 post | 2026-11-01 | X |
| E8 | https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition---data-layers-in-unreal-engine | One File Per Actor | 2026-11-01 | X |
| E9 | https://dev.epicgames.com/documentation/en-us/unreal-engine/animators-in-unreal-engine | Animators | 2026-11-01 | X |
| E10 | https://forums.unrealengine.com/t/editor-ui-unresponsive-to-input-during-certain-shader-compile-situations/559022 | UI freeze reports; 60 s hang from UE 5.4.4 thread | 2026-11-01 | X |
| E11 | https://jonasreich.github.io/OpenUnrealConventions/Blueprint | Graph conventions; plugin market | 2026-11-01 | X |
| E12 | https://dev.epicgames.com/documentation/en-us/unreal-engine/blueprint-editor-cheat-sheet-in-unreal-engine | Graph shortcuts | 2026-11-01 | X |
| E13 | https://forums.unrealengine.com/t/verse-the-elephant-in-the-room/2722619 | UEFN non-coder requests | 2026-11-01 | X |
| G1 | https://docs.godotengine.org/en/stable/tutorials/scripting/debug/overview_of_debugging_tools.html | Remote tree, sync | 2026-11-01 | R |
| G2 | https://docs.godotengine.org/en/stable/getting_started/introduction/godot_design_philosophy.html | Editor built on engine UI | 2026-11-01 | R |
| G3 | https://docs.godotengine.org/en/stable/tutorials/export/one-click_deploy.html | One-click deploy | 2026-11-01 | R |
| G4 | https://docs.godotengine.org/en/stable/classes/class_editorundoredomanager.html | Undo scopes | 2026-11-01 | R |
| G5 | https://docs.godotengine.org/en/stable/getting_started/step_by_step/signals.html | Signals in the editor | 2026-11-01 | R |
| G6 | https://forum.godotengine.org/t/hoist-editing-properties-of-children-on-the-root-node/136581 | Editable children pain | 2026-11-01 | X |
| B1 | https://developer.blender.org/docs/features/interface/human_interface_guidelines/paradigms/ | Three UI rules | 2026-11-01 | X |
| B2 | https://docs.blender.org/manual/en/latest/interface/undo_redo.html | Undo, adjust last | 2026-11-01 | X |
| B3 | https://docs.blender.org/manual/en/latest/modeling/modifiers/introduction.html | Modifier stack | 2026-11-01 | X |
| B4 | https://docs.blender.org/manual/en/4.5/modeling/geometry_nodes/output/viewer.html | Viewer node | 2026-11-01 | X |
| B5 | https://docs.blender.org/manual/en/latest/modeling/geometry_nodes/inspection.html | Inspection tools, limits | 2026-11-01 | X |
| B6 | https://docs.blender.org/manual/en/latest/editors/spreadsheet.html | Spreadsheet | 2026-11-01 | X |
| B7 | https://developer.blender.org/T95035 | Repeat History limit | 2026-11-01 | X |
| B8 | https://devtalk.blender.org/t/left-click-select-keymap/3168/401 | Keymap dispute | 2026-11-01 | X |
| F1 | https://www.figma.com/blog/how-figmas-multiplayer-technology-works/ | Multiplayer, undo rule | 2026-11-01 | R |
| F2 | https://help.figma.com/hc/en-us/articles/360039150733-Apply-overrides-to-instances | Override limits, push, reset | 2026-11-01 | R |
| F3 | https://help.figma.com/hc/en-us/articles/15023193382935-Compare-changes-in-Dev-Mode | Compare views | 2026-11-01 | R |
| F4 | https://help.figma.com/hc/en-us/articles/15023124644247-Guide-to-Dev-Mode | Compare with base | 2026-11-01 | X |
| F5 | https://dataphoenix.info/figma-pauses-the-make-design-feature-just-a-week-after-its-launch | Feature pulled | 2026-11-01 | X |
| H1 | https://www.sidefx.com/docs/houdini/network/badges.html | Badges | 2026-11-01 | R |
| H2 | https://www.sidefx.com/docs/houdini/network/flags.html | Flags | 2026-11-01 | R |
| H3 | https://www.sidefx.com/docs/houdini/network/info.html | Node info, attribute diff | 2026-11-01 | R |
| H4 | https://www.sidefx.com/docs/houdini/assets/edit.html | Asset lock, promote; also assets/asset_ui.html and assets/versioning_systems.html | 2026-11-01 | X |
| T1 | https://derivative.ca/UserGuide/Cook | Pull cooking, dashed wires | 2026-11-01 | R |
| T2 | https://derivative.ca/UserGuide/Network_Editor | Node viewers, wires | 2026-11-01 | R |
| T3 | https://derivative.ca/UserGuide/Palette:probe | Probe display | 2026-11-01 | R |
| T4 | https://derivative.ca/UserGuide/Optimize | Monitor, viewer cost, Probe cost | 2026-11-01 | X |
| L1 | https://linear.app/now/how-we-redesigned-the-linear-ui | LCH, 3 inputs, type, method | 2026-11-01 | R |
| L2 | https://linear.app/method/introduction | Simple first, clear terms | 2026-11-01 | R |
| L3 | https://performance.dev/how-is-linear-so-fast-a-technical-breakdown.md | Sync flow (secondary) | 2026-11-01 | X |
| C1 | https://cursor.com/docs/agent/chat/checkpoints | Checkpoints | 2026-11-01 | R |
| C2 | https://cursor.com/docs/agent/plan-mode | Plan Mode | 2026-11-01 | R |
| C3 | https://cursor.com/changelog/3-0 | Agents Window, Design Mode | 2026-11-01 | R |
| C4 | https://forum.cursor.com/t/cursor-3-worktrees-best-of-n/156507 | best-of-n, fallback report | 2026-11-01 | X |
| C5 | https://forum.cursor.com/t/cursor-ide-silently-runs-git-stash-git-reset-head-during-active-agent-session-all-uncommitted-changes-lost/156146 | Lost work reports; see also auto-applies-code-changes thread | 2026-11-01 | X |
| A1 | https://code.claude.com/docs/en/checkpointing | Rewind, limits | 2026-11-01 | R |
| A2 | https://code.claude.com/docs/en/permissions | Permission tiers | 2026-11-01 | R |
| A3 | https://code.claude.com/docs/zh-TW/glossary | Plan mode, rule order | 2026-11-01 | X |
| A4 | https://code.claude.com/docs/en/sub-agents | Subagent context, panel | 2026-11-01 | R |
| R1 | https://docs.replit.com/core-concepts/agent/checkpoints-and-rollbacks | Checkpoint contents, rollback | 2026-11-01 | R |
| R2 | https://docs.replit.com/learn/plan-vs-build-mode | Task checkpoints | 2026-11-01 | X |
| R3 | https://docs.replit.com/core-concepts/agent | App Testing | 2026-11-01 | X |
| V1 | https://community.vercel.com/t/introducing-design-mode-on-v0/13225 | Design Mode | 2026-11-01 | X |
| V2 | https://community.vercel.com/t/new-design-mode-why-do-simple-edits-now-require-ai-credits/44083 | Credits complaint | 2026-11-01 | X |
| V3 | https://vercel.com/blog/ai-powered-prototyping-with-design-systems | No credit claim | 2026-11-01 | X |
| M1 | https://lab.rosebud.ai/blog/beginner-guide | Rosebud flow (vendor) | 2026-11-01 | X |
| M2 | https://discussions.unity.com/t/released-bezi-ai-powered-game-development-assistant-for-unity/1708451 | Bezi review flow | 2026-11-01 | X |
| M3 | https://coplay.dev/blog/coplay-vs-unity-ai-assistant | Coplay claims (vendor) | 2026-11-01 | X |
| M4 | https://docs.ludusengine.com/agent/overview | Staged approvals, countdown | 2026-11-01 | R |
| M5 | https://nl-be.trustpilot.com/review/ludusengine.com | Mixed reviews | 2026-11-01 | X |
| M6 | https://www.enterpriseaiworld.com/Articles/News/News/Moonlake-AI-Launches-Open-Beta-for-Its-World-Modeling-Agent-173532.aspx | Moonlake beta | 2026-11-01 | X |
| M7 | https://www.summerengine.com/es/summer-vs-moonlake.md | Focus claim (competitor) | 2026-11-01 | X |
| I1 | https://rerun.io/docs/getting-started/navigating-the-viewer | Rerun layout | 2026-11-01 | R |
| I2 | https://rerun.io/docs/changelog/changeset-0-38 | Cursor following; also rerun.io/blog/release-0.16 and reference/types/encodings/visible_time_range | 2026-11-01 | X |
| I3 | https://rerun.io/docs/concepts/logging-and-ingestion/latest-at | Latest-at | 2026-11-01 | X |
| I4 | https://github.com/wolfpld/tracy/releases/tag/v0.14.0 | Tracy compare, stats, MCP | 2026-11-01 | X |
| I5 | https://renderdoc.org/docs/window/event_browser.html | Event browser | 2026-11-01 | R |
| I6 | https://renderdoc.org/docs/window/pipeline_state.html | Pipeline state | 2026-11-01 | R |
| I7 | https://developer.chrome.com/docs/devtools/performance/reference | Performance panel | 2026-11-01 | R |
| I8 | https://docs.replay.io/time-travel-intro/what-is-time-travel | Retroactive prints; also blog.replay.io/how-to-time-travel-every-time | 2026-11-01 | X |
| X1 | https://reactflow.dev/docs/guides/layouting | Layout engine comparison | 2026-11-01 | X |
| X2 | https://calm.finos.org/calm-studio/adrs/use-elk-for-auto-layout | ELK over dagre, size cost | 2026-11-01 | X |
| X3 | https://code.visualstudio.com/docs/getstarted/userinterface | Command Palette | 2026-11-01 | R |
| X4 | https://wiki.gdevelop.io/gdevelop5/tutorials/basic-game-making-concepts/ | If-then events | 2026-11-01 | X |
| X5 | https://devforum.roblox.com/t/try-the-new-roblox-studio-onboarding-experience/1100323?page=2 | Tutorial feedback; loop from ithelp.ithome.com.tw/articles/10406689 | 2026-11-01 | X |
| X6 | https://www.buildmvpfast.com/blog/approval-fatigue-agent-permission-ux-2026 | Approval fatigue (practitioner); see also kunalganglani.com/blog/tool-approval-patterns-ai-agents | 2026-11-01 | X |
| X7 | https://web.dev/articles/rail | Response time bands | 2026-11-01 | R |
| Y1 | https://github.com/rsms/inter | Inter licence, features | 2026-11-01 | R |
| Y2 | https://github.com/IBM/plex | Plex licence, families | 2026-11-01 | R |
| Y3 | https://github.com/vercel/geist-font | Geist licence, intent | 2026-11-01 | R |
| Y4 | https://github.com/JetBrains/JetBrainsMono | JetBrains Mono licence | 2026-11-01 | R |
| Y5 | https://www.radix-ui.com/colors/docs/palette-composition/understanding-the-scale | 12-step roles, APCA | 2026-11-01 | R |
| Y6 | https://docs.rs/crate/hydrolysis-m3/latest/source/src/theme/motion/tokens.rs | Material token values (port) | 2026-11-01 | X |
| Y7 | https://lucide.dev/license | Lucide licence | 2026-11-01 | R |
| Y8 | https://github.com/phosphor-icons/homepage | Phosphor licence, weights | 2026-11-01 | R |
| K1 | compiler/src/parse_decl.cpp, parse_member.cpp, check_decl.cpp, catalog.def | `from` reserved, `fix` syntax, MOL0601 | 2026-11-01 | R |
| K2 | compiler/src/target.cpp | Applying a target | 2026-11-01 | R |
| K3 | compiler/README.md | Molten CLI command list | 2026-11-01 | R |
| K4 | compiler/examples/gbc_game.mol, ships.mol | `fix` use, same seed claim | 2026-11-01 | R |
| K5 | recipes/targets/README.md | Targets inherit nothing, `fix` lines | 2026-11-01 | R |
| K6 | packages/builder/README.md | Unpinned choices come from seed | 2026-11-01 | R |
| K7 | KEEL MCP server instructions in this session | Agent grants never authorize signing | 2026-11-01 | R |
