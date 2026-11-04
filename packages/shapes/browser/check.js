// Generated from packages/shapes/src/check.ts by packages/shapes/tools/browser.mjs. Do not edit.
// A node from outside (an agent, a file) checked before it's used: every problem at once, each with the path to it
// and a message that says what would be right (the shapes there are, a parameter's keys and range, a point's
// numbers). Building never needs this, since shapeParams bounds what it's given; checking is for the author, who
// should hear that a radius of 40 was not what they got.

import { SHAPES, shape } from "./catalog.js";
                                              
import { facetPoints } from "./compose.js";

                                                                              

const OPS = ["union", "smooth", "cut", "intersect"]         ;
const isObject = (v         )                               => typeof v === "object" && v !== null && !Array.isArray(v);
const finite = (v         )              => typeof v === "number" && Number.isFinite(v);
const vector = (v         , n        )          => Array.isArray(v) && v.length === n && v.every(finite);
const join = (path        , key                 )         => (typeof key === "number" ? `${path}[${String(key)}]` : path ? `${path}.${key}` : key);

/** The problems with a node (a shape or a boolean over parts), deepest first within each part; none means it's sound. */
export function checkNode(input         , path = "")              {
  const errors              = [];
  const fail = (at        , message        )       => { errors.push({ path: at, message }); };
  if (!isObject(input)) {
    fail(path, "A node is an object with a shape or an op");
    return errors;
  }
  const known = new Set(["at", "yaw", "turn", "scale", "shape", "params", "facets", "op", "k", "parts"]);
  for (const key of Object.keys(input)) if (!known.has(key)) fail(join(path, key), `Unknown field; a node has ${[...known].join(", ")}`);
  if (input.at !== undefined && !vector(input.at, 3)) fail(join(path, "at"), "at is [x, y, z] in metres");
  if (input.yaw !== undefined && !finite(input.yaw)) fail(join(path, "yaw"), "yaw is radians round y");
  if (input.turn !== undefined) {
    if (!vector(input.turn, 4)) fail(join(path, "turn"), "turn is a quaternion [x, y, z, w]");
    else if (Math.abs(Math.hypot(...(input.turn            )) - 1) > 1e-3) fail(join(path, "turn"), "turn must be a unit quaternion (length 1)");
  }
  if (input.scale !== undefined && !(finite(input.scale) && input.scale > 0)) fail(join(path, "scale"), "scale is one number above 0");

  if ("shape" in input === "op" in input) {
    fail(path, "A node has either shape (one catalog shape) or op (a boolean over parts), not both or neither");
    return errors;
  }
  if ("shape" in input) {
    if (typeof input.shape !== "string" || !SHAPES.some((s) => s.id === input.shape)) {
      fail(join(path, "shape"), `Unknown shape; the shapes are ${SHAPES.map((s) => s.id).join(", ")}`);
      return errors;
    }
    const def = shape(input.shape);
    if (input.params !== undefined) {
      if (!isObject(input.params)) fail(join(path, "params"), "params is an object of numbers");
      else for (const [key, v] of Object.entries(input.params)) {
        const spec = def.params.find((p) => p.key === key), at = join(join(path, "params"), key);
        if (!spec) fail(at, `${def.id} has no ${key}; its parameters are ${def.params.map((p) => p.key).join(", ")}`);
        else if (!finite(v)) fail(at, "A parameter is a number");
        else if (v < spec.min || v > spec.max) fail(at, `${spec.label} runs ${String(spec.min)} to ${String(spec.max)} (${spec.unit}); ${String(v)} is outside`);
        else if (spec.step && Math.abs(v / spec.step - Math.round(v / spec.step)) > 1e-9) fail(at, `${spec.label} is a whole count`);
      }
    }
    if (input.facets !== undefined) checkFacets(input                        , join(path, "facets"), fail, errors.length === 0);
    if (input.op !== undefined || input.parts !== undefined || input.k !== undefined) fail(path, "A shape node takes no op, k or parts");
    return errors;
  }
  if (!(OPS                      ).includes(input.op)) fail(join(path, "op"), `Unknown op; the ops are ${OPS.join(", ")}`);
  if (input.k !== undefined && !(finite(input.k) && input.k >= 0)) fail(join(path, "k"), "k (the smooth union's fillet) is metres, 0 or more");
  if (input.params !== undefined || input.facets !== undefined) fail(path, "A boolean takes no params or facets; its parts do");
  if (!Array.isArray(input.parts) || !input.parts.length) fail(join(path, "parts"), "parts is a list of one or more nodes");
  else input.parts.forEach((p, i) => errors.push(...checkNode(p, join(join(path, "parts"), i))));
  return errors;
}

function checkFacets(node           , path        , fail                                       , sound         )       {
  const f = node.facets           ;
  if (!isObject(f)) {
    fail(path, "facets is { sides, flat?, moves? }");
    return;
  }
  if (!(Number.isInteger(f.sides) && (f.sides          ) >= 3 && (f.sides          ) <= 256)) fail(join(path, "sides"), "sides is a whole number, 3 to 256");
  if (f.flat !== undefined && typeof f.flat !== "boolean") fail(join(path, "flat"), "flat is true or false");
  if (f.moves === undefined) return;
  if (!Array.isArray(f.moves)) {
    fail(join(path, "moves"), "moves is a list of { point, by: [x, y, z] }");
    return;
  }
  // (Point numbers can only be checked against a mesh, so only once the rest of the shape is sound.)
  const count = sound && Number.isInteger(f.sides) ? facetPoints({ ...node, facets: { sides: f.sides           } }).length : Infinity;
  f.moves.forEach((m         , i) => {
    const at = join(join(path, "moves"), i);
    if (!isObject(m) || !Number.isInteger(m.point) || (m.point          ) < 0) fail(at, "A move is { point: a point's number, by: [x, y, z] }");
    else if ((m.point          ) >= count) fail(join(at, "point"), `No point ${String(m.point)}: this shape at ${String(f.sides)} sides has points 0 to ${String(count - 1)} (see facetPoints)`);
    if (isObject(m) && !vector(m.by, 3)) fail(join(at, "by"), "by is [x, y, z] in metres, in the shape's own frame");
  });
}
