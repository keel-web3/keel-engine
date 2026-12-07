import { readFileSync, writeFileSync } from "node:fs";
import { calibrateFitRange, type FitRangeOptions, type FitRangeSample } from "../packages/entity/src/fit-range.ts";

interface Input extends FitRangeOptions {
  readonly reference: readonly FitRangeSample[];
  readonly validation: readonly FitRangeSample[];
}
const [inputPath, reportPath] = process.argv.slice(2);
if (!inputPath || !reportPath) {
  console.error("Usage: bun tools/calibrate_fit_range.ts reviewed-takes.json fit-range.json");
  process.exit(2);
}
const { reference, validation, ...options }: Input = JSON.parse(readFileSync(inputPath,"utf8"));
const result = calibrateFitRange(reference, validation, options);
writeFileSync(reportPath, JSON.stringify(result,null,2)+"\n");
console.log(`${result.ok ? "PASS" : "RED"} — ${result.referenceViolations.length} reference and ${result.validationViolations.length} validation violations`);
if (!result.ok) process.exitCode=1;
