import {test} from "node:test";
import assert from "node:assert/strict";
import {cameraBlockers,cameraBlocker,Group,Mesh,box,LitMaterial} from "../src/index.ts";
test("camera blockers follow active assemblies and transformed visible geometry",()=>{
  const room=new Group(), wall=cameraBlocker(new Group()), hidden=new Group();
  const panel=new Mesh(box(4,2,.2),new LitMaterial());
  room.position.x=3;room.add(wall);wall.position.z=2;wall.rotation.y=Math.PI/2;wall.add(panel,hidden);
  hidden.visible=false;const remote=panel.clone();remote.position.x=100;hidden.add(remote);
  const [b]=cameraBlockers(room);assert.ok(b);assert.deepEqual(b.c,[3,0,2]);assert.ok(Math.abs(b.h[0]-.1)<1e-5);
  assert.ok(Math.abs(b.h[2]-2)<1e-5);wall.visible=false;assert.equal(cameraBlockers(room).length,0);
});
