import { expect, test } from "bun:test";
import { auditGarmentCoverage, fitGarmentNormalClearance } from "../src/garment/coverage-audit.ts";
import { measureShellChannel, shellFromMesh } from "../src/contact-layers.ts";
import { bindingEdges, fitSeamUnderBinding } from "../src/garment/coverage-edge.ts";

const recipe = { id: "test.solid-cloth", edgeInset: .001, minClearance: .0005, search: .025 };
const triangle = (x: number, z: number) => [x, 0, z, x + .03, 0, z, x, .03, z];
const body = [...triangle(0, 0), ...triangle(.05, 0), ...triangle(.10, 0), ...triangle(.15, 0), ...triangle(.20, 0)];
const patternDistance = [...Array(12).fill(.008), ...Array(3).fill(-.008)];

test("the fitter lifts through the paired normal and preserves two tangential components", () => {
  const fit = fitGarmentNormalClearance([1, 2, 3], [.023, -.03, -.002], [0, 0, 1], .006);
  expect(fit.slice(0, 2)).toEqual([1.023, 1.97]);
  expect(fit[2]).toBeCloseTo(3.006, 12);
  expect(fitGarmentNormalClearance([1, 2, 3], [0, 0, .01], [0, 0, 1], .006)).toEqual([1, 2, 3.01]);
});

test("reproducibly separates absent cloth, penetration, shallow spacing and deliberate openings", () => {
  const fabric = [...triangle(0, .004), ...triangle(.05, -.003), ...triangle(.1, .0002)];
  const report = auditGarmentCoverage(recipe, { body, fabric, patternDistance });
  expect(report.status).toBe("fail");
  expect(report.tested).toBe(16);
  expect(report.open).toBe(4);
  expect(report.counts).toEqual({ "missing-fabric": 4, "body-outside-fabric": 4, "insufficient-clearance": 4 });
  expect(report.minClearance).toBeCloseTo(-.003, 5);
  expect(report.witnesses.every(sample => sample.patternDistance > .001)).toBe(true);
  expect(auditGarmentCoverage(recipe, { body, fabric, patternDistance })).toEqual(report);
});

test("expected exposure and cut margins are skipped, and fully covered bodies pass", () => {
  const fabric = [0, .05, .1, .15].flatMap(x => triangle(x, .006));
  const report = auditGarmentCoverage(recipe, { body, fabric, patternDistance });
  expect(report.status).toBe("pass");
  expect(report.tested).toBe(16);
  expect(report.minClearance).toBeCloseTo(.006, 5);
  const thinMargin = auditGarmentCoverage(recipe, { body, fabric: [], patternDistance: Array(15).fill(.0003) });
  expect(thinMargin.status).toBe("no-coverage-samples");
  expect(thinMargin.edgeSkipped).toBe(20);
});

test("a posed channel has real space between facing contours", () => {
  const wall = (x: number, facing: number) => facing > 0
    ? [x, -.03, -.03, x, .03, -.03, x, -.03, .03]
    : [x, -.03, -.03, x, -.03, .03, x, .03, -.03];
  const left = wall(-.018, 1), right = wall(.022, -1);
  const options = { thickness: .10, cell: .1, openRims: "face-sign" as const };
  const measure = (triangles: number[]) => measureShellChannel(shellFromMesh(triangles, options),
    [0, -.005, -.005], [1, 0, 0], .10);
  expect(measure([...left, ...right]).status).toBe("open");
  expect(measure([...left, ...right]).width).toBeCloseTo(.040, 5);
  expect(measure([...left, ...wall(.008, 1), ...right]).status).toBe("blocked");
  expect(measure(left).status).toBe("unbounded");
});

test("seam placement uses the open sewn hem and limits its adjustment", () => {
  const edges = bindingEdges([0, 1, 2, 1, 3, 2], vertex => vertex >= 2);
  const positions = [[0, 0, 0], [.05, 0, 0], [0, .05, 0], [.05, .05, 0]] as const;
  expect(edges.length).toBe(3);
  expect(edges.every(([a, b]) => !(a === 1 && b === 2))).toBe(true);
  const fit = (y: number) => fitSeamUnderBinding(edges, index => positions[index]!, [.025, y, .002],
    { inset: .004, maxShift: .008 })!;
  expect(fit(-.001).finalInset).toBeCloseTo(.004, 8);
  expect(fit(-.001).point[2]).toBe(.002);
  expect(fit(.006).shift).toBe(0);
  expect(fit(-.020).status).toBe("outside-fit");
});
