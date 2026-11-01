// The second catalog version: every field of keel-engine-module-catalog@1, unchanged, and an envelope per module, which is how a part digest
// and a WASM part reach a release. Browser-safe. catalog/catalog.json stays @1 and stays what `plan` publishes, and an @1 catalog upgrades
// to this with no information lost, so old catalogs keep resolving the same bytes.

import type { EngineCatalog, EngineCatalogEntry } from "./catalog.ts";
import { checkEnvelope, ENVELOPE_SCHEMA } from "./envelope.ts";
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

export function upgradeCatalog(catalog: EngineCatalog): EngineCatalogV2 {
  const { schema: _schema, modules, ...rest } = catalog;
  return { ...rest, schema: ENGINE_CATALOG_V2_SCHEMA, modules: modules.map((m) => ({ ...m, envelope: envelopeOfEntry(m) })) };
}

export const catalogV2Text = (catalog: EngineCatalogV2): string => `${JSON.stringify(catalog, null, 2)}\n`;
