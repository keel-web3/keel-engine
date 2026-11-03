# Bridge and memory systems found
Date: 2026-11-01. Read-only search of /Users/ravonus/dev. Nothing was started or run.
Paths are relative to that folder. Tags: [private] means a private repo. No secret is copied here.

## Answer
Found. There are two real systems, and they do different halves of the job.

- **Technomancy AI Bridge** is the shipped, KEEL-connected one. It runs one person's Claude and Codex logins for many sites and meters them.
- **Agorix codex-bridge** is the one where people share with each other: grants, pools and usage per instance.
- KEEL Studio holds a queue for the first one. It has no sharing between people.
- The phrase "share agents and their usage" fits Agorix best. Ask the owner which one they meant.

## Candidates

| # | System | Repo | Sharing | Tier |
|---|---|---|---|---|
| 1 | Technomancy AI Bridge, Rust daemon | medium/bridge [private] | One seat, many sites, per-person budgets | Main |
| 2 | Studio bridge queue | keel-site [private] | Creator's own bridge only | Main, server side of 1 |
| 3 | Agorix codex-bridge and vault | agorix-discord [private, LAN Gitea] | Grants, shared pool, company pool | Main |
| 4 | Technomancy queues and orchestration | technomancyIT [private] | Multi-installation job plane | Server side of 1 |
| 5 | codex-bridge-worker.ts | technomancyIT/scripts [private] | Hosted Codex worker | Minor |
| 6 | Lemonstand ai-gateway | lemonstand/apps/ai-gateway [private] | None, local coach gateway | Not the bridge |
Other callers of 1: rictus/alchemy [private], chad-resume/src/lib/codexBridge.ts, voidcraft/game/tools/craft.mjs:21, keel-games/paperwing/game/tools/matrix-server.ts:3.
The keel-sdk public code names it too: packages/sdk/src/contract-registry.ts:567.

## 1. Technomancy AI Bridge [private]
**Purpose.** Run jobs on the local `claude` and `codex` CLIs so seats stay on the machine (medium/bridge/src/main.rs:15-18).
**Why.** Servers cannot spawn logged-in CLIs, so the Mac dials out (medium/docs/bridge/PLAN.md:7-12).
**Protocol.** Outbound HTTP long-poll, one loop per site and queue (relay.rs:11-17).
- `GET {queue}?wait=25` returns 204 or a job. Job fields: id, modelId, prompt, principal, reasoningEffort, requireExactModel, images (relay.rs:23-41).
- `POST {queue}/{id}/result` sends text or error, tokens, durationMs (relay.rs:71-82).
- Result delivery retries and never reruns the CLI (relay.rs:192-193).
**Auth.** A per-site Bearer token. The token sits in bridge.toml. `medium/bridge/bridge.toml` exists and I did not read it; the example says it holds live tokens (bridge.toml.example:1).
**Local API on 127.0.0.1:8790.** `/`, `/healthz`, `/status`, `/usage`, `/chat`, `/pair`, `/config-push` (local_api.rs:44-57).
- `/chat` needs a same-origin page or a 4-hour pairing token (local_api.rs:120-141).
- `/pair` needs a plan signed with the site token (local_api.rs:85-102).
**Running the CLI.** The model id picks a fallback ladder (cli_runner.rs:61-87). Exact routes never fall back and check the reported model (cli_runner.rs:42-52, 366-376).
Metered API keys are stripped so usage stays on the seat (cli_runner.rs:285-297).
**Usage.** Append-only usage.jsonl plus rollups rebuilt at startup (usage.rs:12-19).
Each line has server, queue, principal, model, backend, tokens, accuracy, ok (usage.rs:45-59).
Budgets stack by whole bridge, endpoint and person; the tightest wins (bridge.toml.example:37-43).
Checks run before the CLI spawns (relay.rs:244-259). Failed jobs still count (relay.rs:346-348).
**Who pays.** Whoever owns the logged-in CLI seat. Sites pay nothing per call. If the bridge is off, Velatis falls to its metered API ladder (bridge-tunnel.command:23).
**Status: working but small.** 28 tests in source; I did not run them.
- Ledger has 14 lines, 2026-07-27 to 2026-08-19. Principals include canaries and `support`.
- launchd has `com.velatis.bridge` loaded, not running, last exit 78. I did not look into why.
- The exact-route work in cli_runner.rs, relay.rs, usage.rs and local_api.rs is uncommitted.
**Limits.**
- One prompt in, one text out. No streaming, no tool turns, no session.
- Budgets are daily tokens at UTC midnight. They do not know provider caps.
- Plain Claude rung passes no tools-off flag (cli_runner.rs:380-381), though the comment says tools are off (cli_runner.rs:503). Exact routes do turn them off (cli_runner.rs:338-340).
- The Codex path sets no sandbox (cli_runner.rs:443-455). The Technomancy worker sets read-only (scripts/codex-bridge-worker.ts:265).
- `/config-push`, `/status` and `/usage` have no pairing check (local_api.rs:198, 424). Loopback only.
- One Mac. Multi-bridge fan-out is a later phase (PLAN.md:111).
- License UNLICENSED, `publish = false`. No README in medium/bridge.

## 2. Studio bridge queue, keel-site [private]
Same wire shape, stored in Postgres (apps/studio/src/server/agent/bridge-job-service.ts:12-19; server/db/schema.ts:2045-2074).
- **Two callers.** `KEEL_BRIDGE_TOKEN` is the platform bridge. A creator's key with scope `bridge:serve` sees only that creator's jobs (bridge-job-service.ts:49-65).
- **Pairing.** The client gets a code, the creator approves in Studio, the key is minted once at pickup (server/agent/agent-pairing-service.ts:86-165). `keel-editor` is a named client (:14).
- **Key life.** 30 days (agent-pairing-service.ts:27). The bridge has no refresh.
- **Asking.** `POST /api/studio/bridge` needs a signed-in session and same origin (app/api/studio/bridge/route.ts:37-41). There is no agent-key way to ask.
- **Who pays.** The creator's own seat. I found no code that queues a platform job with a null creator.
- **Limits.** 40,000 prompt chars, 15-minute job life, one retry after 5 minutes (bridge-job-service.ts:36-40). A retry can spend twice.
- Studio never sends requireExactModel or sets an effort (bridge-job-service.ts:69-81, 132-142), so it always gets the ladder.
- Tokens are stored per job as JSON. There is no rollup, budget or usage page in this code.
- **Distribution gap.** Studio offers "Your bridge" (components/studio/workspace/agents/agent-connect.tsx:18), but the daemon source is private and bridge-card.tsx has no install or download text.

## 3. Agorix codex-bridge [private, LAN Gitea]
**What it is.** A Fastify HMAC daemon around `codex`. Vault picks an instance for each agent chat (apps/codex-bridge/README.md:1-16).
**Protocol.** Vault calls in over HTTP, on the VPN tunnel for personal machines (README.md:118). HMAC over the body, 5-minute replay window (README.md:35-36).
**Client call.** `POST /v1/exec` returns `{text, usage}` (README.md:28). Codex plans; vault runs the tools (README.md:18-21).
**Sharing model.** This is the real one.
- Instance scope is `org`, `personal` or `shared` (packages/db/src/schema.ts:2346).
- Funding is `byo` or `company` (schema.ts:2356-2364).
- `codex_grants` lets an owner give one person access, limited to capability tags (schema.ts:2701-2725).
- Routing order: pin, own, granted, org default, org, shared, company (apps/vault/src/lib/llm/registry.ts:172-187).
- Routes: `/app/api/codex/instances/:id/share` and `/grants` (apps/vault/src/routes/web/codex.ts:396-455).
**Usage.** 15-minute buckets per instance (apps/vault/src/lib/llm/usage.ts:1-15). It parks an instance when the provider reports a cap (schema.ts:2408-2412) and sorts near-cap instances last. It falls to the Eden API when no instance works.
**Who pays.** The instance owner, or the company when funded so. The API chain is the fallback.
**Status: built, then quiet.** codex-bridge last changed 2026-06-21; the repo's last commit is 2026-07-05. It has tests.
**Limits.** Only Codex executes. Claude is status-only (README.md:42-44). Install on user machines lives in an `agorix-vpn` repo that is not under /Users/ravonus/dev (README.md:126-127). Identity is a Discord id. A shared HMAC secret signs calls.

## 4. Technomancy side [private]

- Its own queue: src/app/api/bridge/jobs/route.ts.
- A shared orchestration plane with installation keys and idempotency (infra/shared-services/sql/orchestration/0001-initial.sql; src/app/api/shared/orchestration/jobs/route.ts:13-21).
- A public resume chat also runs on the bridge (docs/resume-codex-bridge.md:16-24). That means public visitors use a seat.

## Questions for the owner (terms)
I found no terms or policy note in the bridge docs or code I searched. I make no legal call. These are for the owner.
1. Do Anthropic's and OpenAI's terms let one person's subscription serve other people through `codex_grants` or `scope=shared`?
2. May a subscription answer a public website, as the resume chat does?
3. May a subscription answer a product's users, even when each user's seat is their own but the product routes the work?
4. Does stripping API keys to stay on seat usage (cli_runner.rs:285) raise any issue?
5. If KEEL ships this, who is responsible: KEEL or the seat owner?

## Memory systems

| System | Repo | Stack | Holds | Status |
|---|---|---|---|---|
| Velatis agent memory | medium [private] | Postgres, pgvector, LangChain | Namespaced notes and facts | Production code |
| Art pipeline state | medium [private] | LangGraph, Postgres checkpointer | Graph runs, not long-term memory | Production code |
| Agorix agent memory | agorix-discord [private] | Postgres, pgvector, no LangChain | Scoped memories | Production code |
| KEEL desktop memory | keel-sdk (public) | SQLite, LangChain for direct API only | Reviewed creator notes | Current |
| Lemonstand gateway | lemonstand [private] | @langchain/core | Shared log plus CLI resume | Local-first |

- **Velatis.** One row per namespace, notes capped at 200 (medium/src/server/agent/memory/index.ts:8-13). Old notes get summarized (memory/consolidate.ts:8-11). Vector recall (memory/embeddings.ts:7-15). Dependencies: medium/package.json:165-169, 195.
- **Art graph.** `PostgresSaver` (medium/src/server/readings/art-project/pipeline/checkpointer.ts:3, 14). Chat uses `createAgent` (medium/src/server/agent/graph.ts:233).
- **Agorix.** Everything goes through writeMemory and readMemories (packages/agent/src/memory.ts:23-33, 72, 173). semanticSearch at :284. pgvector with a cosine fallback (packages/db/drizzle/0129_agent_memory_pgvector.sql:3-6). This has the cleanest ownership: scope, owner, visibility.
- **KEEL desktop.** Max 200 notes (keel-sdk/apps/desktop/src/workspace.mjs:51). Word match, top 8 (src/agent-context.mjs:59). The assistant proposes; the creator applies (src/agent-tools.mjs:159-163). LangChain runs only on direct API chats (src/agent-providers.mjs:45-57).
- **Lemonstand.** A shared log bootstraps any agent, then each CLI resumes its own session (apps/ai-gateway/README.md:17-28).
No Mem0, Letta, Zep, LlamaIndex, Chroma, Qdrant or LanceDB in any manifest I searched.
Weft, keel-engine and keel-site have no LangChain or LangGraph dependency in the manifests searched.

## Weft: how it is agent-friendly (idea only) [private]
No form is taken from it. Status is planning, with built packages (weft/README.md:9).
- Agent mistakes become compile errors with a stable code, a reason and a fix (weft/docs/PLAN.md:35).
- Measure first: hidden tests grade agent errors across frameworks (weft/evals/README.md:3-5).
- A small AGENTS.md index, `check --json`, and an MCP server (PLAN.md:736-738).
- One control surface: CLI, MCP and in-page are the same (PLAN.md:832-833).

## How the editor should plug in
1. **Own seat, local tools.** The harness spawns `claude` or `codex` directly. No bridge. keel-sdk/apps/desktop/src/providers.mjs:76 already does this with tools off and an exact allowlist. Copy that.
2. **Serve Studio.** The editor acts as a bridge: pair as `keel-editor` with `bridge:serve`, poll, run, post. Today the desktop asks only for three other scopes (studio-link.mjs:13). It saves `bridge_queue` but does not use it (studio-link.mjs:195-199).
3. **Ask a remote seat.** The editor sends a turn to someone's bridge. Keep tools local and treat the bridge as a planner, as Agorix does (README.md:18-21). This role needs the most new work.
Keep the key in the OS keychain, as studio-link.mjs does (:5-8). Do not call `/chat` on the daemon: its pairing needs a site-signed plan the editor cannot get.

## What would need adding
**Studio [private].**
- An agent-key ask route and a new scope, such as `bridge:ask`.
- Pass requireExactModel and effort through the queue.
- A job per model turn: messages and tool schemas in, structured reply out.
- A usage rollup and read route. Key refresh before the 30-day end.
- Sharing, only after the terms answer: a grant table like `codex_grants`, with budget and capability tags.
**Daemon [private].**
- Streaming (PLAN.md:109). Today's result is one final text.
- Tools off and a sandbox on every relayed rung.
- Pairing checks on `/usage` and `/config-push`.
- Provider cap parking, copied from Agorix.
- A decision on Claude for Agorix-style sharing, or Agorix stays Codex-only.
- A public install path, or a relay built into the editor. License and repo need an owner decision.
**Editor.**
- Connection page: which seat, who pays, what is shared, budget left.
- A clear notice that a prompt runs on another person's machine and they can read it.
- Local history for every remote turn: model, tokens, accuracy.
**Memory.** Keep reviewed SQLite notes. Add Agorix-style namespace and scope. Add vector recall only when word match is measured to fail. Use the Lemonstand log-plus-resume idea when switching agents. LangGraph is not needed unless a durable multi-step job appears.

## Searched
Package names, directory names, docs and manifests across all repos, skipping node_modules, build output, git worktrees and `wt/`. `tools-ext` holds only SameBoy. `weft-wt`, `pageroll`, `fray` and `reel` gave no bridge hit in the phrase search. `medium/bridge/bridge.toml`, `rictus/alchemy/data/bridge.toml` and `bridge-proof.toml` were not opened; treat them as holding secrets.
