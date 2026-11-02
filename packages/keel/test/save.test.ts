import { strict as assert } from "node:assert";
import { test } from "node:test";
import { decodeSave, encodeSave, pickSlot, saveDigest } from "../src/save.ts";

// The same line as native/platform/test/platform_test.cpp, save.golden.
const golden = "4b5356315a0000000700000003000000066c656467657204000763726564697473000800fbffffffffffffff06646f636b656401080001000000000000000570696c6f7403030041646105636172676f020300010203e91b8d1d";
const bytes = Uint8Array.from(Buffer.from(golden, "hex"));

test("save.reads_what_cpp_writes", () => {
  const save = decodeSave(bytes);
  assert.ok(save);
  assert.equal(save.name, "ledger");
  assert.equal(save.version, 3);
  assert.equal(save.sequence, 7);
  assert.equal(save.fields.get("credits"), -5n);
  assert.equal(save.fields.get("docked"), true);
  assert.equal(save.fields.get("pilot"), "Ada");
  assert.deepEqual(save.fields.get("cargo"), Uint8Array.from([1, 2, 3]));
});

test("save.writes_what_cpp_writes", () => {
  assert.equal(Buffer.from(encodeSave(decodeSave(bytes)!)).toString("hex"), golden);
});

test("save.digest_is_crc32", () => {
  assert.equal(saveDigest(new TextEncoder().encode("123456789")), 0xcbf43926);
});

test("save.damage_refused_and_falls_back", () => {
  for (let i = 0; i < bytes.length; i += 1) {
    const bad = bytes.slice();
    bad[i]! ^= 0x10;
    assert.equal(decodeSave(bad), null, `byte ${i}`);
  }
  const older = encodeSave({ ...decodeSave(bytes)!, sequence: 6 });
  const bad = bytes.slice();
  bad[20]! ^= 0xff;
  const picked = pickSlot([bad, older]);
  assert.equal(picked.fellBack, true);
  assert.equal(picked.save?.sequence, 6);
  assert.equal(pickSlot([bytes, older]).save?.sequence, 7);
  assert.equal(pickSlot([bytes, older]).fellBack, false);
});
