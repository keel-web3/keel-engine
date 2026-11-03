// keel/lit ships onchain, where a token's bytes may name no network locator, so
// r180's reference links in shader comments read as plain citations instead
// (fixtures/r180-citations.json). Restoring them recovers r180's exact text for
// the suites that compare against r180 by hash.

import { readFileSync } from "node:fs";

const citations = Object.entries(JSON.parse(readFileSync(new URL("./fixtures/r180-citations.json", import.meta.url), "utf8")) as Record<string, string>)
	.sort(([a], [b]) => b.length - a.length);

export const r180Text = (text: string): string => citations.reduce((out, [citation, url]) => out.replaceAll(citation, url), text);
