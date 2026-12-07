import { expect, test } from "bun:test";
import { EARTH_LINE_WORLD, lineBendChord, lineTensileCorrection, lineVelocityRetention, resolveFlexibleLine, reviewLineSupport } from "../src/flexible-line.ts";

test("a softer material produces less corrective tension at the same displacement", () => {
  const rigid = resolveFlexibleLine({material:"metal"});
  const soft = resolveFlexibleLine({material:"elastic"});
  const correction = (rigidity: number) => lineTensileCorrection(.01, 210, .02 / rigidity * 120 ** 2, 0);
  expect(correction(rigid.axialRigidityN)).toBeGreaterThan(correction(soft.axialRigidityN));
  expect(lineTensileCorrection(-.01, 210, 1, 0)).toBe(0);
});

test("the scene medium augments per-material drag without changing the recipe", () => {
  const material=resolveFlexibleLine({material:"fibre",massPerM:.008});
  const normal=lineVelocityRetention(material,EARTH_LINE_WORLD,1/120);
  expect(material.massPerM).toBe(.008);
  expect(lineVelocityRetention(material,{gravity:[0,-1.62,0],mediumDragPerS:8},1/120)).toBeLessThan(normal);
  expect(()=>resolveFlexibleLine({material:"elastic",axialRigidityN:0})).toThrow("Invalid");
});

test("an articulated material can round tight folds without fixing its location", () => {
  expect(lineBendChord(.006,0)).toBe(0);
  expect(lineBendChord(.006,.008)).toBeGreaterThan(.010);
  expect(lineBendChord(.006,.008)).toBeLessThan(.012);
});

test("line support review flags both clipping and floating on the drawn layer", () => {
  const samples = [
    { index: 6, surface: "back binding", clearanceM: -.004, maxGapM: .002 },
    { index: 7, surface: "back binding", clearanceM: .009, maxGapM: .002 },
    { index: 8, surface: "free drape", clearanceM: .014 },
  ];
  const review = reviewLineSupport(samples,.0005);
  expect(review.status).toBe("red");
  expect(review.issues.map(i=>[i.index,i.reason])).toEqual([[6,"penetration"],[7,"floating"]]);
  expect(reviewLineSupport([],0).status).toBe("unmeasured");
});
