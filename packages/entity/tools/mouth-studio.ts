// Mouth studio (dev only): renders a mouth recipe's teeth, gums and tongue on a stand (no face) from the front, 3/4,
// profile and with the jaw open, at 640 px per view, using motion-inspect's rasteriser. The interior shell is drawn as a
// faint x-ray so the culled teeth read in context. Isolated studio judgement of the mouth's own design (SYSTEM §11).
//   node packages/entity/tools/mouth-studio.ts <outDir> [her|him|seed:<n>[:f|m]] ...
import { mkdirSync, writeFileSync } from "node:fs";
import { mouth as M } from "../src/character-face/index.ts";
import { createRaster, drawText, lookAtCamera, rasterize, type InspectMesh, type RGB } from "../src/motion-inspect.ts";
import { rasterPng } from "../src/motion-inspect-png.ts";

type V3 = readonly [number, number, number];
const SIZE = 640;

const toSrgb = (c: readonly [number, number, number]): RGB => c.map((v) => Math.round(255 * Math.min(1, Math.max(0, v <= 0.0031308 ? 12.92 * v : 1.055 * v ** (1 / 2.4) - 0.055)))) as unknown as RGB;

function posed(q: M.MouthMesh, marks: M.MouthMarks, jaw: number): number[] {
  if (q.bone === "head" || !jaw) return q.pos;
  const out: number[] = [];
  for (let i = 0; i < q.pos.length; i += 3) { const p = M.jawPoint(marks, [q.pos[i]!, q.pos[i + 1]!, q.pos[i + 2]!], jaw); out.push(p[0], p[1], p[2]); }
  return out;
}

function ellipsoid(c: V3, r: V3): { position: number[]; index: number[] } {
  const position: number[] = [], index: number[] = [], U = 24, V = 12;
  for (let i = 0; i <= V; i++) for (let j = 0; j <= U; j++) {
    const th = (Math.PI * i) / V, ph = (2 * Math.PI * j) / U;
    position.push(c[0] + r[0] * Math.sin(th) * Math.cos(ph), c[1] + r[1] * Math.cos(th), c[2] + r[2] * Math.sin(th) * Math.sin(ph));
  }
  for (let i = 0; i < V; i++) for (let j = 0; j < U; j++) { const a = i * (U + 1) + j, b = a + U + 1; index.push(a, b, a + 1, a + 1, b, b + 1); }
  return { position, index };
}

export function renderMouthSheet(name: string, m: M.CharacterMouth, marks: M.MouthMarks, seed: unknown): Uint8Array {
  const L = M.archLayout(m, marks, { seed });
  const B = M.buildMouth(m, L, "hero");
  const enamel = toSrgb(B.colours.enamel), gum = toSrgb(B.colours.gum);
  const col = (q: M.MouthMesh): RGB => q.material === "enamel" ? enamel : q.material === "gold" ? [222, 178, 74] : q.material === "silver" ? [196, 200, 206] : q.material === "tongue" ? [196, 92, 96] : gum;
  const c: V3 = [0, L.upperEdge[1], L.upperEdge[2] - 0.022];
  const views: { label: string; eye: V3; jaw: number }[] = [
    { label: "front", eye: [0, c[1] + 0.004, c[2] + 0.16], jaw: 0 },
    { label: "3/4", eye: [0.11, c[1] + 0.02, c[2] + 0.12], jaw: 0 },
    { label: "profile", eye: [0.16, c[1], c[2] + 0.005], jaw: 0 },
    { label: `open ${(M.jawClamp(L).speech * 180 / Math.PI).toFixed(1)} deg (15 mm)`, eye: [0.02, c[1] + 0.05, c[2] + 0.15], jaw: M.jawClamp(L).speech },
  ];
  const W = SIZE * 2, H = SIZE * 2, sheet = createRaster(W, H, [24, 26, 32]);
  const sh = ellipsoid(marks.cavity.c, marks.cavity.r);
  views.forEach((v, k) => {
    const r = createRaster(SIZE, SIZE, [24, 26, 32]);
    const cam = lookAtCamera({ eye: v.eye, target: c, fov: 24, width: SIZE, height: SIZE });
    const meshes: InspectMesh[] = B.meshes.map((q) => ({ position: posed(q, marks, v.jaw), index: q.ix, color: col(q) }));
    meshes.push({ position: sh.position, index: sh.index, color: [120, 160, 220], xray: 0.12 });
    rasterize(r, cam, meshes, 0.01);
    drawText(r, 10, 10, `${name}  ${v.label}`, [235, 238, 245], 2);
    const ox = (k % 2) * SIZE, oy = Math.floor(k / 2) * SIZE;
    for (let y = 0; y < SIZE; y++) for (let x = 0; x < SIZE; x++) { const s = (y * SIZE + x) * 4, d = ((oy + y) * W + ox + x) * 4; for (let ch = 0; ch < 4; ch++) sheet.rgba[d + ch] = r.rgba[s + ch]!; }
  });
  const t = m.teeth, o = m.occlusion;
  drawText(sheet, 10, H - 24, `${t.shape} size ${t.size.toFixed(2)} wear ${t.wear.toFixed(2)} crowd ${t.crowding.toFixed(2)} L* ${t.shadeL.toFixed(0)} b* ${t.shadeB.toFixed(0)} | class ${o.cls} oj ${(o.overjet * 1000).toFixed(1)} ob ${(o.overbite * 1000).toFixed(1)} mm | marks ${t.marks.map((q) => `${q.tooth}:${q.kind}`).join(" ") || "none"} | ${B.tris} tris`, [200, 206, 220], 1);
  return rasterPng(sheet);
}

if (import.meta.url === `file://${process.argv[1]}`) {
  const out = process.argv[2] ?? "mouth-studio";
  mkdirSync(out, { recursive: true });
  const marks = M.stubMouthMarks();
  const specs = process.argv.slice(3).length ? process.argv.slice(3) : ["her", "him"];
  for (const s of specs) {
    let m: M.CharacterMouth, seed: unknown = s;
    if (s === "her") m = M.HER_MOUTH; else if (s === "him") m = M.HIM_MOUTH;
    else { const [, n, fr] = s.split(":"); seed = Number(n); m = M.mouthOf(seed, { frame: fr === "m" ? "m" : "f" }); }
    const file = `${out}/mouth-${s.replace(/:/g, "-")}.png`;
    writeFileSync(file, renderMouthSheet(s, m, marks, seed));
    console.log(file);
  }
}
