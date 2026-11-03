// keel/lit is published as onchain token bytes, and KEEL refuses any network
// locator in those bytes (only the SVG namespace literal is allowed). Comments
// in the TypeScript are minified away, but strings ship: shader text, element
// namespaces. This bundles the package the way it ships and checks every byte.

import assert from "node:assert/strict";
import { test } from "node:test";
import { fileURLToPath } from "node:url";

import { build } from "esbuild";

const ALLOWED = new Set(["http://www.w3.org/2000/svg"]);
const LOCATOR = /\b(?:https?|ipfs|ipns|ar|arweave|web3|keel-onchain|oca-onchain|oca):\/\/[^\s"'`)<>\\]*/giu;

test("the bundled module names no network locator", async () => {
	const result = await build({
		entryPoints: [fileURLToPath(new URL("../src/index.ts", import.meta.url))],
		bundle: true,
		format: "esm",
		target: "es2022",
		platform: "browser",
		minify: true,
		legalComments: "none",
		charset: "ascii",
		write: false,
		logLevel: "silent",
	});
	const text = result.outputFiles.map((file) => file.text).join("\n");
	const found = [...new Set([...text.matchAll(LOCATOR)].map((match) => match[0]))].filter((url) => !ALLOWED.has(url));
	assert.deepEqual(found, []);
});
