// The second catalog version: every field of keel-engine-module-catalog@1, unchanged, and an envelope per module, which is how a part digest
// and a WASM part reach a release. Browser-safe. catalog/catalog.json stays @1 and stays what `plan` publishes, and an @1 catalog upgrades
// to this with no information lost, so old catalogs keep resolving the same bytes.

import type { EngineCatalog, EngineCatalogEntry } from "./catalog.ts";
import { checkEnvelope, ENVELOPE_SCHEMA, GLUE_PART, KERNELS_PART } from "./envelope.ts";
import type { Envelope } from "./envelope.ts";

export const ENGINE_CATALOG_V2_SCHEMA = "keel-engine-module-catalog@2";
export const ENGINE_CATALOG_V2_FILE = "catalog/catalog-v2.json";

export interface EngineCatalogEntryV2 extends EngineCatalogEntry {
  readonly envelope: Envelope;
}

export interface EngineCatalogV2 extends Omit<EngineCatalog, "schema" | "modules"> {
  readonly schema: typeof ENGINE_CATALOG_V2_SCHEMA;
  readonly modules: readonly EngineCatalogEntryV2[];
}

/** What an @1 entry already says, as an envelope: one JS part, the bytes its receipt binds. */
export function envelopeOfEntry(entry: EngineCatalogEntry): Envelope {
  return checkEnvelope({
    schema: ENVELOPE_SCHEMA,
    id: entry.id,
    version: entry.version,
    contract: { exports: [...entry.provides], vectors: entry.vectors?.sha256 ?? null },
    parts: { js: [{ name: "main", digest: entry.output.digest, bytes: entry.output.byteLength }] },
    sources: { [entry.output.digest]: entry.sourceDigest },
  });
}

/** catalog/parts/index.json: the modules whose WebAssembly form earned its place in the trial. docs/MODULE-TRIAL.md says why each did. */
export const ENGINE_DUAL_FILE = "catalog/parts/index.json";
export const ENGINE_DUAL_SCHEMA = "keel-dual-parts@1";

export interface DualPart { readonly file: string; readonly digest: string; readonly bytes: number }
export interface DualModule {
  readonly id: string;
  /** The exports the kernels replace. Every other export stays the module's JavaScript. */
  readonly kernels: readonly string[];
  readonly wasm: DualPart;
  readonly glue: DualPart;
  /** Digest of every source and flag that built the two. */
  readonly source: string;
}
export interface DualParts { readonly schema: typeof ENGINE_DUAL_SCHEMA; readonly modules: readonly DualModule[] }

/** A js-only envelope with a module's kernels added. The js main part is unchanged, so its catalog entry and its on-chain bytes are too. */
export function dualEnvelope(entry: EngineCatalogEntry, dual: DualModule): Envelope {
  const base = envelopeOfEntry(entry);
  return checkEnvelope({
    ...base,
    parts: {
      js: [...base.parts.js!, { name: GLUE_PART, digest: dual.glue.digest, bytes: dual.glue.bytes }],
      wasm: [{ name: KERNELS_PART, digest: dual.wasm.digest, bytes: dual.wasm.bytes }],
    },
    sources: { ...base.sources, [dual.glue.digest]: dual.source, [dual.wasm.digest]: dual.source },
  });
}

export function upgradeCatalog(catalog: EngineCatalog, duals?: DualParts): EngineCatalogV2 {
  const { schema: _schema, modules, ...rest } = catalog;
  const byId = new Map((duals?.modules ?? []).map((d) => [d.id, d]));
  return { ...rest, schema: ENGINE_CATALOG_V2_SCHEMA, modules: modules.map((m) => { const d = byId.get(m.id); return { ...m, envelope: d ? dualEnvelope(m, d) : envelopeOfEntry(m) }; }) };
}

export const catalogV2Text = (catalog: EngineCatalogV2): string => `${JSON.stringify(catalog, null, 2)}\n`;
