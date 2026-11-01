// A cache key, the twin of keel::generate::cache_key: sha256 of canonical JSON over the path without its arguments, the arguments and the
// engine digest. Build reports use it, and the `generate` vectors hold it to the C++. Browser-safe.

import { canonical, sha256 } from "./envelope.ts";

export async function generateKey(path: string, args: Readonly<Record<string, string>>, engine: string): Promise<string> {
  return (await sha256(canonical({ args, engine, path }))).slice(2);
}
