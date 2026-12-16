import {test} from "node:test";
import assert from "node:assert/strict";
import {soleInset,writeSoleFootprint} from "../src/footprint.ts";

test("rocking a shoe preserves the grounded end and drops the high end",()=>{
 const out=new Float32Array(6).fill(9);
 for(let i=0;i<=160;i++){
   const h=i/1000;
   writeSoleFootprint(out,1,[0,2+h,0],[.15,2,.20],2);
   assert.equal(out[0],9);assert.equal(out[5],9);
   assert.equal(out[3],Math.fround(.15));assert.equal(out[4],Math.fround(.2));
   assert.ok(out[1]!>=0&&out[1]!<out[3]!);
   assert.ok(Math.abs(soleInset(h,0,0)-soleInset(h-.001,0,0))<.013);
   writeSoleFootprint(out,1,[.15,2,.2],[0,2+h,0],2);
   assert.equal(out[1],Math.fround(.15));
   if(h>.13)assert.ok(out[4]!>.19);
 }
 assert.equal(soleInset(.3,.3,0),0);
 assert.equal(soleInset(.004,-.008,0),0);
});
