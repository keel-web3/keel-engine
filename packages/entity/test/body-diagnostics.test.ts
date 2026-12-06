// Break -> red, restore -> ok, on synthetic parts: the seam rays, see-through, cloth stretch (body-diagnostics.ts).
import { describe, expect, test } from "bun:test";
import { bodyViews, clothStretch, defineSeams, findHoles, measureSeam, renderIds, type DiagPart } from "../src/body-diagnostics.ts";

/** A closed tube round the y axis from y0 to y1 (capped). */
function tube(id: string, y0: number, y1: number, r: number, o: Partial<DiagPart> = {}, n = 48, rows = 12): DiagPart {
  const P: number[] = [], I: number[] = [];
  for (let j = 0; j <= rows; j++) for (let i = 0; i < n; i++) { const a = i / n * 2 * Math.PI; P.push(Math.cos(a) * r, y0 + (y1 - y0) * j / rows, Math.sin(a) * r); }
  for (let j = 0; j < rows; j++) for (let i = 0; i < n; i++) { const a = j * n + i, b = j * n + (i + 1) % n, c = a + n, d = b + n; I.push(a, c, b, b, c, d); }
  for (const [y, row] of [[y0, 0], [y1, rows]] as const) { const k = P.length / 3; P.push(0, y, 0); for (let i = 0; i < n; i++) I.push(k, row * n + i, row * n + (i + 1) % n); }
  return { id, position: Float32Array.from(P), index: Uint32Array.from(I), kind: "garment", chain: "trunk", ...o };
}
const lm = { low: [0, 0, 0] as const, high: [0, 1, 0] as const };
const SEAM = defineSeams([{ id: "waist", relation: "attached-to", a: "top", b: "bottom", axis: ["low", "high"], radius: .3, window: .04 }])[0]!;

describe("seams", () => {
  test("overlapping top over bottom: ok", () => {
    const r = measureSeam([tube("bottom", 0, .52, .15), tube("top", .5, 1, .16)], lm, SEAM);
    expect(r.status).toBe("ok");
  });
  test("a 1 cm band between top and bottom: red, visible gap >= 8 mm", () => {
    const r = measureSeam([tube("bottom", 0, .5, .15), tube("top", .51, 1, .15)], lm, SEAM);
    expect(r.status).toBe("red");
    expect(r.visibleGap).toBeGreaterThan(.008);
  });
  test("the same band hidden behind a seat-like shell (another chain in front): visible 0, still red by its geometry", () => {
    const r = measureSeam([tube("bottom", 0, .5, .15), tube("top", .51, 1, .15), tube("seat", .3, .7, .2, { kind: "prop", chain: "prop" })], lm, SEAM);
    expect(r.visibleGap).toBe(0);
    expect(r.maxGap).toBeGreaterThan(.008);
    expect(r.gap).toBe(r.maxGap);
    expect(r.status).toBe("red");
  });
  test("a raised maxGap does not excuse a visible gap: visibleMax (default 2 mm) judges what a camera sees", () => {
    const parts = [tube("bottom", 0, .5, .15), tube("top", .51, 1, .15)];
    const wide = defineSeams([{ id: "waist", relation: "attached-to", a: "top", b: "bottom", axis: ["low", "high"], radius: .3, window: .04, maxGap: .14 }])[0]!;
    expect(measureSeam(parts, lm, wide).status).toBe("red");   // 1 cm visible band, default visibleMax 2 mm
    const lax = defineSeams([{ id: "waist", relation: "attached-to", a: "top", b: "bottom", axis: ["low", "high"], radius: .3, window: .04, maxGap: .14, visibleMax: .02 }])[0]!;
    expect(measureSeam(parts, lm, lax).status).toBe("ok");
    // a wide axial gap hidden from the camera passes with a raised maxGap
    expect(measureSeam([...parts, tube("seat", .3, .7, .2, { kind: "prop", chain: "prop" })], lm, wide).status).toBe("ok");
  });
  test("a missing landmark is not ok", () => {
    expect(measureSeam([tube("bottom", 0, .5, .15), tube("top", .5, 1, .15)], { low: [0, 0, 0] }, SEAM).status).not.toBe("ok");
  });
});

describe("see-through", () => {
  test("a floating piece is a red loose piece; joined, it is not", () => {
    const body = tube("body", 0, 1, .15, { kind: "body" });
    const count = (parts: DiagPart[]) => bodyViews([0, 0, 1]).reduce((n, v) => n + findHoles(parts, renderIds(parts, v, 256)).pieces.filter(p => p.status === "red").length, 0);
    expect(count([body, tube("cuff", 1.1, 1.3, .1)])).toBeGreaterThan(0);
    expect(count([body, tube("cuff", .95, 1.3, .1)])).toBe(0);
  });
});

describe("cloth stretch", () => {
  const sheet = (k: number, collapse = 1) => {
    const P: number[] = [], R: number[] = [], I: number[] = [], n = 20;
    for (let j = 0; j <= n; j++) for (let i = 0; i <= n; i++) { R.push(i * .01, j * .01, 0); P.push(i * .01 * (i > 10 ? k : 1) + (i > 10 ? .1 * (1 - k) : 0), j * .01 * (j < 3 ? collapse : 1), 0); }
    for (let j = 0; j < n; j++) for (let i = 0; i < n; i++) { const a = j * (n + 1) + i; I.push(a, a + 1, a + n + 1, a + 1, a + n + 2, a + n + 1); }
    return { id: "denim", kind: "garment" as const, position: Float32Array.from(P), rest: Float32Array.from(R), index: Uint32Array.from(I) };
  };
  test("unstretched: ok", () => { expect(clothStretch(sheet(1)).every(f => f.status === "ok")).toBe(true); });
  test("half the panel stretched 1.4x: red", () => { expect(clothStretch(sheet(1.4)).find(f => f.rule === "cloth:stretch")?.status).toBe("red"); });
  test("a fold crushed to 40 %: collapse red", () => { expect(clothStretch(sheet(1, .4)).find(f => f.rule === "cloth:collapse")?.status).toBe("red"); });
  test("a knit's own limits pass 1.3x", () => { expect(clothStretch({ ...sheet(1.3), stretch: { amber: 1.25, red: 1.5 } }).find(f => f.rule === "cloth:stretch")?.status).not.toBe("red"); });
});
