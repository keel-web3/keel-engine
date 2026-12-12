// Writes test/fixtures/stable-seed-vectors.json, the golden vectors the JS tests and the Foundry tests
// (contracts/test/StableSeed.t.sol) both check: node packages/core/tools/stable-seed-vectors.ts
import { writeFileSync } from "node:fs";
import { stableSeedVectors } from "../test/stable-seed-vectors.ts";

writeFileSync(new URL("../test/fixtures/stable-seed-vectors.json", import.meta.url), JSON.stringify(stableSeedVectors(), null, 1) + "\n");
