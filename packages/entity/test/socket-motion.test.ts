import { expect, test } from "bun:test";
import { compileSocketMotion, compileSocketRig } from "../src/socket-motion.ts";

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

const bind = {p:[0,0,0],axes:[[1,0,0],[0,1,0],[0,0,1]]} as const;

test("a nested control inherits an independently pitched grip and its local travel stop", () => {
  const rig = compileSocketRig([
    {id:"rocker",parent:"case",bind:{...bind,p:[0,0,1]},
      motion:{slide:{axis:[0,0,1],range:[0,.02]}}},
    {id:"case",bind:{...bind,p:[1,0,0]},motion:{rotate:{axis:[1,0,0]}}},
  ]);
  const solved = rig(bind,{case:{rotationRad:Math.PI/2},rocker:{slideM:1}});
  const rocker = solved.get("rocker")!;
  expect(rocker.applied.slideM).toBe(.02);
  expect(rocker.p[0]).toBeCloseTo(1);
  expect(rocker.p[1]).toBeCloseTo(-1.02);
  expect(rocker.p[2]).toBeCloseTo(0);
  expect(rocker.axes[2][1]).toBeCloseTo(-1);
});

test("cannot author missing parents, cycles or mirrored bind frames", () => {
  expect(()=>compileSocketRig([{id:"rocker",parent:"case",bind}])).toThrow("Missing");
  expect(()=>compileSocketRig([{id:"a",parent:"b",bind},{id:"b",parent:"a",bind}])).toThrow("Cyclic");
  expect(()=>compileSocketRig([{id:"sole",bind:{...bind,axes:[[1,0,0],[0,1,0],[0,0,-1]]}}])).toThrow("Invalid");
});
