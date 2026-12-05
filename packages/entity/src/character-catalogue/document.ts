// keel.character@1 as a codec document (@keel-engine/codec): canonical bit encoding (maps sorted by key, exact
// floats through dyn), a schema-id header, and a content address: sha256 of the bytes. The schema is embedded in the
// catalogue's module manifest (module.ts), so a tool decodes a character from the manifest alone.
import { decode, dyn, encode, enumOf, map, named, nullable, sha256, string, struct, toHex, type Infer } from "@keel-engine/codec";
import type { CharacterDoc, Value } from "./types.ts";

export const CHARACTER = named("keel/character", struct({
  engine: string(),
  catalogue: string(),
  frame: enumOf(["f", "m"] as const),
  seed: nullable(string()),
  picks: map(string(), nullable(string())),
  overrides: map(string(), dyn()),
}), { version: 1, doc: "keel.character@1: a character as catalogue recipe picks per taxonomy node, primitive overrides by document path, and a seed for what both leave open; pinned to an engine lock and a catalogue hash." });
export type CharacterRecord = Infer<typeof CHARACTER>;

export function encodeCharacter(doc: CharacterDoc): Uint8Array {
  return encode(CHARACTER, { engine: doc.engine, catalogue: doc.catalogue, frame: doc.frame, seed: doc.seed, picks: doc.picks, overrides: doc.overrides as Record<string, unknown> } as CharacterRecord);
}
export function decodeCharacter(bytes: Uint8Array): CharacterDoc {
  const r = decode(CHARACTER, bytes) as CharacterRecord;
  return { schema: "keel.character@1", engine: r.engine, catalogue: r.catalogue, frame: r.frame as "f" | "m", seed: r.seed, picks: r.picks as Record<string, string | null>, overrides: r.overrides as Record<string, Value> };
}
/** The character's content address: sha256 of its canonical bytes (hex). */
export const characterId = (doc: CharacterDoc): string => toHex(sha256(encodeCharacter(doc)));
