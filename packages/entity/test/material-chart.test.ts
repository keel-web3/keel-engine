import {test} from "node:test";
import assert from "node:assert/strict";
import {bindMaterialChart} from "../src/garment/material-chart.ts";

test("material points stay fixed through panel stretch, translation and flipping",()=>{
 const p=new Float32Array([0,0,0,1,0,0,0,1,0]);
 const n=new Float32Array([0,0,1,0,0,1,0,0,1]);
 const chart=bindMaterialChart(p,n);
 for(let i=0;i<=100;i++){
   p[3]=1+.035*Math.sin(i);p[7]=1+i*.01;n[2]=-1;
   assert.equal(chart[4]!*.25+chart[8]!*.75,.25);
   assert.equal(chart[5]!*.25+chart[9]!*.75,.75);
   assert.equal(chart[3],1);
 }
 assert.throws(()=>bindMaterialChart(p,n.subarray(3)),RangeError);
});
