import {test} from "node:test";
import assert from "node:assert/strict";
import {createInspectionArm,nearPlaneRadius} from "../src/index.ts";
test("a thin wall clears the near plane immediately and removing it restores requested range",()=>{
  const arm=createInspectionArm(),radius=nearPlaneRadius(.1,Math.PI/2,2);
  const pivot=[0,1,0] as const,desired=[0,1,8] as const;
  assert.equal(arm.step({},pivot,[0,1,4],radius,.016)[2],4);
  assert.equal(arm.step({},pivot,desired,radius,.016)[2],8);
  const hit=arm.step({boxes:[{c:[0,1,2],h:[4,2,.01]}]},pivot,desired,radius,.016)[2];
  assert.ok(Math.abs(hit-(1.99-Math.sqrt(.06)))<.002);
  let z=arm.step({},pivot,desired,radius,.016)[2];assert.ok(z>hit&&z<3);
  for(let i=0;i<180;i++){const step=arm.step({},pivot,desired,radius,.016)[2];assert.ok(step>=z&&step<=8);z=step;}
  assert.ok(z>7.99);arm.reset();assert.equal(arm.step({},pivot,[0,1,2],radius,0)[2],2);
});
