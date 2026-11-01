# Collaboration, git, memory and agent harness research
Date: 2026-11-01. For the KEEL editor: a native C++ desktop app. Sources are plain Molten text files plus manifests. People and agents edit together.
Numbers in [brackets] point to the Sources list. "Design" and "Recommendation" sections are my judgement, not sourced fact.
Limits of this research are listed before the Sources. I make no legal call. Terms are reported as written.

## Short answers
1. Live: text CRDT per file, last-writer-wins per property for manifests, a thin self-hosted relay.
2. Git: git stays the truth at every checkpoint. The live log sits between commits. This is the shape Zed's Delta now ships.
3. Memory: Markdown files in git, with SQLite as a rebuildable index. LangChain is not needed for this.
4. Harness: run each provider's own unmodified agent as a subprocess, with the user's own login. The editor owns approvals, sandbox, audit and undo.

## Topic 1: live multi-user
### What the systems do
**Figma.** Not a true CRDT, by its own words. A central server is the authority. Each document has a server process over WebSockets. The server keeps the latest value per property per object. Different properties never conflict. The same property resolves to whichever value arrived last. Clients discard incoming updates that clash with their unacknowledged edits, so values do not flicker. Each child stores a parent link. The server rejects cycles. Order uses fractional positions. Offline clients download a fresh copy and reapply their edits [1].
Lesson: a central order removes much of the cost. Per-property last-writer-wins is right for structured data and wrong for prose or code.

**Unreal Multi-User Editing.** One server hosts many sessions. Editors send transactions. The server stores and rebroadcasts them, and each client applies them. Sessions can be archived. The server does not write project files. Users apply transactions locally and persist through source control. It can require the same content revision with no local changes. It is Beta, and built for virtual production with dozens of operators [2][3].
Lesson: the live session is a layer on top of a pinned revision. That keeps git-like truth simple.

**Unity.** Unity Studio is a browser 3D editor. Live collaboration was announced 2026-07-14. It shows cursors, cameras and selections, and has a follow mode. The cap is 12 people. A Logic script is locked to one editor at a time [4][5]. I did not find live collaboration inside the Unity Editor. Scene Fusion, a third-party asset, lists older Unity versions only [4].

**Godot.** No official feature found. Backstitch, from Ink & Switch and Endless Access, is the serious attempt. It is an alpha plugin with live sync, branching, merging and visual diffs. Changes share on save. The server is optional and self-hostable [6][8]. It uses Automerge's Rust libraries. The proposal lists real problems. Merges scrambled property order and broke loading. Same-name nodes raised errors. Tilemaps overwrite each other. Switching versions is slow, and conversion to and from Automerge is a suspect [7].
Lesson: a merge must output what the loader expects. Plain text with a canonical formatter avoids much of this. Measure conversion cost early.

**Zed.** Buffers are CRDTs: insert ids plus offsets as anchors, Lamport order, tombstones, and undo per user [11]. Channels are lasting rooms with shared projects, voice and notes. Following tracks a person's cursor, scroll and file. Moving or typing stops it. Terminals do not follow, so screen share is the workaround. Guests are read-only until granted write. Default is private [10]. The docs warn that sharing exposes local project files, so only collaborate with people you trust [9]. Zed removed its self-host collab guide as outdated [12]. That commit states no policy.

**VS Code Live Share.** Peer-to-peer first, cloud relay as fallback. All traffic is SSH end to end, even through the relay. Keys live in memory for the session. The service does auth and discovery and never sees content [13].
Lesson: a relay need not read your data, if peers do the work.

**Linear.** The sources I read are secondary. An object pool in memory, a persisted transaction queue, rejected writes reverted, and delta sync on return [14]. Good for tickets and metadata. Not for text.
### Libraries
| Library | Model | Native route | Licence | Note |
|---|---|---|---|---|
| Yjs / yrs | Sequence CRDT | yffi C header, 0.21 | MIT [15]; yrs not confirmed | Largest ecosystem. yffi lacks Awareness and network providers [16]. Gc strips old content [15]. |
| Automerge 3 | Full-history JSON CRDT | automerge-c | MIT | Memory fell 10x or more; Moby Dick paste 700 MB to 1.3 MB [17]. v3.3.x added 2 to 9x speedups, self-reported [18]. C API exists; docs state no maturity level; not thread-safe [19][20]. |
| Loro | Event graph, Fugue text | Rust, Swift, JS; loro-ffi; C++ not named | MIT | Text, rich text, movable tree, movable list, LWW map [21]. 1.0 in 2024 [22]. Would need our own C shim. |
| diamond-types | Eg-walker reference | Rust, WASM | ISC | Marked WIP. Plain text only [23]. Not for production here. |
| Peritext | Rich text algorithm | Reference in TypeScript | n/a | Not needed for plain Molten text [25]. |

**Eg-walker.** Stores an event graph and rebuilds CRDT state only when merging. The authors claim about ten times less steady-state memory than existing CRDTs, and orders of magnitude faster loads. Long-branch merges are far faster than OT [24]. This fits us. Most time is one person typing. Branches are real.
### Services
- **Liveblocks.** Free tier is capped. Pro $30 a month, Team from $600 a month. Self-hosting is an Enterprise paid add-on [26]. The server code is AGPL v3 and clients are Apache 2.0. The blog describes a dev server and calls it a first step [27]. Web-first.
- **PartyKit.** Acquired by Cloudflare in 2024. Built around Durable Objects [28]. Ties the relay to one vendor.
- **Replicache / Zero.** Replicache is in maintenance mode. Zero 1.0 shipped, Postgres only, with a query server [29][30]. Made for app data, not files.
- **Electric.** Now pitched as an agent platform. Postgres sync over HTTP, plus append-only durable streams. Apache 2.0. Its banner says it is joining Neon at Databricks [31]. The durable-stream idea is worth copying. Its stack is not needed.
- **Jazz.** MIT. Self-hosted sync with SQLite persistence. Claims end-to-end encryption and signing by default [32]. TypeScript-first; docs also list Rust. I did not verify the key handling.
### Local-first research
**Patchwork** (Ink & Switch) is the universal version control work: branches, edit groups, history timelines and diffs, on Automerge. It also lightly tried AI bots suggesting on branches [33]. Its findings: simple versions of those ideas were quite powerful. Backstitch is that thinking applied to a game editor [7].
**Keyhive** is pre-alpha access control with end-to-end encryption. Beelay syncs encrypted chunks, so a server need not read the document. BeeKEM does group keys without a central coordinator [34]. **Subduction** is a newer encrypted sync preview, marked not for production [35]. Do not build on either yet. Do watch them.
### Presence, follow, voice
- Presence is ephemeral. Keep it out of the op log: cursor, selection, viewport, open file, "agent is thinking".
- Follow mode: Zed's rules are good. Follow per pane. Any input stops it [10]. For KEEL, follow the 3D camera too, as Unity Studio does [4].
- Agents appear as participants with a badge, a cursor and a stated owner.
- Voice: LiveKit server is Apache 2.0, in Go, self-hostable [36]. It has a Rust SDK. A C++ SDK was not confirmed [36]. Zed's removed guide used LiveKit [12]. Voice is optional and should be a separate service.
### Relay, cost, security
- **Cost arithmetic, not a measurement.** 10 writers, 5 ops a second, 100 bytes each: 5 kB/s in, 45 kB/s out, about 144 MB in and 1.3 GB out over 8 hours. Text sync is cheap. Voice and big asset transfer are the real bandwidth. Measure with real traces.
- **Hosted relay.** Fast to start. Pricing is per use [26]. Your source passes through someone else unless encrypted.
- **Self-hosted relay.** One small service with an append-only log per document. A studio can run it on one box.
- **End-to-end encryption.** Live Share shows the shape [13]. A sealed relay cannot compact, checkpoint or search, so clients must. Keyhive is not ready [34]. A simple project key, wrapped per member and rotated on removal, is feasible. Removed members keep what they already read. It needs an outside security review before any claim is made.
- **Trust.** Being in a room is not a capability to run things. Terminal sharing and agent grants must be separate from edit access [9][10].
### Recommendation
**Owner change after this research:** peer to peer first, with a paid relay as fallback. `DESIGN.md` wins where they differ.

**Use Loro for text and file tree behind a small C shim. Use per-property last-writer-wins for manifests. Run a thin self-hostable relay that gives a server order and stores opaque batches.** Peers work offline. Reconnect merges. Presence goes on a separate ephemeral channel. Gate it first: replay real Molten edit traces and record memory, load time and merge time. Encrypted relay ships as a later mode.

**Second choice:** Automerge 3 through automerge-c. It has a ready C API and a game-editor precedent in Backstitch. Pick it if the Rust shim for Loro costs too much.

## Topic 2: git
### Large files and big repos
- **Git LFS.** Pointer files in git, bytes on a server. Locking exists: `lockable` makes files read-only until locked. Few servers implement the lock API. If unsupported, pushes still go through [37].
- **Xet.** Chunks by rolling hash, about 64 KB, so an edit touches few chunks. Deduplicates at byte level [38][39]. Hub docs call git client integration still under development; the repo lists `git-xet` [39][40]. Strong idea, tied to Hugging Face today.
- **Partial clone and sparse checkout.** `clone --filter=blob:none --sparse`, then `sparse-checkout set`, then `git backfill --sparse`. Cone mode prunes faster. History work can trigger one blob fetch at a time, so backfill first [41].
- **git-annex.** Content keyed by hash, a location-tracking branch, many special remotes, more decentralised than LFS, more of a learning curve. Sources are secondary [42].
- **Perforce.** `+l` gives exclusive open. Typemaps apply it by path. Games use it for binaries [43]. The lesson is not the tool. The lesson is that binaries need locks, not merges.
### Newer version control
- **jj (Jujutsu).** The working copy is a commit. Every operation is logged and undoable. Conflicts are stored in commits and do not stop work. The git backend is the production one [44]. These are the right ideas for agents: no dirty-tree failures, everything undoable. Commits look like normal git commits.
- **Sapling.** The client is open source. Mononoke and EdenFS are not supported for outside use [45]. Not a base for us.
### What engines do for merging
- **Unity.** Text YAML plus UnityYAMLMerge. It treats arrays as keyed sets by rule and can ignore tiny float changes. Exclusive checkout removes the need [46]. Keyed sets are the idea to copy.
- **Unreal One File Per Actor.** One external file per actor, so the level file needs no checkout. Filenames are encoded, so diffs are hard to read. Partial submits can leave dangling references. Submit from the editor [47]. Copy the granularity, not the encoded names.
- **Godot TSCN.** Text, fixed section order, defaults omitted. UIDs track moved files. Node `unique_id` arrived in 4.6 [48]. Stable ids should be there from the start.
### Merge tools
- **Git merge drivers.** `.gitattributes` selects a driver, but the command lives in local config. So a repo cannot make a clone run a program. A clone with no definition gets no custom behaviour. The driver writes to `%A`, exits 0 for clean, non-zero for conflict, above 128 for a crash [49]. That is a good security property. The editor sets it up per clone, with consent.
- **Mergiraf.** Runs a line merge first. On conflict it parses with tree-sitter, matches with GumTree, rebuilds, and falls back to line merge on bad parses [50]. Languages are added with a grammar and a profile [51]. GPLv3 [52]. Run it as a separate program; do not link it. One test on Linux kernel conflicts resolved few of them: 428 solved, 6,987 still conflicted [53].
### Zed DeltaDB, the closest precedent
Zed announced DeltaDB on 2026-06-11. Delta launched 2026-08-12 and went public beta 2026-09-16 [54][55][56].
- Work is broken into fine-grained deltas. Each is addressable. Each agent message sits next to the edit it made.
- References attach to deltas, not line numbers, so comments survive later edits.
- It embeds conflict-free replicated worktrees. Many people and agents can edit one file across machines.
- It extends git's content versioning with incremental versions. Commits stay the checkpoints you push, pull and build from.
- People not on Delta see a normal git repo.
- Review runs in subthreads, each with an isolated copy of the parent's worktrees.
- It connects to harnesses, starting with Claude Code, with sessions in your terminal syncing into a thread [55].
- Free in beta. Paid plans are coming. The posts I read did not state a licence.
Zed turned off pull requests on Delta's own repo [56]. So the design below is proven to be worth trying. It is not proven at KEEL's scale.
### Design: git plus a live layer, kept in step
**Rule.** Files on disk are the truth. The live layer is a faster way to reach the next commit. Anyone can ignore it and use plain git.

1. **Stable ids.** Every file gets an id in a tree op log. Create, rename, move and delete are path-level ops. Renames then survive concurrent edits.
2. **Text.** One text doc per Molten file. Manifests are maps with sorted keys. Each key is last-writer-wins, as in Figma [1].
3. **Binaries.** Never in the op log. Reference by content hash and keep native bytes once, matching the storage policy in AGENTS.md. Use LFS with `lockable`, and show locks as presence, so a person sees who holds a mesh.
4. **Checkpoint.** A checkpoint picks a version vector, materialises files, runs the canonical formatter, and writes a tree with git plumbing to `refs/keel/live/<branch>`. It never touches the user's index. A person promotes it to a normal branch.
5. **Bridge record.** Each checkpoint stores `version vector <-> commit`, in a git note. Test in CI: replaying ops to that vector gives the same tree hash.
6. **Git into live.** On pull, diff the commit against the last bridge point. Apply as ops authored `git:<sha>`. Same text on both sides makes no ops. So round trips are idempotent.
7. **Live branches.** A live branch is a fork of the event graph at a version. Each maps to a git branch.

**Keeping output canonical.**
- One formatter, one spec, a version pinned in the manifest.
- Same input and same version gives the same bytes. No clock, no locale, no machine paths, fixed line endings.
- Do not format on every keystroke. Concurrent formatters fight.
- At a checkpoint, the formatter's diff enters as one op by author `format`. Any peer can recheck it, since the input vector is known.
- `keel fmt --check` runs in CI and in the merge driver. Output that fails to parse never reaches a commit.
- Formatter upgrades are their own commit.

**Agents.**
- Each agent gets a live branch and, when it needs a shell, a real `git worktree`.
- Agents use plain tools. A file watcher turns their writes into ops with the agent's replica id.
- Merge back as a reviewable batch, like Delta's subthreads [56].
- After merging, run the parser and compiler. Text CRDTs converge; they do not guarantee correct code.
- Agents never get a grant to push to main.

**Attribution.**
- Ops carry author, agent, model and session.
- Commits carry `Co-Authored-By` trailers for readers on plain git.
- Line-level data goes in git notes. Git AI does exactly this: agents report their lines, and notes follow rebase and squash. Apache 2.0, standard v3.0.0 [57]. Thoughtworks lists it at Assess [58].
- Agent Trace, from Cursor, is a draft JSON record for human, AI or mixed code. It leaves storage open [59]. Export to it; do not build around it yet.
- Attribution is not a statement on legal ownership [59].
- Prompts are private by default. Do not push them in notes without consent [58].
### Recommendation
**Build the live op log with checkpoints as git commits, a bridge record in git notes, a deterministic formatter, and one worktree per agent.** Add a `keel` merge driver, with Mergiraf-style structure for Molten through our own parser. Use LFS with locks for binaries. Plain git users stay first-class.

**Second choice:** git-only with worktrees, the merge driver, and a jj-style operation log, with no live layer. Far less to build. No shared cursors in one file.

## Topic 3: memory and storage
### Comparison
| Option | C++ fit | Offline | Person and team | Provenance | Licence | Weight |
|---|---|---|---|---|---|---|
| LangChain / LangGraph / LangMem | Poor: Python, JS only [61][62] | Store is local; LangMem needs an LLM [60] | Namespaces [62] | Your job | MIT [60][61] | Runtime plus packages |
| Mem0 | Poor: server or Python | Needs an LLM; defaults to OpenAI [63] | Not checked | Your job | Apache 2.0 | Docker self-host [63] |
| Letta | Poor: a server and its own harness [64] | Self-host via `letta server` | Not checked | Not checked | Apache 2.0 | A second agent runtime |
| Graphiti | Poor: Python plus graph DB [65] | Local LLM possible, structured output needed | Group ids | Strong: facts trace to episodes [65] | Apache 2.0 | Neo4j or FalkorDB; Kuzu deprecated |
| Cognee | Poor: Python; Rust SDK listed [66] | Runs local with small models [66] | Not checked | Not checked | Apache 2.0 | Python, optional Docker |
| Claude Code files | Good: plain files | Yes | CLAUDE.md, user, project, org [67] | Git | n/a | None |
| Anthropic memory tool | Good: your handler | Files yes; the model is remote | Your mapping | Your job | API terms | Thin protocol [68] |
| Files + SQLite + FTS5 + sqlite-vec | Best: C | Yes | Yes | Git | Public domain [69], MIT/Apache [70] | Tiny |
| LanceDB | Fair: embedded; no C++ SDK named [72] | Yes | Your job | Versioned data | Apache 2.0 | Rust core likely |
| Postgres pgvector | Poor for desktop | A server | Yes | Your job | Not confirmed | A database per user |

Facts behind the table:
- sqlite-vec is pure C with no dependencies. It is pre-v1 and warns of breaking changes [70]. Vendor a pinned copy.
- FTS5 gives BM25, plus stemming and trigram tokenizers, and external-content tables that can be rebuilt [71].
- Claude Code auto memory loads the first 200 lines or 25 KB, per repository [67]. Its target for CLAUDE.md is under 200 lines. Memory is context, not enforcement [67].
- The memory tool runs client-side. Your app runs each file command and must block path traversal [68]. Our handler can therefore serve one store for every provider.
- Graphiti's facts have validity windows and are invalidated, not deleted [65]. Its reference MCP server has no auth and no injection protection [65].
- The local KEEL desktop already holds reviewed notes in SQLite, capped at 200. The assistant proposes, the creator applies. LangChain runs there only on direct API chats (see bridge-and-memory-found.md, line 111). Agorix has the cleanest ownership model: scope, owner, visibility (line 110).
### What the design must hold
- **Canonical form is text.** `memory/team/*.md` in the repo. `memory/people/<id>/` in the repo if shared, or in the user's home if private.
- **Front matter on each note.** Author, agent, session, source commit or file, date, status, supersedes.
- **Writes are proposals.** A person approves team memory, as the desktop does today. Personal notes can write directly.
- **Index is disposable.** SQLite under a local cache. Delete it and rebuild from files. Never commit it.
- **Determinism.** Files are exact. Embeddings vary by model, so they stay out of git and store a model id. Keyword search works with no model at all.
- **Plain tools.** `grep` and `cat` work on memory. An agent with no KEEL support can still read it. The index is an addition.
- **Team merging.** One fact per file, so git and the live layer merge them with no conflicts.
- **Forgetting.** Superseded notes stay in git history. Secrets are rejected before write [68].
- **Injection.** Memory is a persistent injection path. Notes from untrusted content carry a taint mark, and are shown as data.
- **Expose once.** One MCP server plus the memory-tool handler. Every provider sees one store.
### LangChain, honestly
**What it would add:** a store interface with namespaces [62]. Prebuilt extraction and consolidation in LangMem [60]. Durable graphs and checkpointers for long workflows [61][62]. Many integrations. Familiar code: the owner's other projects already use it (bridge-and-memory-found.md, lines 102-111).
**What it would not add:** a C++ library. Offline use by itself. Attribution, or reviewable team memory. Plain-tool reading, since the stores are JSON in a database [62]. Git merging. A long-running extraction job over the same input is also not deterministic.
It also brings a Python or Node sidecar into a native app. If extraction is wanted, one small prompt that proposes a note covers the core, through whichever agent is already running. Where a web service already uses LangGraph for pipelines, leave it alone. That is a different job.
### Recommendation
**Use Markdown memory files in git as the record, with a local SQLite index using FTS5 and a pinned sqlite-vec, served by one MCP server and a memory-tool handler.** Start with keyword search. Add embeddings when traces show keyword search misses.

**Second choice:** the same files, with LanceDB in place of SQLite for the index. It suits larger vector sets, at the cost of a Rust dependency. Borrow Graphiti's validity windows as front-matter fields in either case.

## Topic 4: mini agent harness
### Integration surfaces
- **Claude Agent SDK.** Python and TypeScript. It runs the Claude Code binary. Other languages use the CLI as a subprocess [73]. Hooks, permissions, sessions, subagents, MCP.
- **Claude Code headless.** `claude -p` with `--output-format stream-json`, `--include-partial-messages`, `--permission-prompt-tool`, and a `system/init` event with capabilities for feature checks [74]. This suits a C++ host.
- **Trust warning.** Without `--bare`, a `-p` session runs project hooks and connects `.mcp.json` servers in a folder never trusted. There is no dialog [74]. But `--bare` never reads OAuth, so it needs an API key [74]. The editor must decide this per project.
- **Hooks.** `PreToolUse` can allow, deny, ask or rewrite input. Exit 2 blocks. Many other events exist, including `FileChanged` and `WorktreeCreate` [75].
- **Permission modes.** Manual, accept edits, plan, auto, don't ask, bypass. Deny rules bind in every mode. Protected paths are never auto-approved, except in bypass and some plan-mode sessions [76].
- **ACP.** Like LSP for agents. JSON-RPC over stdio locally; remote is in progress. Flow: `initialize`, `session/new`, `session/prompt`, streamed `session/update`, `session/request_permission`, and client methods for files and terminals [77][78]. Zed installs agents from a registry, and each owns its auth [79]. `claude-agent-acp` adapts the Agent SDK, Apache 2.0 [80].
- **MCP 2026-07-28.** Stateless: no `initialize`, no session header. Elicitation runs through Multi Round-Trip Requests. Sampling, Roots and Logging are deprecated, with at least twelve months' notice. Tasks and MCP Apps are extensions [81]. MCP Apps declare `ui://` resources shown in sandboxed iframes, with host opt-in [82]. A native editor would need a web view to host them.
- **Codex app-server.** JSON-RPC over stdio. Threads, turns and items, streamed deltas, approval requests. Used by the VS Code extension. It says app-server and the WebSocket transport are experimental [83]. Codex is Apache 2.0 [84].
- **Gemini CLI.** Its docs say it was replaced by Antigravity CLI on 2026-06-18 for unpaid and Google One users. It is not tuned for newer models [85]. Treat Gemini through API keys.
- **Cursor.** A blog describes its local sandbox [86]. Secondary sources describe a CLI and SDK. I did not confirm ACP support or read its terms.
- **A2A.** v1.0 in March 2026, Linux Foundation. Agent-to-agent, not editor-to-agent [87]. Not needed now.
### Subscription or API key: what the terms say
Reported as written, read 2026-11-01. Not legal advice. Ask each provider in writing before shipping.

**Anthropic** [88][73][89][90][91]
- OAuth is meant only for plan purchasers, to support ordinary use of Claude Code and native Anthropic apps.
- Developers building products, including with the Agent SDK, should use API keys.
- Third-party developers may not offer Claude.ai login in their own apps, or route requests through plan credentials for their users.
- Developers may not collect, store or intermediate Claude.ai credentials or tokens.
- It does not prevent an end user signing in to the unmodified Claude Code binary with their own subscription.
- Running Claude Code in your product requires the Commercial Terms, an unmodified binary, and no paying for or intermediating usage. Each user authenticates themselves.
- Plan limits assume ordinary, individual usage.
- SDK note: third parties may not offer claude.ai login or rate limits, unless previously approved [73].
- Consumer Terms: no automated access except by API key or where permitted. No sharing logins or making an account available to others [90].
- Help centre: Agent SDK, `claude -p` and third-party app usage still draw from plan limits. The June 2026 change was paused. October 2026 added API credits for Max, Ultra and Team, used with a Console key [89].
- Tension: the help centre speaks of third-party app usage, while the legal page bars third-party login. Press reports a February ban, April enforcement, then a May reversal [92]. Trust the Anthropic pages above, not those timelines. Reread before release.
- Naming: not "Claude Code" in your product name. "Claude Agent" or "Powered by Claude" is allowed [73].

**OpenAI** [83][93][94]
- "App-server authentication has never been permitted for commercial or hosted services."
- Local or open-source apps may continue, and are urged to move to Sign in with ChatGPT.
- `chatgptAuthTokens` is experimental, for hosts that already own the auth lifecycle.
- Sign in with ChatGPT: a limited trial for selected commercial partners. Plan usage is open to all open-source partners and selected private clients. Paid or hosted apps use an interest form.
- Preview limits: `store` false, `stream` true, no hosted tools, no Files API. App-server must be restarted on token refresh.
- For CI, use API keys. Treat `auth.json` as a password [94].
- A report says a Codex lead called ad-hoc third-party clients with this sign-in unapproved [95]. Secondary.
- `openai.com/policies/terms-of-use` refused my fetch. Not read.

**Google** [96][97]
- The docs call access to Gemini CLI's services through third-party software a violation of the terms. They name OpenClaw with Gemini CLI OAuth as the example, and warn of suspension.
- API key and Vertex routes have their own terms and are the supported path.
- Reports describe accounts restricted in February 2026, including paid ones [97].

**Bearing on existing bridges.** The sibling note lists one seat serving many sites and shared grants (bridge-and-memory-found.md, lines 90-96). Terms above touch on these: account sharing, routing for other users, and hosted use. I make no call. The owner should review this before any editor feature reuses them.
### Sandboxing
| Tool | macOS | Linux | Windows |
|---|---|---|---|
| Claude Code | Seatbelt | bubblewrap, socat | Native unsandboxed; use WSL2 [98] |
| sandbox-runtime | Seatbelt | bwrap, seccomp for Unix sockets | Alpha: dedicated user, WFP, restricted token, ACEs [99] |
| Codex | Seatbelt | bubblewrap plus seccomp; Landlock legacy and rejected for restricted policies [100][101] | Native Windows sandbox in PowerShell [100] |
| Cursor | Seatbelt | Landlock plus seccomp | WSL2 [86] |

- Anthropic says sandboxing needs both filesystem and network isolation. It cut prompts 84% in internal use [102]. Cursor reports 40% fewer stops [86].
- Claude Code routes traffic through a local proxy with a domain allowlist. Tools that ignore proxy settings cannot reach the network [98].
- Limits: its sandbox wraps shell commands only. File tools, MCP servers and hooks run outside it. Reads allow most of the machine by default, including `~/.ssh`, unless denied. Set `allowUnsandboxedCommands: false` and `failIfUnavailable: true` to close the fallbacks [98].
- Landlock lets any process limit itself, and restrictions only grow. TCP since ABI 4, UDP since ABI 10 [103]. Codex's reason to drop it is Unix socket isolation [101].
- AppContainer offers file, network, process and window isolation with grants [104]. I found no agent tool confirmed to use it.
- Seatbelt is old. Cursor notes `sandbox-exec` was deprecated in 2016, but it remains what these tools use [86].
### Prompt injection
- No full prevention exists. OWASP says it is unclear if fool-proof methods exist [105].
- Lethal trifecta: private data, untrusted content, and a way to send data out [106]. Remove one leg.
- Claude Code auto mode has a probe on tool output and a classifier on actions. The classifier sees user messages and tool calls, not tool results, so injected text cannot argue with it. Reported misses: 17% on real overeager actions, 5.7% on synthetic exfiltration [107]. It helps. It is not a wall.
- Computer use: dedicated VM, allow-listed internet, no credentials, human confirmation for consequential steps. Tell users and get consent [108].
### Design: real power, safely
- **Broker.** One editor process holds all grants. Agents never touch keys. Every tool call passes through it.
- **Capability tokens.** Scoped, short-lived, bound to a session: path set, verb, host, expiry, and who granted it.
- **Per-path grants.** Default write: the agent's own worktree. Default read: the project, with credential folders denied. Reads of `~/.ssh` and similar are refused outright.
- **Tiers.** Read; edit in worktree; run in sandbox; network by domain; outside the project; machine control. Each tier needs its own approval. Machine control is off by default.
- **Protected paths.** `.git/hooks`, agent config, MCP config, grant files, shell profiles. Never auto-approved.
- **Taint.** Once a session reads web or foreign-repo content, network narrows and publish verbs need a person. This removes the send-out leg.
- **Never delegated.** Wallet signing, publishing, and credential entry. KEEL already says agent grants never authorise signing.
- **Foreign repos.** Open with no project hooks, no MCP servers, no merge drivers, until trusted. See the `-p` warning above [74].
- **Audit log.** Append-only, per person, local. Who, which agent, what action, what grant, what result. Team copy is optional.
- **Approvals UI.** Show the exact command, resolved path and diff. Group low-risk items. Prompt fatigue is the enemy [102][107].
- **Streaming.** Normalise to one event type: message delta, tool start, tool delta, tool end, approval request, file change. Render tool calls as they arrive. ACP's `session/update` is the model [78].
### Checkpoints and rollback
- Claude Code snapshots before each prompt and keeps 100. It misses files only Bash changed, most subagent edits and external edits. It tells you to use git [109].
- So the editor must own undo. It cannot rely on the agent.
- Snapshot at the file system level: a shadow commit in `refs/keel/checkpoints` before each turn. It covers shell changes too.
- Live ops give per-author undo, as in Zed [11]. An agent's turn undoes as one group.
- Undo covers files only. Outside effects (network, deployed things) are listed in the audit log as not undoable, and need approval first.
### Recommendation
**Spawn each provider's own unmodified CLI as a subprocess, with the user's own login done in that CLI's own flow. Add an API-key path, and put KEEL's broker, sandbox profile, audit log and checkpoints around every run.** Use one event model shaped like ACP, with adapters for ACP, `claude -p` stream-json and Codex app-server. Expose the editor to every agent as one MCP server. KEEL never shows a provider login button, and never stores or reads provider tokens. Default to API keys wherever terms are unclear. The sibling note shows `providers.mjs` in keel-sdk already spawns CLIs with an allowlist; start from it.

**Second choice:** API keys only, with our own tool loop through provider client SDKs. Cleanest under every provider's terms and full control of tools. More work, and no subscription use. Fall back to it if a provider says the subprocess path is not allowed.

## Open questions for the owner
1. Is the editor open source, paid or hosted? This decides the OpenAI route, and whether Anthropic's Commercial Terms apply.
2. Will the editor bundle a CLI, or use one the user installed? Bundling is "preinstalling" under Anthropic's text.
3. Should we ask Anthropic and OpenAI in writing about a native editor spawning their CLI?
4. Is Rust acceptable in the editor build, for the Loro shim?
5. Must relay content be private from the relay on day one?

## Limits of this research
- WebSearch hit its session budget during Topic 4. Later facts come from direct fetches of known pages. Searches for Windows sandbox detail and prompt-injection design patterns did not run. Windows Codex internals are not covered.
- `openai.com/policies/terms-of-use` returned 403. OpenAI's text here comes from its developer docs.
- The Cursor terms, Liveblocks agent features, and pgvector and yrs licence text were not confirmed.
- Unity Version Control Scene Merge was not found, so Unity's current merge story rests on the YAML doc.
- Items from search snippets are marked "snippet". Several pages were read through a summarising fetch. Terms are paraphrased, with one direct quote. Check exact wording at the source before quoting in any legal or public text.
- Performance figures are vendors' own. None were measured here.

## Sources
All read 2026-11-01. Format: URL, what it supports.

1. https://www.figma.com/blog/how-figmas-multiplayer-technology-works/ , Figma server, per-property LWW, trees, offline
2. https://dev.epicgames.com/documentation/en-us/unreal-engine/multi-user-editing-in-unreal-engine , Multi-User Beta and scale
3. https://dev.epicgames.com/documentation/en-us/unreal-engine/getting-started-with-multi-user-editing-in-unreal-engine , transactions, source control persistence (snippet)
4. https://docs.unity.com/en-us/unity-studio/collab/real-time-collaboration.md , Unity Studio limits, follow mode, Scene Fusion note (snippet)
5. https://unity.com/blog/unity-studio-real-time-collaboration , Unity Studio announcement (snippet)
6. https://store.godotengine.org/asset/inkandswitch/backstitch/ , Backstitch alpha status, v2.0.1-alpha (snippet)
7. https://www.inkandswitch.com/project/backstitch/sequel-proposal/ , Backstitch problems, Automerge Rust use
8. https://access.endlessstudios.com/blog/backstitch-real-time-collaboration-plugin-godot , Backstitch launch (snippet)
9. https://zed.dev/docs/collaboration/overview , Zed trust warning
10. https://zed.dev/docs/collaboration/channels , channels, following, voice, permissions
11. https://zed.dev/blog/crdts , Zed buffer CRDT and per-user undo
12. https://git.secluded.site/zed/commit/ca90b8555dc1ff1315ded1438664cff07338ad8b , removal of local collab docs, mirror (snippet)
13. https://learn.microsoft.com/visualstudio/liveshare/reference/security , Live Share P2P, relay, SSH encryption (snippet)
14. https://github.com/Aslam97/reverse-linear-sync-engine , Linear internals, reverse-engineered, secondary (snippet)
15. https://github.com/yjs/yjs , Yjs licence, gc, providers
16. https://github.com/y-crdt/y-crdt , yffi C API and feature table
17. https://automerge.org/blog/automerge-3/ , Automerge 3 memory (snippet)
18. https://automerge.org/blog/2026-july/ , Automerge 3.3.x and speedups (snippet)
19. https://github.com/automerge/automerge , licence, automerge-c
20. https://raw.githubusercontent.com/automerge/automerge/main/rust/automerge-c/README.md , C API shape, threading
21. https://github.com/loro-dev/loro , Loro licence, types, bindings
22. https://loro.dev/blog/v1.0 , Loro 1.0, tree, Eg-walker basis (snippet)
23. https://github.com/josephg/diamond-types , diamond-types status, licence
24. https://arxiv.org/abs/2409.14252 , Eg-walker claims (snippet)
25. https://www.inkandswitch.com/peritext/ , Peritext (snippet)
26. https://liveblocks.io/pricing , Liveblocks plans, self-host add-on
27. https://liveblocks.io/blog/open-sourcing-the-liveblocks-sync-engine-and-dev-server , AGPL server, dev server (snippet)
28. https://blog.cloudflare.com/cloudflare-acquires-partykit , PartyKit acquisition (snippet)
29. https://infoq.com/news/2026/06/zero-version-1 , Zero 1.0 (snippet)
30. https://forums.basehub.com/rocicorp/mono/1 , Replicache maintenance mode, secondary (snippet)
31. https://electric.ax/ , Electric products, licence, Neon banner
32. https://github.com/garden-co/jazz , Jazz licence, encryption claim (snippet); https://jazz.tools/docs , scope
33. https://inkandswitch.com/patchwork/notebook/01 , Patchwork aims (snippet)
34. https://www.inkandswitch.com/keyhive/notebook/05/ , Keyhive, Beelay, BeeKEM (snippet)
35. https://awesome.ecosyste.ms/projects/github.com%2Finkandswitch%2Fsubduction , Subduction preview, secondary (snippet)
36. https://github.com/livekit/livekit/blob/master/README.md , LiveKit licence, SDK list (snippet)
37. https://github.com/git-lfs/git-lfs/wiki/File-Locking , LFS locks and server support
38. https://huggingface.co/docs/hub/xet/deduplication , Xet chunking (snippet)
39. https://huggingface.co/docs/hub/xet , Xet status, LFS compatibility (snippet)
40. https://awesome.ecosyste.ms/projects/github.com%2Fhuggingface%2Fxet-core , git-xet listing, secondary (snippet)
41. https://timplab.syktsu.ru/admin/git/commit/bff455576750bd013a3c87b15cc7086cb8c1eab0 , git backfill --sparse, mirror of git source (snippet)
42. https://lists.gnu.org/r/guix-devel/2024-01/msg00244.html , git-annex vs LFS opinion, secondary (snippet)
43. https://www.perforce.com/manuals/cmdref/Content/CmdRef/p4_typemap.html , +l exclusive open (snippet)
44. https://github.com/jj-vcs/jj , jj design (snippet)
45. https://github.com/skevy/sapling , Sapling component support, fork of README (snippet)
46. https://docs.unity.com/en-us/engine/current/manual/get-started/project-configuration/version-control/smart-merge , UnityYAMLMerge
47. https://dev.epicgames.com/documentation/en-us/unreal-engine/one-file-per-actor-in-unreal-engine , One File Per Actor (snippet)
48. https://docs.godotengine.org/en/stable/engine_details/file_formats/tscn.html , TSCN format and ids
49. https://git-scm.com/docs/gitattributes , merge drivers, filters
50. https://docs.rs/crate/mergiraf/0.18.0/source/doc/src/architecture.md , Mergiraf pipeline (snippet)
51. https://mergiraf.org/languages.html , languages
52. https://codeberg.org/mergiraf/mergiraf , GPLv3
53. https://lwn.net/Articles/1042355 , kernel conflict test (snippet)
54. https://zed.dev/blog/introducing-deltadb , DeltaDB design
55. https://zed.dev/blog/introducing-delta , Delta, git relation, Claude Code
56. https://zed.dev/blog/delta-public-beta , public beta, review subthreads, commits as checkpoints
57. https://github.com/git-ai-project/git-ai , Git AI method, licence, standard
58. https://www.thoughtworks.com/radar/tools/git-ai , Radar placing, prompt storage (snippet)
59. https://github.com/cursor/agent-trace , Agent Trace spec (snippet)
60. https://github.com/langchain-ai/langmem , LangMem
61. https://github.com/langchain-ai/langgraph , LangGraph licence, scope
62. https://docs.langchain.com/oss/langchain/long-term-memory , store model, backends (snippet)
63. https://github.com/mem0ai/mem0 , Mem0 needs, defaults
64. https://github.com/letta-ai/letta , Letta
65. https://github.com/getzep/graphiti , Graphiti
66. https://github.com/topoteretes/cognee , Cognee
67. https://code.claude.com/docs/en/memory , Claude Code memory
68. https://platform.claude.com/docs/en/agents-and-tools/tool-use/memory-tool , memory tool
69. https://sqlite.org/copyright.html , SQLite public domain
70. https://github.com/asg017/sqlite-vec , sqlite-vec
71. https://sqlite.org/fts5.html , FTS5
72. https://github.com/lancedb/lancedb , LanceDB; https://github.com/pgvector/pgvector , pgvector
73. https://code.claude.com/docs/en/agent-sdk/overview , SDK, login note, branding, terms
74. https://code.claude.com/docs/en/headless , headless flags, --bare, trust behaviour
75. https://code.claude.com/docs/en/hooks , hook events, decisions
76. https://code.claude.com/docs/en/permission-modes , permission modes
77. https://agentclientprotocol.com/overview/introduction , ACP aims, transport
78. https://agentclientprotocol.com/protocol/overview , ACP lifecycle
79. https://zed.dev/docs/ai/external-agents , Zed ACP use, auth ownership
80. https://github.com/zed-industries/claude-agent-acp , ACP adapter
81. https://blog.modelcontextprotocol.io/posts/2026-07-28/ , MCP 2026-07-28
82. https://modelcontextprotocol.io/seps/1865-mcp-apps-interactive-user-interfaces-for-mcp , MCP Apps (snippet)
83. https://learn.chatgpt.com/docs/app-server , Codex app-server, auth statement
84. https://github.com/openai/codex , Codex licence
85. https://geminicli.com/docs/ , Gemini CLI status
86. https://cursor.com/blog/agent-sandboxing , Cursor sandbox
87. https://opensource.googleblog.com/search/label/A2April?m=0 , A2A v1.0 (snippet)
88. https://code.claude.com/docs/en/legal-and-compliance , Claude auth and product rules
89. https://support.claude.com/en/articles/15036540-use-the-claude-agent-sdk-with-your-claude-plan , plan limits, June and October updates
90. https://www.anthropic.com/legal/consumer-terms , Consumer Terms sections 2 and 3, effective 2025-10-08
91. https://www.anthropic.com/legal/commercial-terms , powering products, resale
92. https://www.theregister.com/software/2026/02/20/anthropic-clarifies-ban-on-third-party-tool-access-to-claude/5014546 , press timeline, secondary (snippet); https://www.betterclaw.io/blog/openclaw-anthropic-subscription-ban , timeline, unsourced blog
93. https://developers.openai.com/siwc/llms-full.txt , Sign in with ChatGPT eligibility, limits, loopback
94. https://learn.chatgpt.com/docs/auth , Codex auth, CI, auth.json
95. https://www.aicoder.com/news/news-20260908-openai-codex-sign-in-policy , reported statement, secondary
96. https://geminicli.com/docs/resources/tos-privacy/ , Gemini terms by auth method, third-party statement
97. https://piunikaweb.com/2026/02/24/google-account-disabled-openclaw-antigravity-exec/ , enforcement reports, secondary (snippet)
98. https://code.claude.com/docs/en/sandboxing , Claude Code sandbox
99. https://github.com/anthropics/sandbox-runtime , sandbox-runtime
100. https://learn.chatgpt.com/docs/sandboxing , Codex sandbox modes and platforms
101. https://github.com/openai/codex/blob/main/codex-rs/linux-sandbox/README.md , Codex Linux sandbox, Landlock status
102. https://www.anthropic.com/engineering/claude-code-sandboxing , both isolations, 84% figure
103. https://docs.kernel.org/userspace-api/landlock.html , Landlock
104. https://learn.microsoft.com/en-us/windows/win32/secauthz/appcontainer-isolation , AppContainer
105. https://genai.owasp.org/llmrisk/llm01-prompt-injection/ , OWASP LLM01
106. https://simonwillison.net/2025/Jun/16/the-lethal-trifecta/ , lethal trifecta
107. https://www.anthropic.com/engineering/claude-code-auto-mode , auto mode layers, error rates
108. https://platform.claude.com/docs/en/docs/agents-and-tools/tool-use/computer-use-tool , computer use safety
109. https://code.claude.com/docs/en/checkpointing , checkpoints and limits
