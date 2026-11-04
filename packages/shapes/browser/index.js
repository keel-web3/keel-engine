// Generated from packages/shapes/src/index.ts by packages/shapes/tools/browser.mjs. Do not edit.
// Every primitive shape, defined once (docs/SHAPES.md): its parameters, a signed distance, triangles at any detail and
// solids. Generators reach for one where a plain shape is the right part; their own builders (leaves, blades, bodies)
// stay theirs.
export { SHAPES, shape, shapeParams, shapeSchema } from "./catalog.js";
                                                                                    
export { boundsOf, createShapeCache, detailFor, facetPoints, mergeMeshes, meshOf, paramsOf, quatOf, rotate, sdfOf } from "./compose.js";
                                                                                                              
export { DETAIL_SIDES, MAX_DETAIL, MeshBuilder, arc, extrude, line, parametric, revolve, roundedBox, sidesAt, sidesPart, sweep, triangulate } from "./mesh.js";
                                                                            
export { facetMesh, movedPoints, reachOf, weld } from "./facets.js";
                                                             
export { checkNode } from "./check.js";
                                            
export { surfaceNets } from "./nets.js";
                                       
export * as sdf from "./sdf.js";
export { fill, solidsOf, voxelBoxes } from "./solid.js";
                                                      
