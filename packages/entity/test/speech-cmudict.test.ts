// Exhaustive checks against CMUdict. dev-data is not shipped and may be absent: then these tests skip, saying why.
import { test } from "node:test";
import assert from "node:assert/strict";
import { existsSync, readFileSync } from "node:fs";
import { fileURLToPath } from "node:url";
import { buildExceptions, parseCmudict, sameStressed } from "../src/speech/exceptions.ts";
import { decodeLexPack, encodeLexPack } from "../src/speech/lexpack.ts";
import { sha256Hex } from "../src/speech/loader.ts";
import { coreExceptions, resolveEntry, tableOf } from "../src/speech/pronounce.ts";
import { rulesPronounceStressed } from "../src/speech/rules.ts";
import { FULL_PACK_PIN } from "../src/speech/core-pack.ts";

const DICT = fileURLToPath(new URL("../dev-data/cmudict/cmudict.dict", import.meta.url));
const EXPECTED_SHA = "0x81917843c7f44ce2b094ac63873c2c7a4cf802040792c455ba3ca406891c3d22";
const skip = existsSync(DICT) ? false : `dev-data absent (${DICT}); fetch cmudict.dict per dev-data/cmudict/SOURCE.txt to run`;

test("rules + exceptions pack (d) reproduce CMUdict's first pronunciation for EVERY entry, exactly (stress included)", { skip }, () => {
  const bytes = new Uint8Array(readFileSync(DICT));
  assert.equal(sha256Hex(bytes), EXPECTED_SHA, "dev-data/cmudict/cmudict.dict is the recorded file");
  const dict = parseCmudict(new TextDecoder().decode(bytes));
  assert.equal(dict.size, 126_052);
  const { entries } = buildExceptions(dict);
  for (const width of [6, 8] as const) {
    const pack = encodeLexPack(entries, { width });
    if (width === 8) {
      assert.equal(sha256Hex(pack), FULL_PACK_PIN.sha256, "the shipped tier-2 pin is this pack");
      assert.equal(pack.length, FULL_PACK_PIN.byteLength);
    }
    const table = tableOf(decodeLexPack(pack)); // through the bytes, not the in-memory entries
    const wrong: string[] = [];
    for (const [word, ref] of dict) {
      const e = table.get(word);
      const got = e ? resolveEntry(e) : rulesPronounceStressed(word);
      if (!sameStressed(got, ref) && wrong.push(`${word}: ${got.join(" ")} != ${ref.join(" ")}`) > 20) break;
    }
    assert.deepEqual(wrong, [], `width ${width}`);
  }
});

test("the shipped core pack holds only CMUdict words the rules get wrong, and resolves each one exactly", { skip }, () => {
  const dict = parseCmudict(readFileSync(DICT, "utf8"));
  for (const [word, entry] of coreExceptions()) {
    const ref = dict.get(word);
    assert.ok(ref, `${word} is a CMUdict word`);
    assert.ok(!sameStressed(rulesPronounceStressed(word), ref), `${word} is an exception`);
    assert.ok(sameStressed(resolveEntry(entry), ref), word);
  }
});
