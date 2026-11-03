// 4x4 matrices, column-major (m[col * 4 + row]), for the frames parts hang in. A frame may mirror (a negative
// determinant): what's drawn in it turns its triangles round, which a renderer does from the determinant and
// bakeMesh does by hand.

import type { MeshData, Quat, V3 } from "@keel-engine/shapes";

export type Mat4 = Float64Array;

export const identity = (): Mat4 => Float64Array.of(1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);

/** a then b: the frame b, inside the frame a. */
export function multiply(a: Mat4, b: Mat4): Mat4 {
  const out = new Float64Array(16);
  for (let c = 0; c < 4; c += 1) for (let r = 0; r < 4; r += 1) {
    let s = 0;
    for (let k = 0; k < 4; k += 1) s += a[k * 4 + r]! * b[c * 4 + k]!;
    out[c * 4 + r] = s;
  }
  return out;
}

/** Moved to `at`, turned by `q`, scaled by `s` (applied to a point: scale, turn, move). */
export function compose(at: readonly number[], q: Quat, s = 1): Mat4 {
  const [x, y, z, w] = q;
  return Float64Array.of(
    (1 - 2 * (y * y + z * z)) * s, 2 * (x * y + z * w) * s, 2 * (x * z - y * w) * s, 0,
    2 * (x * y - z * w) * s, (1 - 2 * (x * x + z * z)) * s, 2 * (y * z + x * w) * s, 0,
    2 * (x * z + y * w) * s, 2 * (y * z - x * w) * s, (1 - 2 * (x * x + y * y)) * s, 0,
    at[0]!, at[1]!, at[2]!, 1,
  );
}

/** The mirror across x = 0. */
export const mirrorX = (): Mat4 => Float64Array.of(-1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1);

export const point = (m: Mat4, p: readonly number[]): V3 => [
  m[0]! * p[0]! + m[4]! * p[1]! + m[8]! * p[2]! + m[12]!,
  m[1]! * p[0]! + m[5]! * p[1]! + m[9]! * p[2]! + m[13]!,
  m[2]! * p[0]! + m[6]! * p[1]! + m[10]! * p[2]! + m[14]!,
];

export const determinant3 = (m: Mat4): number =>
  m[0]! * (m[5]! * m[10]! - m[9]! * m[6]!) - m[4]! * (m[1]! * m[10]! - m[9]! * m[2]!) + m[8]! * (m[1]! * m[6]! - m[5]! * m[2]!);

/** A turn of `angle` radians round a unit axis. */
export function axisAngle(axis: readonly number[], angle: number): Quat {
  const s = Math.sin(angle / 2);
  return [axis[0]! * s, axis[1]! * s, axis[2]! * s, Math.cos(angle / 2)];
}

/** A mesh drawn in a frame, as one mesh in the frame's parent: normals turned (and kept unit), winding turned round in a mirror. */
export function bakeMesh(mesh: MeshData, m: Mat4): MeshData {
  const n = mesh.positions.length / 3, positions = new Float32Array(n * 3), normals = new Float32Array(n * 3);
  // (Normals go through the inverse transpose; for a turn, a mirror and one scale that is the matrix over its scale.)
  for (let i = 0; i < n; i += 1) {
    positions.set(point(m, [mesh.positions[i * 3]!, mesh.positions[i * 3 + 1]!, mesh.positions[i * 3 + 2]!]), i * 3);
    const v = [mesh.normals[i * 3]!, mesh.normals[i * 3 + 1]!, mesh.normals[i * 3 + 2]!];
    const t = [0, 1, 2].map((r) => m[r]! * v[0]! + m[4 + r]! * v[1]! + m[8 + r]! * v[2]!), l = Math.hypot(...t) || 1;
    normals.set(t.map((c) => c / l), i * 3);
  }
  let indices = mesh.indices;
  if (determinant3(m) < 0) {
    indices = new Uint32Array(mesh.indices.length);
    for (let t = 0; t < indices.length; t += 3) indices.set([mesh.indices[t]!, mesh.indices[t + 2]!, mesh.indices[t + 1]!], t);
  }
  return { positions, normals, indices };
}
