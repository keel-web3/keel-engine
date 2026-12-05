// Fixed-step inspection of authored motion on the meshes a host actually ships.
//
// Nothing here samples or plays a clip. The host keeps its own sequencer and
// sampler (sequenceClips, bindMotionPoint, its rig) and hands this module the
// posed world-space vertices of each tick. This module only:
//   - addresses ticks deterministically (fixed step, named beats, windows),
//   - reads back GPU linear-blend skinning on the CPU so a still shows the
//     same skin the shader draws,
//   - rasterizes flat-shaded, depth-tested images with anchor/axis overlays,
//   - measures the rendered surfaces (cross sections, knee direction, sole
//     drift, surface gaps) and reports the worst tick of each check.
// It is renderer-free and DOM-free; PNG encoding lives in motion-inspect-png.ts.

export type V3 = readonly [number, number, number];
export type RGB = readonly [number, number, number];

/* ------------------------------------------------------------ fixed steps */

/** Ticks of a fixed-step replay. Time is always `tick / fps`, never accumulated. */
export function fixedTicks(fps: number, from: number, to: number) {
  if (!(fps > 0) || !Number.isFinite(from) || !Number.isFinite(to)) throw new RangeError("Invalid replay range");
  const first = Math.ceil(from * fps - 1e-9), last = Math.floor(to * fps + 1e-9);
  const ticks: number[] = [];
  for (let tick = first; tick <= last; tick++) ticks.push(tick);
  return ticks;
}

/** First tick in [from, to] whose predicate holds, scanning at the fixed step. */
export function firstTick(fps: number, from: number, to: number, holds: (tick: number, seconds: number) => boolean) {
  for (const tick of fixedTicks(fps, from, to)) if (holds(tick, tick / fps)) return tick;
  return undefined;
}

/** Evenly spaced ticks around a centre, clamped to [0, last]. */
export function tickWindow(center: number, fps: number, seconds: number, columns: number, last = Infinity) {
  if (columns < 1) throw new RangeError("Expected at least one column");
  if (columns === 1) return [center];
  const span = Math.round(seconds * fps);
  const out: number[] = [];
  for (let i = 0; i < columns; i++) {
    const tick = Math.round(center - span + (2 * span * i) / (columns - 1));
    out.push(Math.max(0, Math.min(last, tick)));
  }
  return [...new Set(out)];
}

/** A segment table: name each segment of a sequence and convert `name@fraction` to seconds and back. */
export function segmentClock(segments: readonly { name: string; duration: number }[]) {
  let at = 0;
  const table = segments.map(({ name, duration }) => {
    const entry = { name, start: at, end: at + duration, duration };
    at += duration;
    return entry;
  });
  return {
    duration: at,
    segments: table,
    seconds(name: string, fraction: number) {
      const entry = table.find(s => s.name === name);
      if (!entry) throw new RangeError("Unknown segment " + name + " (have " + table.map(s => s.name).join(", ") + ")");
      return entry.start + Math.max(0, Math.min(1, fraction)) * entry.duration;
    },
    locate(seconds: number) {
      const entry = table.find(s => seconds < s.end - 1e-9) ?? table.at(-1)!;
      return { name: entry.name, fraction: Math.max(0, Math.min(1, (seconds - entry.start) / entry.duration)) };
    },
  };
}

/* ---------------------------------------------------------- skin readback */

/**
 * CPU copy of 4-influence linear-blend skinning with column-major mat4 bones,
 * the same arithmetic as a `S = sum(uBones[b] * w)` vertex shader.
 * Optional soft contact planes reproduce a C1 flatten (point+radius, normal+blend depth).
 */
export function skinLinearBlend(
  position: ArrayLike<number>, bones: ArrayLike<number>, skinB: ArrayLike<number>, skinW: ArrayLike<number>,
  out = new Float32Array(position.length),
  planes?: { cp: ArrayLike<number>; cn: ArrayLike<number> },
) {
  const n = position.length / 3;
  for (let v = 0; v < n; v++) {
    const x = position[v*3]!, y = position[v*3+1]!, z = position[v*3+2]!;
    let ox = 0, oy = 0, oz = 0;
    for (let k = 0; k < 4; k++) {
      const w = skinW[v*4+k]!;
      if (!w) continue;
      const o = Math.round(skinB[v*4+k]!) * 16;
      ox += w * (bones[o]! * x + bones[o+4]! * y + bones[o+8]! * z + bones[o+12]!);
      oy += w * (bones[o+1]! * x + bones[o+5]! * y + bones[o+9]! * z + bones[o+13]!);
      oz += w * (bones[o+2]! * x + bones[o+6]! * y + bones[o+10]! * z + bones[o+14]!);
    }
    if (planes) for (let k = 0; k < 2; k++) {
      const radius = planes.cp[k*4+3]!;
      if (!(radius > 0)) continue;
      const dx = ox - planes.cp[k*4]!, dy = oy - planes.cp[k*4+1]!, dz = oz - planes.cp[k*4+2]!;
      const nx = planes.cn[k*4]!, ny = planes.cn[k*4+1]!, nz = planes.cn[k*4+2]!, h = planes.cn[k*4+3]!;
      const s = dx*nx + dy*ny + dz*nz;
      const lateral = Math.hypot(dx - nx*s, dy - ny*s, dz - nz*s);
      const t = Math.max(0, Math.min(1, (lateral - radius*.6) / (radius*.4)));
      const w = 1 - t*t*(3 - 2*t);
      const s2 = s < -h ? 0 : s < h ? (s + h) * (s + h) / (4*h) : s;
      ox += nx * (s2 - s) * w; oy += ny * (s2 - s) * w; oz += nz * (s2 - s) * w;
    }
    out[v*3] = ox; out[v*3+1] = oy; out[v*3+2] = oz;
  }
  return out;
}

/** Column-major mat4 applied to an XYZ buffer. */
export function transformPoints(position: ArrayLike<number>, m: ArrayLike<number>, out = new Float32Array(position.length)) {
  for (let i = 0; i < position.length; i += 3) {
    const x = position[i]!, y = position[i+1]!, z = position[i+2]!;
    out[i] = m[0]!*x + m[4]!*y + m[8]!*z + m[12]!;
    out[i+1] = m[1]!*x + m[5]!*y + m[9]!*z + m[13]!;
    out[i+2] = m[2]!*x + m[6]!*y + m[10]!*z + m[14]!;
  }
  return out;
}

/* ---------------------------------------------------------------- camera */

export type InspectCamera = {
  readonly width: number; readonly height: number; readonly eye: V3;
  /** Screen x, y in pixels and view depth (metres, > 0 in front). */
  project(p: V3): [number, number, number];
};

const sub3 = (a: V3, b: V3): [number, number, number] => [a[0]-b[0], a[1]-b[1], a[2]-b[2]];
const cross3 = (a: V3, b: V3): [number, number, number] => [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]];
const dot3 = (a: V3, b: V3) => a[0]*b[0] + a[1]*b[1] + a[2]*b[2];
const unit3 = (a: V3): [number, number, number] => { const l = Math.hypot(...a) || 1; return [a[0]/l, a[1]/l, a[2]/l]; };

/** Perspective look-at camera (vertical field of view in degrees). */
export function lookAtCamera({ eye, target, up = [0, 1, 0], fov = 30, width, height }:
  { eye: V3; target: V3; up?: V3; fov?: number; width: number; height: number }): InspectCamera {
  const forward = unit3(sub3(target, eye));
  const right = unit3(cross3(forward, up));
  const upward = cross3(right, forward);
  const focal = (height / 2) / Math.tan(fov * Math.PI / 360);
  return {
    width, height, eye,
    project(p) {
      const d = sub3(p, eye);
      const z = dot3(d, forward);
      return [width / 2 + focal * dot3(d, right) / z, height / 2 - focal * dot3(d, upward) / z, z];
    },
  };
}

/* ------------------------------------------------------------ rasterizer */

export type InspectMesh = {
  /** World-space XYZ. */
  readonly position: ArrayLike<number>;
  readonly index?: ArrayLike<number>;
  readonly color: RGB;
  /** Draw this mesh through others (x-ray), at the given opacity. */
  readonly xray?: number;
  /** Skip triangles whose world centroid fails (section cuts). */
  readonly keep?: (cx: number, cy: number, cz: number) => boolean;
  /** Constant depth bias in metres (negative pulls toward the camera). */
  readonly bias?: number;
};

export type Raster = { width: number; height: number; rgba: Uint8ClampedArray; depth: Float32Array };

export function createRaster(width: number, height: number, background: RGB = [17, 21, 30]): Raster {
  const rgba = new Uint8ClampedArray(width * height * 4);
  for (let i = 0; i < width * height; i++) rgba.set([background[0], background[1], background[2], 255], i * 4);
  return { width, height, rgba, depth: new Float32Array(width * height).fill(Infinity) };
}

const LIGHT = unit3([.38, .86, .32]);
/** Depth-tested flat shading with a fixed key light. Deterministic: same input, same bytes. */
export function rasterize(raster: Raster, camera: InspectCamera, meshes: readonly InspectMesh[], near = .05) {
  const { width, height, rgba, depth } = raster;
  const deferred: InspectMesh[] = [];
  const draw = (mesh: InspectMesh, alpha: number, test: boolean) => {
    const P = mesh.position, I = mesh.index;
    const count = I ? I.length : P.length / 3;
    const n = P.length / 3;
    const sx = new Float32Array(n), sy = new Float32Array(n), sz = new Float32Array(n);
    for (let v = 0; v < n; v++) {
      const [x, y, z] = camera.project([P[v*3]!, P[v*3+1]!, P[v*3+2]!]);
      sx[v] = x; sy[v] = y; sz[v] = z + (mesh.bias ?? 0);
    }
    for (let t = 0; t + 2 < count; t += 3) {
      const a = I ? I[t]! : t, b = I ? I[t+1]! : t+1, c = I ? I[t+2]! : t+2;
      if (sz[a]! < near || sz[b]! < near || sz[c]! < near) continue;
      if (mesh.keep && !mesh.keep((P[a*3]!+P[b*3]!+P[c*3]!)/3, (P[a*3+1]!+P[b*3+1]!+P[c*3+1]!)/3, (P[a*3+2]!+P[b*3+2]!+P[c*3+2]!)/3)) continue;
      const ax = sx[a]!, ay = sy[a]!, bx = sx[b]!, by = sy[b]!, cx = sx[c]!, cy = sy[c]!;
      const area = (bx-ax)*(cy-ay) - (by-ay)*(cx-ax);
      if (!area) continue;
      const minX = Math.max(0, Math.floor(Math.min(ax, bx, cx))), maxX = Math.min(width - 1, Math.ceil(Math.max(ax, bx, cx)));
      const minY = Math.max(0, Math.floor(Math.min(ay, by, cy))), maxY = Math.min(height - 1, Math.ceil(Math.max(ay, by, cy)));
      if (minX > maxX || minY > maxY) continue;
      // Two-sided Lambert from the world normal, so open shells still read.
      const e1: V3 = [P[b*3]!-P[a*3]!, P[b*3+1]!-P[a*3+1]!, P[b*3+2]!-P[a*3+2]!];
      const e2: V3 = [P[c*3]!-P[a*3]!, P[c*3+1]!-P[a*3+1]!, P[c*3+2]!-P[a*3+2]!];
      const normal = unit3(cross3(e1, e2));
      const level = .42 + .58 * Math.abs(dot3(normal, LIGHT));
      const r = mesh.color[0] * level, g = mesh.color[1] * level, bl = mesh.color[2] * level;
      const za = 1 / sz[a]!, zb = 1 / sz[b]!, zc = 1 / sz[c]!;
      for (let y = minY; y <= maxY; y++) for (let x = minX; x <= maxX; x++) {
        const px = x + .5, py = y + .5;
        const w0 = ((bx-px)*(cy-py) - (by-py)*(cx-px)) / area;
        const w1 = ((cx-px)*(ay-py) - (cy-py)*(ax-px)) / area;
        const w2 = 1 - w0 - w1;
        if (w0 < 0 || w1 < 0 || w2 < 0) continue;
        const z = 1 / (w0*za + w1*zb + w2*zc);
        const k = y * width + x;
        if (test && z >= depth[k]!) continue;
        if (alpha >= 1) {
          depth[k] = z;
          rgba[k*4] = r; rgba[k*4+1] = g; rgba[k*4+2] = bl;
        } else {
          rgba[k*4] = rgba[k*4]! * (1-alpha) + r * alpha;
          rgba[k*4+1] = rgba[k*4+1]! * (1-alpha) + g * alpha;
          rgba[k*4+2] = rgba[k*4+2]! * (1-alpha) + bl * alpha;
        }
      }
    }
  };
  for (const mesh of meshes) {
    if (mesh.xray) deferred.push(mesh);
    else draw(mesh, 1, true);
  }
  for (const mesh of deferred) draw(mesh, mesh.xray!, false);
  return raster;
}

/* -------------------------------------------------------------- overlays */

function plot(r: Raster, x: number, y: number, color: RGB, alpha = 1) {
  x = Math.round(x); y = Math.round(y);
  if (x < 0 || y < 0 || x >= r.width || y >= r.height) return;
  const k = (y * r.width + x) * 4;
  r.rgba[k] = r.rgba[k]! * (1-alpha) + color[0] * alpha;
  r.rgba[k+1] = r.rgba[k+1]! * (1-alpha) + color[1] * alpha;
  r.rgba[k+2] = r.rgba[k+2]! * (1-alpha) + color[2] * alpha;
}

/** A screen-space line between two world points. Occluded parts are dimmed, not hidden. */
export function drawLine(r: Raster, cam: InspectCamera, a: V3, b: V3, color: RGB, thick = 1) {
  const [ax, ay, az] = cam.project(a), [bx, by, bz] = cam.project(b);
  if (az < .05 || bz < .05) return;
  const steps = Math.max(1, Math.ceil(Math.hypot(bx-ax, by-ay)));
  for (let i = 0; i <= steps; i++) {
    const t = i / steps, x = ax + (bx-ax)*t, y = ay + (by-ay)*t, z = az + (bz-az)*t;
    const k = Math.round(y) * r.width + Math.round(x);
    const hidden = k >= 0 && k < r.depth.length && r.depth[k]! < z - .01;
    for (let dx = 0; dx < thick; dx++) for (let dy = 0; dy < thick; dy++) plot(r, x + dx - (thick>>1), y + dy - (thick>>1), color, hidden ? .45 : 1);
  }
}

export function drawPolyline(r: Raster, cam: InspectCamera, points: readonly V3[], color: RGB, thick = 1) {
  for (let i = 1; i < points.length; i++) drawLine(r, cam, points[i-1]!, points[i]!, color, thick);
}

/** A marker at a world point. */
export function drawMarker(r: Raster, cam: InspectCamera, p: V3, color: RGB, size = 4, shape: "cross" | "box" = "cross") {
  const [x, y, z] = cam.project(p);
  if (z < .05) return;
  for (let i = -size; i <= size; i++) {
    if (shape === "cross") { plot(r, x + i, y + i, color); plot(r, x + i, y - i, color); }
    else { plot(r, x + i, y - size, color); plot(r, x + i, y + size, color); plot(r, x - size, y + i, color); plot(r, x + size, y + i, color); }
  }
}

export const AXIS_COLORS: readonly [RGB, RGB, RGB] = [[255, 80, 80], [90, 230, 110], [90, 150, 255]];
/** Local axes of an anchor: x red, y green, z blue. */
export function drawAxes(r: Raster, cam: InspectCamera, origin: V3, axes: readonly [V3, V3, V3], length = .08, label?: string, labelColor: RGB = [240, 240, 240]) {
  axes.forEach((axis, i) => drawLine(r, cam, origin, [origin[0]+axis[0]*length, origin[1]+axis[1]*length, origin[2]+axis[2]*length], AXIS_COLORS[i]!, 2));
  if (label) {
    const [x, y, z] = cam.project(origin);
    if (z > .05) drawText(r, x + 5, y - 10, label, labelColor);
  }
}

// 5x7 glyphs, rows top to bottom, bit 4 = left column.
const GLYPHS: Record<string, readonly number[]> = {
  "0": [14,17,19,21,25,17,14], "1": [4,12,4,4,4,4,14], "2": [14,17,1,2,4,8,31], "3": [31,2,4,2,1,17,14],
  "4": [2,6,10,18,31,2,2], "5": [31,16,30,1,1,17,14], "6": [6,8,16,30,17,17,14], "7": [31,1,2,4,8,8,8],
  "8": [14,17,17,14,17,17,14], "9": [14,17,17,15,1,2,12],
  A: [14,17,17,31,17,17,17], B: [30,17,17,30,17,17,30], C: [14,17,16,16,16,17,14], D: [28,18,17,17,17,18,28],
  E: [31,16,16,30,16,16,31], F: [31,16,16,30,16,16,16], G: [14,17,16,23,17,17,15], H: [17,17,17,31,17,17,17],
  I: [14,4,4,4,4,4,14], J: [7,2,2,2,2,18,12], K: [17,18,20,24,20,18,17], L: [16,16,16,16,16,16,31],
  M: [17,27,21,21,17,17,17], N: [17,17,25,21,19,17,17], O: [14,17,17,17,17,17,14], P: [30,17,17,30,16,16,16],
  Q: [14,17,17,17,21,18,13], R: [30,17,17,30,20,18,17], S: [15,16,16,14,1,1,30], T: [31,4,4,4,4,4,4],
  U: [17,17,17,17,17,17,14], V: [17,17,17,17,17,10,4], W: [17,17,17,21,21,21,10], X: [17,17,10,4,10,17,17],
  Y: [17,17,17,10,4,4,4], Z: [31,1,2,4,8,16,31],
  ".": [0,0,0,0,0,12,12], "-": [0,0,0,31,0,0,0], ":": [0,12,12,0,12,12,0], "/": [0,1,2,4,8,16,0],
  "+": [0,4,4,31,4,4,0], "=": [0,0,31,0,31,0,0], "_": [0,0,0,0,0,0,31], "(": [2,4,8,8,8,4,2],
  ")": [8,4,2,2,2,4,8], "%": [24,25,2,4,8,19,3], "<": [2,4,8,16,8,4,2], ">": [8,4,2,1,2,4,8],
  ",": [0,0,0,0,12,4,8], "@": [14,17,23,21,23,16,14], "#": [10,31,10,10,10,31,10], " ": [0,0,0,0,0,0,0],
};
/** Bitmap label (upper-case 5x7), with a dark backing for legibility. */
export function drawText(r: Raster, x: number, y: number, text: string, color: RGB = [235, 238, 245], scale = 1) {
  x = Math.round(x); y = Math.round(y);
  const chars = text.toUpperCase().split("");
  for (let yy = -1; yy < 8 * scale + 1; yy++) for (let xx = -1; xx < chars.length * 6 * scale; xx++) plot(r, x + xx, y + yy, [0, 0, 0], .55);
  chars.forEach((ch, i) => {
    const glyph = GLYPHS[ch] ?? GLYPHS["#"]!;
    for (let row = 0; row < 7; row++) for (let col = 0; col < 5; col++) {
      if (!(glyph[row]! & (16 >> col))) continue;
      for (let a = 0; a < scale; a++) for (let b = 0; b < scale; b++) plot(r, x + (i*6 + col)*scale + a, y + row*scale + b, color);
    }
  });
}

/** Paste panels into one sheet: rows x columns, in reading order. */
export function composeSheet(panels: readonly (Raster | undefined)[][], gap = 2, background: RGB = [8, 10, 14]): Raster {
  const columns = Math.max(...panels.map(row => row.length));
  const w = Math.max(...panels.flat().map(p => p?.width ?? 0)), h = Math.max(...panels.flat().map(p => p?.height ?? 0));
  const sheet = createRaster(columns * (w + gap) - gap, panels.length * (h + gap) - gap, background);
  panels.forEach((row, j) => row.forEach((panel, i) => {
    if (!panel) return;
    for (let y = 0; y < panel.height; y++) {
      const from = y * panel.width * 4;
      sheet.rgba.set(panel.rgba.subarray(from, from + panel.width * 4), ((j * (h + gap) + y) * sheet.width + i * (w + gap)) * 4);
    }
  }));
  return sheet;
}

/* ----------------------------------------------------------- measurement */

/**
 * Vertices of a posed surface within a slab perpendicular to a bone, selected
 * once on the rest pose. Measure later poses with the same indices so the ring
 * follows the artwork, not a plane that might slice a different part.
 */
export function selectRing(rest: ArrayLike<number>, upper: V3, lower: V3, fraction: number, halfThickness = .017, keep?: (i: number) => boolean) {
  const axis = unit3(sub3(lower, upper));
  const center: V3 = [upper[0] + (lower[0]-upper[0])*fraction, upper[1] + (lower[1]-upper[1])*fraction, upper[2] + (lower[2]-upper[2])*fraction];
  const ring: number[] = [];
  for (let i = 0; i < rest.length / 3; i++) {
    if (keep && !keep(i)) continue;
    const d: V3 = [rest[i*3]! - center[0], rest[i*3+1]! - center[1], rest[i*3+2]! - center[2]];
    if (Math.abs(dot3(d, axis)) < halfThickness) ring.push(i);
  }
  return ring;
}

/**
 * Caliper widths of a ring across `bearings` directions perpendicular to the
 * bone. `min` catches a tube going flat even when one camera sees its broad face.
 */
export function ringWidths(posed: ArrayLike<number>, ring: readonly number[], upper: V3, lower: V3, bearings = 16) {
  const axis = unit3(sub3(lower, upper));
  const seed: V3 = Math.abs(axis[0]) < .9 ? [1, 0, 0] : [0, 0, 1];
  const across = unit3(cross3(seed, axis)), front = cross3(axis, across);
  const widths: number[] = [];
  for (let k = 0; k < bearings; k++) {
    const t = k * Math.PI / bearings;
    const view: V3 = [across[0]*Math.cos(t) + front[0]*Math.sin(t), across[1]*Math.cos(t) + front[1]*Math.sin(t), across[2]*Math.cos(t) + front[2]*Math.sin(t)];
    let lo = Infinity, hi = -Infinity;
    for (const i of ring) {
      const d = posed[i*3]! * view[0] + posed[i*3+1]! * view[1] + posed[i*3+2]! * view[2];
      if (d < lo) lo = d;
      if (d > hi) hi = d;
    }
    widths.push(hi - lo);
  }
  let min = Infinity, max = 0, minBearing = 0;
  widths.forEach((w, k) => { if (w < min) { min = w; minBearing = k; } if (w > max) max = w; });
  return { widths, min, max, minBearing, aspect: min / max };
}

/**
 * Signed knee direction: how far the knee sits in front of the hip-ankle line
 * along `forward` (metres). Negative means the leg folds backwards.
 */
export function kneeLead(hip: V3, knee: V3, ankle: V3, forward: V3) {
  const axis = sub3(ankle, hip);
  const lengthSq = dot3(axis, axis) || 1;
  const t = dot3(sub3(knee, hip), axis) / lengthSq;
  const off: V3 = [knee[0] - hip[0] - axis[0]*t, knee[1] - hip[1] - axis[1]*t, knee[2] - hip[2] - axis[2]*t];
  return dot3(off, unit3(forward));
}

/**
 * Highest surface point of a triangle set under (x, z): a vertical ray cast.
 * Returns undefined off the surface footprint. Build once per surface pose.
 */
export function surfaceHeight(position: ArrayLike<number>, index?: ArrayLike<number>, cell = .05) {
  const count = index ? index.length : position.length / 3;
  const grid = new Map<string, number[]>();
  const key = (i: number, j: number) => i + "," + j;
  for (let t = 0; t + 2 < count; t += 3) {
    const v = [0, 1, 2].map(k => index ? index[t+k]! : t+k);
    const xs = v.map(i => position[i*3]!), zs = v.map(i => position[i*3+2]!);
    for (let i = Math.floor(Math.min(...xs)/cell); i <= Math.floor(Math.max(...xs)/cell); i++)
      for (let j = Math.floor(Math.min(...zs)/cell); j <= Math.floor(Math.max(...zs)/cell); j++) {
        const list = grid.get(key(i, j)) ?? [];
        list.push(t);
        grid.set(key(i, j), list);
      }
  }
  return (x: number, z: number) => {
    let top: number | undefined;
    for (const t of grid.get(key(Math.floor(x/cell), Math.floor(z/cell))) ?? []) {
      const [a, b, c] = [0, 1, 2].map(k => index ? index[t+k]! : t+k) as [number, number, number];
      const ax = position[a*3]!, az = position[a*3+2]!, bx = position[b*3]!, bz = position[b*3+2]!, cx = position[c*3]!, cz = position[c*3+2]!;
      const area = (bx-ax)*(cz-az) - (bz-az)*(cx-ax);
      if (Math.abs(area) < 1e-12) continue;
      const w0 = ((bx-x)*(cz-z) - (bz-z)*(cx-x)) / area, w1 = ((cx-x)*(az-z) - (cz-z)*(ax-x)) / area, w2 = 1 - w0 - w1;
      if (w0 < -1e-9 || w1 < -1e-9 || w2 < -1e-9) continue;
      const y = w0*position[a*3+1]! + w1*position[b*3+1]! + w2*position[c*3+1]!;
      if (top === undefined || y > top) top = y;
    }
    return top;
  };
}

/**
 * Planted-contact drift: while `planted`, how far the contact point has moved
 * from where it landed. Feed every tick in order; a lift resets the landing.
 */
export function plantTracker() {
  let landing: V3 | undefined;
  return (planted: boolean, point: V3) => {
    if (!planted) { landing = undefined; return 0; }
    landing ??= [...point];
    return Math.hypot(point[0] - landing[0], point[1] - landing[1], point[2] - landing[2]);
  };
}

/* ---------------------------------------------------------------- checks */

export type CheckSample = Readonly<{
  check: string; part: string; clip: string; tick: number; seconds: number;
  value: number; min?: number; max?: number; unit: string; context?: string;
}>;
export type CheckWorst = CheckSample & { violation: number; failures: number; firstFailTick?: number; samples: number };

/** Violation is the distance outside [min, max]; zero inside. */
export const checkViolation = ({ value, min = -Infinity, max = Infinity }: Pick<CheckSample, "value" | "min" | "max">) =>
  Math.max(0, min - value, value - max);

/**
 * Collects per-tick samples and keeps, for each check and body part, the worst
 * tick: largest violation, or nearest the limit when everything passes.
 */
export function createCheckLog() {
  const worst = new Map<string, CheckWorst>();
  const margin = (s: CheckSample) => Math.min(s.value - (s.min ?? -Infinity), (s.max ?? Infinity) - s.value);
  return {
    add(sample: CheckSample) {
      if (!Number.isFinite(sample.value)) throw new RangeError("Non-finite check value " + sample.check + " " + sample.part);
      const id = sample.check + "|" + sample.part;
      const violation = checkViolation(sample);
      const prior = worst.get(id);
      const failures = (prior?.failures ?? 0) + (violation > 0 ? 1 : 0);
      const firstFailTick = prior?.firstFailTick ?? (violation > 0 ? sample.tick : undefined);
      const samples = (prior?.samples ?? 0) + 1;
      const better = !prior || violation > prior.violation || (violation === 0 && prior.violation === 0 && margin(sample) < margin(prior));
      worst.set(id, better ? { ...sample, violation, failures, firstFailTick, samples } : { ...prior!, failures, firstFailTick, samples });
    },
    results: () => [...worst.values()],
    failures: () => [...worst.values()].filter(w => w.violation > 0).sort((a, b) => b.violation - a.violation),
  };
}

export function formatCheck(w: CheckWorst) {
  const limit = w.min !== undefined && w.max !== undefined ? `[${w.min}, ${w.max}]` : w.min !== undefined ? `>= ${w.min}` : `<= ${w.max}`;
  const status = w.violation > 0 ? "FAIL" : "pass";
  const fails = w.violation > 0 ? ` (${w.failures}/${w.samples} ticks fail, first ${w.firstFailTick})` : "";
  return `${status}  ${w.check.padEnd(16)} ${w.part.padEnd(14)} ${w.value.toFixed(4)} ${w.unit} ${limit}  worst tick ${w.tick} ${w.seconds.toFixed(3)}s ${w.clip}${w.context ? " " + w.context : ""}${fails}`;
}
