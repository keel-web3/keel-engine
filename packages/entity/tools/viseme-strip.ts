// Viseme strip (dev only): one subtitle line end to end through the subtitle path (speech/lipsync.ts: pronounce ->
// timeSubtitle -> articulate) onto a mouth: the MouthMarks lip contours posed by the channels (a studio lip model, the
// stand-in until the face's lip handles exist: the jaw carries the lower lip, round pulls the corners in, spread out,
// close seals the inner contours, tuck lifts the lower lip under the upper incisors) with the KEEL teeth seen through
// the opening, front view. Frames every 1/15 s with the phone and viseme under each, and the channel curves below.
// Isolated studio judgement of the speech layer's own design (SYSTEM §11).
//   node --experimental-strip-types packages/entity/tools/viseme-strip.ts <out.png> [marks.json] [her|him] ["line"] [start end]
import { readFileSync, writeFileSync } from "node:fs";
import { mouth as M } from "../src/character-face/index.ts";
import { CHANNELS, articulate, createPronouncer, speechTrack, timeSubtitle, visemeAt, type Pose, type TimedPhone } from "../src/speech/index.ts";
import { createRaster, drawText, lookAtCamera, rasterize, type InspectMesh, type Raster, type RGB } from "../src/motion-inspect.ts";
import { rasterPng } from "../src/motion-inspect-png.ts";

type V3 = [number, number, number];
const CELL = 160, COLS = 8;
const SKIN: RGB = [196, 150, 128], LIP: RGB = [170, 84, 88], CAVITY: RGB = [40, 10, 14];

/** The lip contours at a pose (head space). jawA: the jaw angle (rad) for pose.jaw. */
export function posedLips(mk: M.MouthMarks, pose: Pose, jawA: number) {
  const n = mk.seam.length, half = Math.abs(mk.commissure.L.p[0]);
  const corner = (p: readonly number[]): V3 => {
    const u = Math.min(1, Math.abs(p[0]!) / half);
    const sx = 1 - 0.22 * pose.round * u + 0.1 * pose.spread * u;
    return [p[0]! * sx, p[1]!, p[2]! + 0.004 * pose.round * (1 - u * u)];
  };
  const lowerAt = (p: readonly number[], k: number): V3 => {
    const u = Math.abs(2 * k / (n - 1) - 1);
    const a = jawA * (1 - 0.35 * u * u);                          // the corners open less than the middle
    const q = M.jawPoint(mk, [p[0]!, p[1]!, p[2]!], a);
    return corner(q);
  };
  const upperAt = (p: readonly number[], k: number): V3 => {
    const u = Math.abs(2 * k / (n - 1) - 1);
    const lift = 0.0012 * pose.jaw * (1 - u * u) + 0.0015 * pose.round * (1 - u * u);
    return corner([p[0]!, p[1]! + lift, p[2]!]);
  };
  const outerU = mk.outerUpper.map(upperAt), innerU = mk.innerUpper.map(upperAt);
  let outerL = mk.outerLower.map(lowerAt), innerL = mk.innerLower.map(lowerAt);
  // round narrows the opening into an oval; close presses the inner contours together at the seam's height
  const seamY = (k: number) => (innerU[k]![1] + innerL[k]![1]) / 2;
  innerL = innerL.map((p, k) => {
    const u = Math.abs(2 * k / (n - 1) - 1), y = p[1] + (seamY(k) - p[1]) * pose.close + (innerU[k]![1] - p[1]) * 0.35 * pose.round * u * u;
    return [p[0], y, p[2]];
  });
  for (let k = 0; k < n; k++) if (pose.close > 0) innerU[k] = [innerU[k]![0], innerU[k]![1] + (seamY(k) - innerU[k]![1]) * pose.close, innerU[k]![2]];
  // tuck: the lower lip up under the upper incisors (the upper lip stays): its inner edge 1 mm below the upper lip's
  if (pose.tuck > 0) {
    innerL = innerL.map((p, k) => { const u = Math.abs(2 * k / (n - 1) - 1), ty = innerU[k]![1] - 0.0012 - 0.002 * u * u; return [p[0], p[1] + (Math.min(ty, p[1] + 0.02) - p[1]) * pose.tuck, p[2] - 0.003 * pose.tuck]; });
    outerL = outerL.map((p) => [p[0], p[1] + 0.004 * pose.tuck, p[2] - 0.003 * pose.tuck]);
  }
  return { outerU, outerL, innerU, innerL };
}

function inPoly(P: [number, number][], x: number, y: number): boolean {
  let inside = false;
  for (let i = 0, j = P.length - 1; i < P.length; j = i++) { const a = P[j]!, b = P[i]!; if ((a[1] > y) !== (b[1] > y) && x < a[0] + ((y - a[1]) * (b[0] - a[0])) / (b[1] - a[1] || 1e-12)) inside = !inside; }
  return inside;
}
const toSrgb = (c: readonly number[]): RGB => c.map((v) => Math.round(255 * Math.min(1, Math.max(0, v <= 0.0031308 ? 12.92 * v : 1.055 * v ** (1 / 2.4) - 0.055)))) as unknown as RGB;

function cell(mk: M.MouthMarks, B: M.MouthBuild, pose: Pose, jawA: number, label: string): Raster {
  const st = mk.stomion;
  const cam = lookAtCamera({ eye: [st[0], st[1] - 0.004, st[2] + 0.5], target: [st[0], st[1] - 0.004, st[2]], fov: 6.5, width: CELL, height: CELL });
  // the teeth (lower on the jaw), then the lips over them: only the opening shows the inside
  const teeth = createRaster(CELL, CELL, CAVITY);
  const enamel = toSrgb(B.colours.enamel), gum = toSrgb(B.colours.gum);
  const meshes: InspectMesh[] = B.meshes.map((q) => {
    const pos = q.bone === "head" ? q.pos : (() => { const o: number[] = []; for (let i = 0; i < q.pos.length; i += 3) o.push(...M.jawPoint(mk, [q.pos[i]!, q.pos[i + 1]!, q.pos[i + 2]!], jawA)); return o; })();
    return { position: pos, index: q.ix, color: q.material === "enamel" ? enamel : q.material === "tongue" ? [176, 80, 86] as RGB : gum };
  });
  rasterize(teeth, cam, meshes, 0.01);
  const L = posedLips(mk, pose, jawA);
  const pr = (p: V3): [number, number] => { const s = cam.project(p); return [s[0], s[1]]; };
  const outer = [...L.outerU.map(pr), ...[...L.outerL].reverse().map(pr)], open = [...L.innerU.map(pr), ...[...L.innerL].reverse().map(pr)];
  const r = createRaster(CELL, CELL, SKIN);
  for (let y = 0; y < CELL; y++) for (let x = 0; x < CELL; x++) {
    const o = (y * CELL + x) * 4, px = x + 0.5, py = y + 0.5;
    let c: readonly number[] = SKIN;
    if (inPoly(outer, px, py)) c = LIP;
    if (inPoly(open, px, py)) c = [teeth.rgba[o]!, teeth.rgba[o + 1]!, teeth.rgba[o + 2]!];
    r.rgba[o] = c[0]!; r.rgba[o + 1] = c[1]!; r.rgba[o + 2] = c[2]!; r.rgba[o + 3] = 255;
  }
  drawText(r, 4, CELL - 12, label, [20, 20, 24], 1);
  return r;
}

export function visemeStrip(mk: M.MouthMarks, mouth: M.CharacterMouth, line: string, cue: { start: number; end: number }, title: string): Uint8Array {
  const phones: TimedPhone[] = timeSubtitle(createPronouncer().pronounceText(line), cue);
  const Lay = M.archLayout(mouth, mk, { seed: title });
  const B = M.buildMouth(mouth, Lay, "hero");
  const speechA = M.jawClamp(Lay).speech;
  const fps = 15, track = speechTrack(phones, cue, fps);
  const rows = Math.ceil(track.length / COLS);
  const W = CELL * COLS, plotH = 150, H = 24 + rows * CELL + plotH + 30;
  const sheet = createRaster(W, H, [24, 26, 32]);
  drawText(sheet, 6, 6, `${title}: "${line}"  cue ${cue.start.toFixed(2)}-${cue.end.toFixed(2)} s, ${fps} fps, jaw 1.0 = ${(speechA * 180 / Math.PI).toFixed(1)} deg (15 mm)`, [230, 232, 240], 1);
  track.forEach((f, i) => {
    const ph = phones.find((p) => f.t >= p.t0 && f.t < p.t1)?.phone ?? "-";
    const c = cell(mk, B, f.pose, f.pose.jaw * speechA, `${f.t.toFixed(2)} ${ph} ${f.viseme}`);
    const ox = (i % COLS) * CELL, oy = 24 + Math.floor(i / COLS) * CELL;
    for (let y = 0; y < CELL; y++) for (let x = 0; x < CELL; x++) { const s = (y * CELL + x) * 4, d = ((oy + y) * W + ox + x) * 4; for (let k = 0; k < 4; k++) sheet.rgba[d + k] = c.rgba[s + k]!; }
  });
  // channel curves over the cue, sampled per pixel column, with the phone boundaries
  const top = 24 + rows * CELL + 10, col: Record<string, RGB> = { jaw: [240, 200, 80], round: [90, 170, 255], spread: [120, 230, 140], close: [255, 90, 90], tuck: [230, 120, 230], tongueTip: [200, 200, 200], tongueBack: [130, 130, 130] };
  const t0 = cue.start - 0.2, t1 = cue.end + 0.2;
  for (const p of phones) { const x = Math.round(((p.t0 - t0) / (t1 - t0)) * (W - 1)); for (let y = top; y < top + plotH; y++) { const d = (y * W + x) * 4; sheet.rgba[d] = sheet.rgba[d + 1] = sheet.rgba[d + 2] = 70; } drawText(sheet, x + 2, top + plotH + 4, p.phone, [200, 204, 214], 1); }
  for (let x = 0; x < W; x++) {
    const t = t0 + (x / (W - 1)) * (t1 - t0), pose = articulate(phones, t);
    for (const c of CHANNELS) { const y = Math.round(top + plotH - 1 - pose[c] * (plotH - 2)); const d = (y * W + x) * 4; const k = col[c]!; sheet.rgba[d] = k[0]; sheet.rgba[d + 1] = k[1]; sheet.rgba[d + 2] = k[2]; }
  }
  let lx = 6; for (const c of CHANNELS) { drawText(sheet, lx, top - 2, c, col[c]!, 1); lx += c.length * 7 + 14; }
  void visemeAt;
  return rasterPng(sheet);
}

if (import.meta.url === `file://${process.argv[1]}`) {
  const out = process.argv[2] ?? "viseme-strip.png";
  const mk = process.argv[3] ? (JSON.parse(readFileSync(process.argv[3], "utf8")) as M.MouthMarks) : M.stubMouthMarks();
  const who = process.argv[4] === "him" ? "him" : "her";
  const line = process.argv[5] ?? "Buckle up. Five quick miles through the city, then we're home.";
  const cue = { start: Number(process.argv[6] ?? 0.5), end: Number(process.argv[7] ?? 4.1) };
  writeFileSync(out, visemeStrip(mk, who === "him" ? M.HIM_MOUTH : M.HER_MOUTH, line, cue, who));
  console.log(out);
}
