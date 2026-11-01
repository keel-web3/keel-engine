// A dual module on a host: the module's own JavaScript runs, and its kernels replace the exports that earned it. Browser-safe.
// resolveEnvelopeRun has already checked all three parts against their digests by the time they reach here.

import type { ResolvedRun } from "./resolver.ts";

interface Glue {
  startPart(bytes: Uint8Array): Promise<unknown>;
  overrides(kp: unknown, js: Record<string, unknown>): Record<string, unknown>;
}

const moduleUrl = (bytes: Uint8Array) => {
  let text = "";
  for (let i = 0; i < bytes.length; i += 0x8000) text += String.fromCharCode(...bytes.subarray(i, i + 0x8000));
  return `data:text/javascript;base64,${btoa(text)}`;
};

/** The module's api with its kernels in place. Only exports the JavaScript already has can change, so a module's surface stays what its contract says. */
export async function startKernels<Api extends Record<string, unknown>>(run: ResolvedRun, api: Api): Promise<Api> {
  if (!run.glue || !run.kernels) return api;
  const glue = (await import(moduleUrl(run.glue))) as Glue;
  const made = glue.overrides(await glue.startPart(run.kernels), api);
  for (const name of Object.keys(made)) if (!(name in api)) throw new TypeError(`${run.id}: the glue adds ${name}, which the module doesn't export.`);
  return { ...api, ...made };
}
