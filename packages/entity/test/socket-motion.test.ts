import { expect, test } from "bun:test";
import { compileSocketMotion } from "../src/socket-motion.ts";

const parent = { p: [2, 3, 4], axes: [[0, 0, -1], [0, 1, 0], [1, 0, 0]] } as const;
test("a rotating and sliding child inherits the solved parent's orientation and independent stops", () => {
  const motion = compileSocketMotion({ slide: { axis: [0, 3, 0], range: [0, .2] }, rotate: { axis: [1, 0, 0] } });
  const result = motion(parent, [0, -1, 0], { slideM: 1, rotationRad: Math.PI / 2 });
  expect(result.requested.slideM).toBe(1);
  expect(result.applied.slideM).toBe(.2);
  expect(result.applied.rotationRad).toBe(Math.PI / 2);
  expect(result.p[0]).toBeCloseTo(1);
  expect(result.p[1]).toBeCloseTo(3.2);
  expect(result.p[2]).toBeCloseTo(4);
  expect(result.axes[1][0]).toBeCloseTo(1);
});

test("a translation-only child locks rotation while remaining attached to the moving parent", () => {
  const motion = compileSocketMotion({ slide: { axis: [0, 1, 0] } });
  const result = motion(parent, [0, 0, 0], { slideM: 2, rotationRad: 1 });
  expect(result.p).toEqual([2, 5, 4]);
  expect(result.applied).toEqual({ slideM: 2, rotationRad: 0 });
});

test("named motion can drive separate ratios and stops, with a specific override", () => {
  const motion = compileSocketMotion({
    slide: { axis: [0, 1, 0], source: { name: "door", scale: .2 }, range: [0, .1] },
    rotate: { axis: [1, 0, 0], source: { name: "door", scale: .5, bias: -.05 } },
  });
  const result = motion(parent, [0, 0, 0], { signals: { door: 1 } });
  expect(result.requested).toEqual({ slideM: .2, rotationRad: .45 });
  expect(result.applied).toEqual({ slideM: .1, rotationRad: .45 });
  expect(motion(parent, [0, 0, 0], { signals: { door: 1 }, rotationRad: .1 }).applied.rotationRad).toBe(.1);
  expect(() => motion(parent, [0, 0, 0])).toThrow("Missing socket drive signal");
});
