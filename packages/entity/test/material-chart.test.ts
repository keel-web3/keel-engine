import {test} from "node:test";
import assert from "node:assert/strict";
import {bindMaterialChart,remainingPanelEase,panelTension} from "../src/garment/material-chart.ts";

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

test("moving contacts take up ease continuously without folding inward",()=>{
  for(const slack of [.001,.018,.105,.21]){
    for(const compliance of [0,.1,.45,.9,1]){
      let prior=slack;
      for(let mm=0;mm<=550;mm++){
        const d=mm*.001;
        const ease=remainingPanelEase(slack,d,compliance);
        assert.ok(ease>=0 && ease<=slack);
        assert.ok(d+ease>=prior && d+ease-prior<=.001000001);
        prior=d+ease;
      }
    }
  }
  assert.equal(remainingPanelEase(.12,-.1,.3),.12);
  assert.equal(remainingPanelEase(-.01,.2,0),-.01);
  assert.equal(remainingPanelEase(0,.2,.4),0);
  assert.ok(remainingPanelEase(.12,.25,.1)<remainingPanelEase(.12,.25,.6));
});

test("loaded strips share extension on the contour without moving either seam",()=>{
  const balance=panelTension(4);
  for(const w of [0,.25,.75,1]){
    const strip=new Float32Array([7,7,7,0,0,0,0,.1,0,0,1,0,.1,1,0,1,1,0,8,8,8]);
    balance(strip,3,w);
    assert.deepEqual(Array.from(strip.slice(0,6)),[7,7,7,0,0,0]);
    assert.deepEqual(Array.from(strip.slice(-6)),[1,1,0,8,8,8]);
    assert.ok(Math.abs(strip[7]!-(.1+.4*w))<1e-6);
    assert.ok(Math.abs(strip[12]!-(.1+.4*w))<1e-6);
    assert.equal(strip[6],0);assert.equal(strip[13],1);
  }
  const flat=new Float32Array(15);
  balance(flat,0,1);assert.ok(flat.every(v=>v===0));
});
