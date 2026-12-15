import {test} from "node:test";
import assert from "node:assert/strict";
import {bindNormalSmoothing,blendHingeNormal} from "../src/joint-normals.ts";

test("inverse hinge normals cancel the blend for any bone share",()=>{
  for (const w of [0,.1,.3,.5,.9,1]) {
    const n=new Float32Array([1,0,0]);
    assert.ok(blendHingeNormal(n,0,0,1,w,.6,.8,1));
    const x=n[0]!,y=n[1]!,z=n[2]!;
    assert.ok(Math.abs(w*x+(1-w)*y)<1e-6);
    assert.ok(Math.abs((w*y-(1-w)*x)*4-3*z)<1e-6);
    assert.ok(Math.abs(Math.hypot(...n)-1)<1e-6);
  }
  const n=new Float32Array([1,0,0]);
  assert.equal(blendHingeNormal(n,0,-1,0,.5,1,0,1),false);
  assert.equal(blendHingeNormal(n,0,0,1,.5,0,0,1),false);
  assert.deepEqual([...n],[1,0,0]);
});

test("normal smoothing is order independent and preserves isolated and opposing folds",()=>{
  const patch=[{i:0,row:[1,2],weight:.5},{i:1,row:[0],weight:.5},{i:2,row:[0],weight:1}];
  function run(){
    const v=[[0,.6,.8],[0,0,1],[0,0,-1]];
    bindNormalSmoothing(patch)({
      getX:i=>v[i]![0]!,getY:i=>v[i]![1]!,getZ:i=>v[i]![2]!,
      setXYZ:(i,x,y,z)=>{v[i]=[x,y,z];},
    });
    return v;
  }
  const first=run();
  assert.ok(first[0]![1]!<.5 && first[0]![1]!>.1);
  assert.deepEqual(first[2],[0,0,-1]);
  patch.reverse();
  assert.deepEqual(first,run());
});
