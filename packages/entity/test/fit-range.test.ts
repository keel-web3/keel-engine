import { expect, test } from "bun:test";
import { calibrateFitRange } from "../src/fit-range.ts";

const take = (...values: number[]) => values.map((value, tick) => ({ tick, value }));

test("approved motion proposes an envelope while holdout extremes stay visible", () => {
  const result = calibrateFitRange(take(1, 3, 5), take(1.5, 7), { allowance: .5, hardRange: [0, 9] });
  expect(result.proposed).toEqual([.5, 5.5]);
  expect(result.validationViolations).toEqual([{ tick: 1, value: 7, excess: 1.5 }]);
  expect(result.ok).toBe(false);
});

test("physical limits cap measurement allowance and an invalid reference is rejected", () => {
  expect(calibrateFitRange(take(1, 9), take(8), { allowance: 2, hardRange: [0, 10] }).proposed).toEqual([0, 10]);
  const bad = calibrateFitRange(take(-1, 9), take(8), { allowance: 2, hardRange: [0, 10] });
  expect(bad.proposed).toBeNull();
  expect(bad.referenceViolations).toEqual([{ tick: 0, value: -1, excess: 1 }]);
});
