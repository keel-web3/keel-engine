/** Attach selected vertices to a posed carrier surface. All positions share
 * one mesh frame and one vertex order across bind and apply. */
export type AttachmentVec3 = readonly [number, number, number];

export interface AttachmentWindow {
  readonly origin: AttachmentVec3;
  /** Right-handed orthonormal joint axes. Omit for world-aligned axes. */
  readonly axes?: readonly [AttachmentVec3, AttachmentVec3, AttachmentVec3];
  readonly min: AttachmentVec3;
  readonly max: AttachmentVec3;
}

export interface AttachmentCarrier {
  /** Triangle index in the caller's carrier index buffer. */
  readonly triangle: number;
  readonly vertices: AttachmentVec3;
  readonly normal: AttachmentVec3;
  readonly min: AttachmentVec3;
  readonly max: AttachmentVec3;
}

export interface SurfaceAttachmentOptions {
  readonly subject: { readonly start: number; readonly count: number };
  readonly window: AttachmentWindow;
  readonly reach: number;
  readonly fullWeightWithin?: number;
  /** Coordinates and carrier triangle properties in these callbacks are joint-relative. */
  readonly mask?: (point: AttachmentVec3, subjectVertex: number) => number;
  readonly selectCarrier?: (carrier: AttachmentCarrier) => boolean;
  readonly selectPair?: (point: AttachmentVec3, carrier: AttachmentCarrier, subjectVertex: number) => boolean;
}

export interface SurfaceAttachmentLink {
  readonly subject: number;
  readonly carrier: AttachmentVec3;
  readonly barycentric: AttachmentVec3;
  /** Signed separation along the bind triangle's tangent, bitangent and normal. */
  readonly restOffset: AttachmentVec3;
  readonly weight: number;
}

type AttachmentOutput = number[] | Float32Array | Float64Array;

export interface SurfaceAttachment {
  readonly count: number;
  readonly links: readonly SurfaceAttachmentLink[];
  /** Read the unfaded target of a link without changing the pose. Returns
   * false for a missing link or collapsed carrier, leaving `out` alone. */
  sampleTarget(positions: ArrayLike<number>, linkIndex: number, out: AttachmentOutput, normal?: AttachmentOutput): boolean;
  /** Apply once to fresh skinned positions, after the carrier is posed.
   * A blend of zero leaves the current skin pose alone. */
  apply(positions: Float32Array | Float64Array, blend: number | ((subjectVertex: number) => number), tangentBlend?: number): void;
}

const WORLD_AXES = [[1, 0, 0], [0, 1, 0], [0, 0, 1]] as const;
const dot = (a: AttachmentVec3, b: AttachmentVec3) => a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
const unit = (v: number) => Math.max(0, Math.min(1, v));

/** Write the carrier's three orthonormal axes to caller-owned scratch. */
function triangleFrame(p: ArrayLike<number>, a: number, b: number, c: number, basis: Float64Array): boolean {
  let tx = p[b]! - p[a]!, ty = p[b + 1]! - p[a + 1]!, tz = p[b + 2]! - p[a + 2]!;
  const ex = p[c]! - p[a]!, ey = p[c + 1]! - p[a + 1]!, ez = p[c + 2]! - p[a + 2]!;
  let nx = ty * ez - tz * ey, ny = tz * ex - tx * ez, nz = tx * ey - ty * ex;
  const length = Math.hypot(tx, ty, tz), area = Math.hypot(nx, ny, nz);
  if (!(length > 1e-12 && area > 1e-12)) return false;
  tx /= length; ty /= length; tz /= length; nx /= area; ny /= area; nz /= area;
  basis[0] = tx; basis[1] = ty; basis[2] = tz;
  basis[3] = ny * tz - nz * ty; basis[4] = nz * tx - nx * tz; basis[5] = nx * ty - ny * tx;
  basis[6] = nx; basis[7] = ny; basis[8] = nz;
  return true;
}

function closestBarycentric(p: Float64Array, q: AttachmentVec3, vertices: AttachmentVec3, out: number[]): number {
  const a = vertices[0] * 3, b = vertices[1] * 3, c = vertices[2] * 3;
  const [x, y, z] = q, ax = p[a]!, ay = p[a + 1]!, az = p[a + 2]!;
  const ux = p[b]! - ax, uy = p[b + 1]! - ay, uz = p[b + 2]! - az;
  const vx = p[c]! - ax, vy = p[c + 1]! - ay, vz = p[c + 2]! - az;
  const px = x - ax, py = y - ay, pz = z - az;
  const uu = ux * ux + uy * uy + uz * uz, vv = vx * vx + vy * vy + vz * vz, uv = ux * vx + uy * vy + uz * vz;
  const up = ux * px + uy * py + uz * pz, vp = vx * px + vy * py + vz * pz;
  const d = uu * vv - uv * uv;
  if (d <= 0) return Infinity;
  const bWeight = (vv * up - uv * vp) / d, cWeight = (uu * vp - uv * up) / d, aWeight = 1 - bWeight - cWeight;
  if (Math.min(aWeight, bWeight, cWeight) >= 0) {
    out[0] = aWeight; out[1] = bWeight; out[2] = cWeight;
    return (px - ux * bWeight - vx * cWeight) ** 2 + (py - uy * bWeight - vy * cWeight) ** 2 + (pz - uz * bWeight - vz * cWeight) ** 2;
  }
  let best = Infinity;
  for (let i = 0; i < 3; i++) {
    const next = (i + 1) % 3, start = vertices[i]! * 3, end = vertices[next]! * 3;
    const dx = p[end]! - p[start]!, dy = p[end + 1]! - p[start + 1]!, dz = p[end + 2]! - p[start + 2]!;
    const rx = x - p[start]!, ry = y - p[start + 1]!, rz = z - p[start + 2]!;
    const t = unit((rx * dx + ry * dy + rz * dz) / (dx * dx + dy * dy + dz * dz));
    const distance = (rx - dx * t) ** 2 + (ry - dy * t) ** 2 + (rz - dz * t) ** 2;
    if (distance >= best) continue;
    best = distance;
    out[0] = out[1] = out[2] = 0;
    out[i] = 1 - t; out[next] = t;
  }
  return best;
}

export function buildSurfaceAttachment(
  restPositions: ArrayLike<number>, carrierIndices: ArrayLike<number>, options: SurfaceAttachmentOptions,
): SurfaceAttachment {
  const { subject: { start, count }, window: { origin, min, max, axes = WORLD_AXES }, reach } = options;
  const positionLength = restPositions.length;
  const fullWithin = options.fullWeightWithin ?? 0, vertexCount = positionLength / 3;
  if (!Number.isSafeInteger(vertexCount) || !Number.isSafeInteger(start) || !Number.isSafeInteger(count) ||
      start < 0 || count < 0 || start + count > vertexCount || carrierIndices.length % 3) throw new RangeError("Invalid attachment mesh ranges");
  if (!Number.isFinite(reach) || reach <= 0 || !Number.isFinite(fullWithin) || fullWithin < 0 || fullWithin >= reach) {
    throw new RangeError("Invalid surface attachment reach");
  }
  if (!origin.every(Number.isFinite) || !min.every((value, i) => Number.isFinite(value) && Number.isFinite(max[i]) && value < max[i]!)) {
    throw new RangeError("Invalid attachment window");
  }
  const [ux, uy, uz] = axes;
  const handed: AttachmentVec3 = [ux[1] * uy[2] - ux[2] * uy[1], ux[2] * uy[0] - ux[0] * uy[2], ux[0] * uy[1] - ux[1] * uy[0]];
  if (!axes.every(axis => axis.every(Number.isFinite) && Math.abs(dot(axis, axis) - 1) < 1e-6) || Math.abs(dot(handed, uz) - 1) >= 1e-6) {
    throw new RangeError("Attachment axes must be an orthonormal right-handed frame");
  }
  const p = new Float64Array(positionLength);
  for (let i = 0; i < p.length; i += 3) {
    const q: AttachmentVec3 = [restPositions[i]! - origin[0], restPositions[i + 1]! - origin[1], restPositions[i + 2]! - origin[2]];
    p[i] = dot(q, ux); p[i + 1] = dot(q, uy); p[i + 2] = dot(q, uz);
  }
  const rowSize = Math.max(reach, (max[1] - min[1]) / 128);
  const rows = Array.from({ length: Math.min(128, Math.ceil((max[1] - min[1]) / rowSize)) }, () => [] as AttachmentCarrier[]);
  const rowOf = (y: number) => Math.floor((y - min[1]) / rowSize);
  const basis = new Float64Array(9);
  const end = start + count;
  for (let t = 0; t < carrierIndices.length; t += 3) {
    const vertices = [carrierIndices[t]!, carrierIndices[t + 1]!, carrierIndices[t + 2]!] as const;
    if (vertices.some(i => !Number.isSafeInteger(i) || i < 0 || i >= vertexCount)) throw new RangeError("Invalid carrier vertex index");
    if (vertices.some(i => start <= i && i < end)) continue; // carrier never reads a vertex this pass writes
    const a = vertices[0] * 3, b = vertices[1] * 3, c = vertices[2] * 3;
    if (!triangleFrame(p, a, b, c, basis)) continue;
    const low: AttachmentVec3 = [Math.min(p[a]!, p[b]!, p[c]!), Math.min(p[a + 1]!, p[b + 1]!, p[c + 1]!), Math.min(p[a + 2]!, p[b + 2]!, p[c + 2]!)];
    const high: AttachmentVec3 = [Math.max(p[a]!, p[b]!, p[c]!), Math.max(p[a + 1]!, p[b + 1]!, p[c + 1]!), Math.max(p[a + 2]!, p[b + 2]!, p[c + 2]!)];
    if (low.some((value, i) => value - reach > max[i]! || high[i]! + reach < min[i]!)) continue;
    const tri: AttachmentCarrier = { triangle: t / 3, vertices, min: low, max: high, normal: [basis[6]!, basis[7]!, basis[8]!] };
    if (options.selectCarrier && !options.selectCarrier(tri)) continue;
    const first = Math.max(0, rowOf(low[1] - reach)), last = Math.min(rows.length - 1, rowOf(high[1] + reach));
    for (let row = first; row <= last; row++) rows[row]!.push(tri);
  }
  const links: SurfaceAttachmentLink[] = [];
  const weights: [number, number, number] = [0, 0, 0];
  for (let i = start; i < end; i++) {
    const j = i * 3, q: AttachmentVec3 = [p[j]!, p[j + 1]!, p[j + 2]!];
    if (q.some((value, axis) => !Number.isFinite(value) || value < min[axis]! || value >= max[axis]!)) continue;
    const row = rows[rowOf(q[1])];
    const mask = unit(options.mask?.(q, i) ?? 1);
    if (!row || !(mask > 0)) continue;
    let nearest: AttachmentCarrier | undefined, barycentric: AttachmentVec3 | undefined, best = reach * reach;
    for (const tri of row) {
      if (q.some((value, axis) => value < tri.min[axis]! - reach || value > tri.max[axis]! + reach)) continue;
      if (options.selectPair && !options.selectPair(q, tri, i)) continue;
      const distance = closestBarycentric(p, q, tri.vertices, weights);
      if (distance >= best) continue;
      nearest = tri; best = distance; barycentric = [...weights];
    }
    if (!nearest || !barycentric) continue;
    const [i0, i1, i2] = nearest.vertices, [w0, w1, w2] = barycentric;
    const a = i0 * 3, b = i1 * 3, c = i2 * 3;
    if (!triangleFrame(restPositions, a, b, c, basis)) continue;
    const dx = restPositions[j]! - (restPositions[a]! * w0 + restPositions[b]! * w1 + restPositions[c]! * w2);
    const dy = restPositions[j + 1]! - (restPositions[a + 1]! * w0 + restPositions[b + 1]! * w1 + restPositions[c + 1]! * w2);
    const dz = restPositions[j + 2]! - (restPositions[a + 2]! * w0 + restPositions[b + 2]! * w1 + restPositions[c + 2]! * w2);
    const restOffset: AttachmentVec3 = [
      dx * basis[0]! + dy * basis[1]! + dz * basis[2]!,
      dx * basis[3]! + dy * basis[4]! + dz * basis[5]!,
      dx * basis[6]! + dy * basis[7]! + dz * basis[8]!,
    ];
    const fade = unit((Math.sqrt(best) - fullWithin) / (reach - fullWithin));
    links.push({ subject: i, carrier: nearest.vertices, barycentric, restOffset, weight: mask * (1 - fade * fade * (3 - 2 * fade)) });
  }
  const target = new Float64Array(3);
  function readTarget(positions: ArrayLike<number>, link: SurfaceAttachmentLink, out: AttachmentOutput): boolean {
    const a = link.carrier[0] * 3, b = link.carrier[1] * 3, c = link.carrier[2] * 3;
    if (!triangleFrame(positions, a, b, c, basis)) return false;
    const w0 = link.barycentric[0], w1 = link.barycentric[1], w2 = link.barycentric[2];
    const u = link.restOffset[0], v = link.restOffset[1], w = link.restOffset[2];
    for (let axis = 0; axis < 3; axis++) {
      out[axis] = positions[a + axis]! * w0 + positions[b + axis]! * w1 + positions[c + axis]! * w2
        + basis[axis]! * u + basis[axis + 3]! * v + basis[axis + 6]! * w;
    }
    return true;
  }
  return {
    count: links.length,
    links,
    sampleTarget(positions, linkIndex, out, normal) {
      if (positions.length !== positionLength) throw new RangeError("Attachment pose does not match its bind mesh");
      if (out.length < 3 || (normal && normal.length < 3)) throw new RangeError("Surface attachment target needs three coordinates");
      const link = links[linkIndex];
      if (!link || !readTarget(positions, link, out)) return false;
      if (normal) for (let axis=0;axis<3;axis++) normal[axis]=basis[6+axis]!;
      return true;
    },
    apply(positions, blend, tangentBlend = 1) {
      const tangent = unit(tangentBlend);
      if (positions.length !== positionLength) throw new RangeError("Attachment pose does not match its bind mesh");
      if (typeof blend === "number" && blend <= 0) return;
      for (let l = 0; l < links.length; l++) {
        const link = links[l]!;
        const amount = link.weight * unit(typeof blend === "number" ? blend : blend(link.subject));
        if (!(amount > 0) || !readTarget(positions, link, target)) continue;
        const i = link.subject * 3;
        const dx=target[0]!-positions[i]!, dy=target[1]!-positions[i+1]!, dz=target[2]!-positions[i+2]!;
        const alongNormal = dx*basis[6]! + dy*basis[7]! + dz*basis[8]!;
        for (let axis = 0; axis < 3; axis++) {
          const delta = (target[axis]! - positions[i + axis]!) * tangent + basis[axis+6]! * alongNormal * (1-tangent);
          positions[i + axis] = positions[i + axis]! + delta * amount;
        }
      }
    },
  };
}
