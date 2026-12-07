import { expect, test } from "bun:test";
import { settlePinnedFabric } from "../src/garment/pinned-fabric.ts";

test("gravity pulls free fabric to the signed support and keeps the seam pinned", () => {
  const p=new Float64Array([-.05,.01,0, .05,.01,0, 0,.004,.08]);
  const bind=p.slice(), triangles=[0,1,2];
  settlePinnedFabric(p,triangles,{world:{gravity:[0,-9.81,0]},mobility:[0,0,1],
    shell:(_x,y)=>y,clearanceM:.001,stiffness:.72,maxTravelM:.012});
  expect([...p.slice(0,6)]).toEqual([...bind.slice(0,6)]);
  expect(p[7]).toBeCloseTo(.001,5);
  const zero=bind.slice();
  settlePinnedFabric(zero,triangles,{world:{gravity:[0,0,0]},mobility:[0,0,1],
    shell:(_x,y)=>y,clearanceM:.001,stiffness:.72,maxTravelM:.012});
  expect([...zero]).toEqual([...bind]);
});
