import { expect, test } from "bun:test";
import { buildRadialContact, buildRadialRibbonContact } from "../src/garment/radial-contact.ts";

test("contact fits the actual square mesh instead of an enclosing circle", () => {
  const p=[-1,0,-1, 1,0,-1, 1,0,1, -1,0,1, -1,2,-1, 1,2,-1, 1,2,1, -1,2,1];
  const q=[0,1,5,0,5,4, 1,2,6,1,6,5, 2,3,7,2,7,6, 3,0,4,3,4,7];
  const radius=buildRadialContact(p,q,{axisZ:0,bottom:.1,top:1.9,rows:16,sectors:32});
  expect(radius(0,1,1)).toBeCloseTo(1,6);
  expect(radius(1,1,1)).toBeCloseTo(Math.sqrt(2),6);
  expect(radius(0,3,1)).toBeUndefined();
});

test("a clothing ribbon catches on its profile without filling the open collar", () => {
  const profile = Float32Array.from(Array.from({length: 16}, () => [.053, .0, .05, .01]).flat());
  const distance = buildRadialRibbonContact(profile,16,2,0,.002);
  expect(distance(.05,.01,0)).toBeCloseTo(-.001,6);
  expect(distance(0,.01,-.05)).toBeCloseTo(-.001,6);
  expect(distance(0,.01,0)).toBeGreaterThan(.045);
  expect(distance(0,.025,.05)).toBeGreaterThan(.013);
  expect(distance.heightAt(0,-.0515)).toBeCloseTo(.006,6);
  expect(distance.heightAt(0,-.045)).toBe(-Infinity);
  const over = buildRadialRibbonContact(profile,16,2,0,.002,.006);
  expect(over(0,.007,-.047)).toBeLessThan(0);
  expect(over(0,.015,-.047)).toBeGreaterThan(.004);
  expect(over(0,.007,-.065)).toBeGreaterThan(.01);
});
