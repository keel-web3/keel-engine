import type { Node } from "../core/Node.ts";
import { Box3 } from "../math/Box3.ts";
import type { Mesh } from "./Mesh.ts";

export interface CameraBlockerBox { c: [number,number,number]; h: [number,number,number] }

/** Tag a solid mesh or an assembly to contribute one conservative world AABB to an inspection camera. */
export function cameraBlocker<T extends Node>(node:T):T {
  node.userData.cameraBlocker=true;
  return node;
}

/** Snapshot after posing the scene. Hidden descendants contribute no volume. Adjacent tagged assemblies
 * remain separate so an open passage between two solids stays open. Compatible with CameraWorld.boxes. */
export function cameraBlockers(root:Node):CameraBlockerBox[] {
  root.updateWorldMatrix(true,true);
  const boxes:CameraBlockerBox[]=[], piece=new Box3();
  function collect(node:Node){
    if(!node.visible)return;
    if(!node.userData.cameraBlocker){for(const child of node.children)collect(child);return;}
    const bounds=new Box3();
    node.traverseVisible(child=>{
      const mesh=child as Mesh;
      if(!mesh.isMesh)return;
      const source=mesh as Mesh & {boundingBox?:Box3|null;computeBoundingBox?:()=>void};
      if(source.boundingBox===null)source.computeBoundingBox?.();
      if(!source.boundingBox&&!mesh.geometry.boundingBox)mesh.geometry.computeBoundingBox();
      const box=source.boundingBox??mesh.geometry.boundingBox;
      if(box)bounds.union(piece.copy(box).applyMatrix4(mesh.matrixWorld));
    });
    if(bounds.isEmpty())return;
    const {min,max}=bounds;
    boxes.push({c:[(min.x+max.x)/2,(min.y+max.y)/2,(min.z+max.z)/2],h:[(max.x-min.x)/2,(max.y-min.y)/2,(max.z-min.z)/2]});
  }
  collect(root);
  return boxes;
}
