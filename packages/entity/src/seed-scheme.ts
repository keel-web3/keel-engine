// The entity's seed schemes. choiceStream(seed, name) -- with no scheme -- is the stable scheme (v2,
// @keel-engine/core/stable-seed): seedStream(seed, "entity").at(name), keyed draws and rendezvous picks, so adding or
// reordering options never moves an existing seed. { scheme: "v1" } is the positional stream every generator
// published before stable seeds; KEEL's own generators draw from it through publishedStream (species.ts), so their
// outputs never move. withSeedScheme("v2", ...) runs one of them as its new, stable revision.
import { SEED_SCHEME_V1, SEED_SCHEME_V2, seedStream, type FieldStream, type SeedScheme } from "@keel-engine/core/stable-seed";
import type { Stream } from "@keel-engine/core";
import { publishedStream, v1Stream, withRevisionStream } from "./species.ts";

export interface ChoiceStreamOptions {
  /**
   * "v2" (the default): the stable scheme. "v1": the positional stream, frozen. "published": what KEEL's shipped
   * generators draw (publishedStream): v1, unless the call runs inside withSeedScheme("v2", ...).
   */
  readonly scheme?: SeedScheme | "published";
  /** v2 only: the seed's reroll epoch (0, the default, is the seed itself). */
  readonly epoch?: number;
  /** v2 only: this field's reroll epoch (0, the default: none). */
  readonly fieldEpoch?: number;
}

/** The scheme KEEL's published generators pass: choiceStream(seed, name, PUBLISHED) is publishedStream(seed, name). */
export const PUBLISHED: ChoiceStreamOptions = Object.freeze({ scheme: "published" });

const stableStream = (seed: unknown, name: string): FieldStream => seedStream(seed, "entity").at(name);

/** A choice's stream. The plain call is the stable scheme (v2); see ChoiceStreamOptions for v1 and rerolls. */
export function choiceStream(seed: unknown, name: string, opts?: ChoiceStreamOptions & { readonly scheme?: typeof SEED_SCHEME_V2 }): FieldStream;
export function choiceStream(seed: unknown, name: string, opts: ChoiceStreamOptions): Stream;
export function choiceStream(seed: unknown, name: string, opts: ChoiceStreamOptions = {}): Stream {
  if (opts.scheme === "published") return publishedStream(seed, name);
  if (opts.scheme === SEED_SCHEME_V1) return v1Stream(seed, name);
  return seedStream(seed, "entity", { epoch: opts.epoch ?? 0 }).at(name, { fieldEpoch: opts.fieldEpoch ?? 0 });
}

/**
 * Run a published generator as its stable revision: inside `run`, every publishedStream draw (KEEL's shipped
 * generators, and choiceStream(..., PUBLISHED)) uses `scheme`. A new revision of an existing generator is
 * withSeedScheme("v2", () => hairOf(seed, ctx)); the old revision (no wrapper) is untouched. Synchronous: the scheme is
 * restored when `run` returns or throws. An explicit { scheme: "v1" } stays v1.
 */
export function withSeedScheme<T>(scheme: SeedScheme, run: () => T): T {
  return withRevisionStream(scheme === SEED_SCHEME_V2 ? stableStream : undefined, run);
}
