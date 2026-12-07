import { expect, test } from "bun:test";
import { buildRadialContact } from "../src/garment/radial-contact.ts";

test("contact fits the actual square mesh instead of an enclosing circle", () => {
  const p=[-1,0,-1, 1,0,-1, 1,0,1, -1,0,1, -1,2,-1, 1,2,-1, 1,2,1, -1,2,1];
  const q=[0,1,5,0,5,4, 1,2,6,1,6,5, 2,3,7,2,7,6, 3,0,4,3,4,7];
  const radius=buildRadialContact(p,q,{axisZ:0,bottom:.1,top:1.9,rows:16,sectors:32});
  expect(radius(0,1,1)).toBeCloseTo(1,6);
  expect(radius(1,1,1)).toBeCloseTo(Math.sqrt(2),6);
  expect(radius(0,3,1)).toBeUndefined();
});
