// Portrait -> recipe (CATALOGUE.md §8): classify per taxonomy node and gather the nearest recipes as defaults, fit the
// primitives that make the person themselves, validate, render through the engine, compare render and portrait per
// region with an AI critic, refine, and hand a keel.character@1 document plus a provenance report to a human. Never a
// mint. All model work goes through the owner's Rust bridge (POST /chat on loopback, CLI seats), never an API key;
// tests and the viewer run on recorded fixtures. The photo never enters the document, a stage key or the provenance:
// only image paths travel, to the local bridge, and the host deletes them when the retention policy says.
import type { Catalogue } from "./registry.ts";
import { canonical, clampValue, hashHex, validateValue } from "./registry.ts";
import type { CharacterDoc, Frame, Value } from "./types.ts";

// ---------------------------------------------------------------- transport

export interface ChatRequest {
  /** which pipeline step and target ("classify", "fit:face", "critic:2") */
  readonly step: string;
  readonly prompt: string;
  /** absolute image paths on this machine (the bridge reads them) */
  readonly images: readonly string[];
  /** content ids of the images (the host hashes them); fixtures key on these, never on pixels */
  readonly imageIds: readonly string[];
}
export type Transport = (req: ChatRequest) => Promise<string>;

export const BRIDGE_ROUTE = "crucible:claude55:high";

/** The owner's Rust bridge: POST /chat with a same-origin Origin header (local pairing). */
export function bridgeTransport({ url = "http://127.0.0.1:8793", modelId = BRIDGE_ROUTE, fetchImpl = globalThis.fetch }: { url?: string; modelId?: string; fetchImpl?: typeof fetch } = {}): Transport {
  return async (req) => {
    const res = await fetchImpl(`${url}/chat`, { method: "POST", headers: { "content-type": "application/json", origin: url }, body: JSON.stringify({ prompt: req.prompt, modelId, images: req.images }) });
    const j = (await res.json()) as { text?: string; error?: string };
    if (!res.ok || j.error || typeof j.text !== "string") throw new Error(`bridge ${res.status}: ${j.error ?? "no text"}`);
    return j.text;
  };
}

/** The fixture key: step + the images it looked at (not the prompt: wording can improve without re-recording). */
export const fixtureKey = (req: Pick<ChatRequest, "step" | "imageIds">): string => `${req.step}|${hashHex(canonical(req.imageIds), 12)}`;
export interface Fixture { readonly key: string; readonly step: string; readonly prompt: string; readonly text: string; readonly route: string; readonly recordedBy: string }
/** Answers from recorded replies; a missing key is an error that names it (record it through the bridge). */
export function fixtureTransport(fixtures: readonly Fixture[]): Transport {
  const by = new Map(fixtures.map((f) => [f.key, f]));
  return async (req) => { const f = by.get(fixtureKey(req)); if (!f) throw new Error(`no recorded reply for ${fixtureKey(req)} (${req.step})`); return f.text; };
}
/** Wraps a live transport and records every reply (the host writes `log` to a fixture file). */
export function recordingTransport(live: Transport, log: Fixture[], route = BRIDGE_ROUTE, recordedBy = "bridge"): Transport {
  return async (req) => { const text = await live(req); log.push({ key: fixtureKey(req), step: req.step, prompt: req.prompt, text, route, recordedBy }); return text; };
}

/** The first balanced {...} in a model's reply, parsed. */
export function extractJson(text: string): unknown {
  const s = text.indexOf("{");
  if (s < 0) throw new Error("no JSON object in the reply");
  let depth = 0, inStr = false, esc = false;
  for (let i = s; i < text.length; i++) {
    const c = text[i]!;
    if (inStr) { if (esc) esc = false; else if (c === "\\") esc = true; else if (c === '"') inStr = false; continue; }
    if (c === '"') inStr = true; else if (c === "{") depth++; else if (c === "}" && --depth === 0) return JSON.parse(text.slice(s, i + 1));
  }
  throw new Error("unbalanced JSON in the reply");
}

// ---------------------------------------------------------------- prompts (the catalogue is the model's whole vocabulary)

const fmtType = (t: import("./types.ts").PrimitiveType): string =>
  t.kind === "number" ? `number ${t.lo}..${t.hi} ${t.unit}` : t.kind === "int" ? `integer ${t.lo}..${t.hi}` : t.kind === "enum" ? `one of ${t.values.join(" | ")}` : t.kind === "rgb" ? "linear RGB [r,g,b] 0..1" : t.kind;

/** Nodes a portrait classifies: picked nodes with live recipes, in taxonomy order. */
export const classifiableNodes = (cat: Catalogue) => cat.nodes.filter((n) => n.pick === "one" && cat.recipesOf(n.id).some((r) => r.status === "live"));

export function classifyPrompt(cat: Catalogue, frame: Frame, notes: string, nodes = classifiableNodes(cat)): string {
  const lines = [
    "You are classifying a person's portrait against a character catalogue. For each category below, choose the ONE recipe whose visual features best match the person (or null where the category allows none and nothing applies). Judge only what is visible; if a category is not visible, answer null with confidence 0.",
    `Body frame: ${frame === "f" ? "f (narrower shoulders, fuller hips)" : "m (broader shoulders)"}. Buyer notes: ${notes || "(none)"}.`,
    'Reply with one JSON object: {"picks": {"<category id>": {"recipe": "<recipe id>" | null, "confidence": 0..1, "evidence": "<what you saw>"}}}',
    "",
  ];
  for (const n of nodes) {
    lines.push(`## ${n.id}: ${n.title}${n.optional ? " (may be null)" : ""}`, `${n.description} Look for: ${n.features.join("; ")}.`);
    for (const r of cat.recipesOf(n.id).filter((r) => r.status === "live")) lines.push(`- ${r.id}: ${r.description}${r.features.length ? ` [${r.features.join("; ")}]` : ""}`);
    lines.push("");
  }
  return lines.join("\n");
}

/** Core primitives a portrait fits (visible at 128 px or better), grouped by node, with the picked defaults. */
export function fitTargets(cat: Catalogue, values: ReadonlyMap<string, Value>) {
  return cat.primitives.filter((p) => p.tier === "core" && p.status !== "draft" && p.vis128 !== "none" && p.type.kind !== "json" && p.type.kind !== "present" && (!p.when || values.get(p.when.path) === p.when.eq || p.when.eq === undefined));
}
export function fitPrompt(cat: Catalogue, values: ReadonlyMap<string, Value>, notes: string): string {
  const lines = [
    "You are fitting a character to a person's portrait. The character already has catalogue defaults (shown as `now`). For each field, give the value that makes the character look like THIS person, within its range, or omit the field to keep the default. Measure, don't flatter. Units and directions are in each description.",
    `Buyer notes: ${notes || "(none)"}.`,
    'Reply with one JSON object: {"values": {"<field id>": {"value": <value>, "confidence": 0..1}}}',
    "",
  ];
  let node = "";
  for (const p of fitTargets(cat, values)) {
    if (p.node !== node) { node = p.node; lines.push(`## ${node}: ${cat.node(node)?.title ?? ""}`); }
    lines.push(`- ${p.id} (${fmtType(p.type)}; now ${JSON.stringify(values.get(p.id) ?? null)}): ${p.description}`);
  }
  return lines.join("\n");
}
export function criticPrompt(cat: Catalogue, regions: readonly string[], values: ReadonlyMap<string, Value>): string {
  const lines = [
    "Compare the RENDER images (the last ones) with the PORTRAIT images (the first ones), region by region. Score each region 0..10 for likeness (7 = recognisably the same person's feature). For any region under 7, say what differs and give corrected values for the listed fields.",
    'Reply with one JSON object: {"regions": {"<region id>": {"score": 0..10, "issues": ["..."], "adjust": {"<field id>": <value>}}}}',
    "",
  ];
  for (const r of regions) {
    lines.push(`## ${r}: ${cat.node(r)?.description ?? ""}`);
    for (const p of fitTargets(cat, values).filter((p) => p.node === r || p.node.startsWith(r + "."))) lines.push(`- ${p.id} (${fmtType(p.type)}; now ${JSON.stringify(values.get(p.id) ?? null)})`);
  }
  return lines.join("\n");
}

// ---------------------------------------------------------------- the run

export type Retention = { readonly mode: "until-approval" } | { readonly mode: "days"; readonly days: number };
/** Is the commission's photo directory due for deletion? (pure: the host passes the clock) */
export function retentionDue(policy: Retention, startedMs: number, nowMs: number, approved: boolean): boolean {
  return policy.mode === "until-approval" ? approved : nowMs - startedMs >= policy.days * 86400000;
}

export interface PortraitInput {
  readonly images: readonly string[];
  readonly imageIds: readonly string[];
  readonly notes?: string;
  readonly frame: Frame;
  /** fills what the person doesn't decide (outfit, idle...): "variances galore"; null keeps only what the portrait set */
  readonly seed: string | null;
}
export interface PortraitOptions {
  readonly cat: Catalogue;
  readonly transport: Transport;
  /** renders a document through the engine; returns image paths and their content ids */
  readonly render: (doc: CharacterDoc) => Promise<{ images: readonly string[]; imageIds: readonly string[] }>;
  readonly engine: string;
  readonly route?: string;
  readonly retention: Retention;
  readonly maxRounds?: number;
  /** the critic's pass mark per region */
  readonly pass?: number;
}
export type NodeOrigin = "default" | "tuned" | "fitted" | "seeded";
export interface NodeProvenance {
  readonly node: string;
  readonly origin: NodeOrigin;
  readonly recipe: string | null;
  readonly confidence: number | null;
  readonly evidence: string | null;
  readonly tuned: readonly string[];
  readonly criticScore: number | null;
  readonly criticIssues: readonly string[];
}
export interface PortraitResult {
  readonly doc: CharacterDoc;
  readonly status: "awaiting-approval" | "approved" | "rejected";
  readonly approvedBy?: string;
  readonly provenance: {
    readonly catalogue: string; readonly engine: string; readonly route: string; readonly images: number; readonly retention: Retention;
    readonly rounds: number; readonly nodes: readonly NodeProvenance[]; readonly issues: readonly string[]; readonly log: readonly string[];
  };
}

export async function runPortrait(input: PortraitInput, o: PortraitOptions): Promise<PortraitResult> {
  const { cat } = o, log: string[] = [], issues: string[] = [];
  const pass = o.pass ?? 7, maxRounds = o.maxRounds ?? 3;
  const ask = async (step: string, prompt: string, images: readonly string[], imageIds: readonly string[]) => {
    const text = await o.transport({ step, prompt, images, imageIds });
    try { return extractJson(text) as Record<string, unknown>; }
    catch (e) { issues.push(`${step}: ${(e as Error).message}`); return {}; }
  };
  // 1. classify
  const cls = (await ask("classify", classifyPrompt(cat, input.frame, input.notes ?? ""), input.images, input.imageIds)).picks as Record<string, { recipe: string | null; confidence: number; evidence: string }> | undefined ?? {};
  const picks: Record<string, string | null> = {};
  const why = new Map<string, { recipe: string | null; confidence: number; evidence: string }>();
  for (const [node, c] of Object.entries(cls)) {
    const n = cat.node(node);
    if (!n || n.pick !== "one") { issues.push(`classify: no pickable node ${node}`); continue; }
    if (c.recipe !== null && !cat.recipe(c.recipe)) { issues.push(`classify: ${node}: no recipe ${c.recipe}`); continue; }
    if ((c.confidence ?? 0) < 0.35 && c.recipe !== null) { why.set(node, c); log.push(`classify ${node}: ${c.recipe} at ${c.confidence} is too unsure: left to the seed`); continue; }
    if (c.recipe === null && !n.optional) continue;
    picks[node] = c.recipe === null ? null : `${cat.recipe(c.recipe)!.id}@${cat.recipe(c.recipe)!.version}`; why.set(node, c);
  }
  let doc: CharacterDoc = { schema: "keel.character@1", engine: o.engine, catalogue: cat.hash, frame: input.frame, seed: input.seed, picks, overrides: {} };
  // 2. fit
  const overrides: Record<string, Value> = {};
  const applyValues = (vals: Record<string, unknown>, from: string) => {
    for (const [id, raw] of Object.entries(vals)) {
      const p = cat.primitive(id);
      if (!p) { issues.push(`${from}: no primitive ${id}`); continue; }
      const v = (raw !== null && typeof raw === "object" && !Array.isArray(raw) && "value" in (raw as object) ? (raw as { value: Value }).value : raw) as Value;
      const c = clampValue(p, v);
      if (validateValue(p, c)) { issues.push(`${from}: ${id}: ${validateValue(p, c)}`); continue; }
      if (c !== v) log.push(`${from}: ${id} clamped into range`);
      overrides[id] = c;
    }
  };
  const fitted = (await ask("fit", fitPrompt(cat, cat.resolve(doc).values, input.notes ?? ""), input.images, input.imageIds)).values as Record<string, unknown> | undefined ?? {};
  applyValues(fitted, "fit");
  doc = { ...doc, overrides: { ...overrides } };
  // 3..6 validate, render, critic, refine
  const regions = [...new Set(fitTargets(cat, cat.resolve(doc).values).map((p) => p.node))];
  let scores: Record<string, { score: number; issues?: string[]; adjust?: Record<string, unknown> }> = {};
  let rounds = 0;
  for (; rounds < maxRounds; rounds++) {
    const r = cat.resolve(doc);
    for (const i of r.issues) if (i.level === "error") issues.push(`validate: ${i.where}: ${i.message}`);
    const shot = await o.render(doc);
    scores = ((await ask(`critic:${rounds}`, criticPrompt(cat, regions, r.values), [...input.images, ...shot.images], [...input.imageIds, ...shot.imageIds])).regions ?? {}) as typeof scores;
    const low = Object.entries(scores).filter(([, s]) => s.score < pass);
    log.push(`round ${rounds}: ${Object.entries(scores).map(([k, s]) => `${k} ${s.score}`).join(", ")}`);
    if (!low.length) { rounds++; break; }
    const before = canonical(overrides);
    for (const [, s] of low) applyValues(s.adjust ?? {}, `critic:${rounds}`);
    if (canonical(overrides) === before) { rounds++; log.push("critic suggested nothing new: stop"); break; }
    doc = { ...doc, overrides: { ...overrides } };
  }
  // 7. provenance
  const nodes: NodeProvenance[] = [];
  const final = cat.resolve(doc);
  for (const n of cat.nodes) {
    const tuned = Object.keys(doc.overrides).filter((k) => cat.primitive(k)?.node === n.id || (doc.picks[n.id] && cat.expand(doc.picks[n.id]!).some(([p]) => p === k)));
    const picked = n.id in doc.picks;
    if (!picked && !tuned.length && n.pick === "none") continue;
    const c = why.get(n.id);
    const sc = scores[n.id] ?? scores[n.parent ?? ""];
    const origin: NodeOrigin = picked ? (tuned.length ? "tuned" : "default") : tuned.length ? "fitted" : "seeded";
    if (n.pick === "none" && !tuned.length) continue;
    nodes.push({ node: n.id, origin, recipe: doc.picks[n.id] ?? final.picks[n.id] ?? null, confidence: c?.confidence ?? null, evidence: c?.evidence ?? null, tuned, criticScore: sc?.score ?? null, criticIssues: sc?.issues ?? [] });
  }
  return { doc, status: "awaiting-approval", provenance: { catalogue: cat.hash, engine: o.engine, route: o.route ?? BRIDGE_ROUTE, images: input.images.length, retention: o.retention, rounds, nodes, issues, log } };
}

/** A human approves (or rejects) the result; only an approved result is mintable. */
export const approve = (r: PortraitResult, approver: string, ok = true): PortraitResult => ({ ...r, status: ok ? "approved" : "rejected", approvedBy: approver });
export const mintable = (r: PortraitResult): boolean => r.status === "approved";
