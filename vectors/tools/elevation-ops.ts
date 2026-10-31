// The TypeScript side of the elevation op: what native/keel/test/vectors/elevation_ops.cpp is held to.

import { createHash } from "node:crypto";
import { addHillsSteps, createGrid, elevationOf, gradeCorridor, levelDisc, levelRect, lockGrid, raycast, rangeUnder } from "../../packages/elevation/src/index.ts";
import { d, s, sOf, type Op } from "./tokens.ts";

const sha = (a: Uint8Array | Float32Array | Float64Array): string => s(createHash("sha256").update(Buffer.from(a.buffer, a.byteOffset, a.byteLength)).digest("hex"));

type Shape = { kind: string; x?: number; z?: number; r?: number; width?: number; depth?: number; yaw?: number; height?: number; blend: number; xs?: number[]; zs?: number[]; half?: number; maxGrade?: number; smoothing?: number; ends?: [number | null, number | null]; endFlat?: [number, number] };
type Case = { grid: [number, number, number, number, number, number]; hills: { seed: string | number; amplitude: number; scale?: number; octaves?: number; slice: number }; lock?: boolean; shapes?: Shape[]; probes: [number, number][]; rays: number[][]; boxes: number[][] };

const build: Op = ([text]) => {
    const c = JSON.parse(sOf(text!)) as Case, g = createGrid(...c.grid);
    const steps = addHillsSteps(g, c.hills.seed, { amplitude: c.hills.amplitude, ...(c.hills.scale ? { scale: c.hills.scale } : {}), ...(c.hills.octaves ? { octaves: c.hills.octaves } : {}) }, c.hills.slice);
    while (!steps.next().done);
    const lock = c.lock ? lockGrid(g) : undefined, made: number[] = [];
    for (const p of c.shapes ?? []) {
      const extra = { blend: p.blend, ...(lock ? { lock } : {}), ...(p.height !== undefined ? { height: p.height } : {}) };
      if (p.kind === "disc") made.push(levelDisc(g, p.x!, p.z!, p.r!, extra));
      else if (p.kind === "rect") made.push(levelRect(g, p.x!, p.z!, p.width!, p.depth!, p.yaw!, extra));
      else {
        const line = gradeCorridor(g, p.xs!, p.zs!, { half: p.half!, blend: p.blend, maxGrade: p.maxGrade!, ...(p.smoothing ? { smoothing: p.smoothing } : {}), ends: [p.ends?.[0] ?? undefined, p.ends?.[1] ?? undefined], ...(p.endFlat ? { endFlat: p.endFlat } : {}), ...(lock ? { lock } : {}) });
        made.push(...line.s, ...line.y);
      }
    }
    const e = elevationOf(g);
    const probes = c.probes.flatMap(([x, z]) => [e.heightAt(x, z), ...e.normalAt(x, z)]);
    const rays = c.rays.map((r) => raycast(e, r[0]!, r[1]!, r[2]!, r[3]!, r[4]!, r[5]!, r[6]!, r[7]!));
    const boxes = c.boxes.flatMap((b) => rangeUnder(g, b[0]!, b[1]!, b[2]!, b[3]!, b[4]!, b[5]!));
    return [sha(g.data), sha(lock ?? new Uint8Array()), d(e.min), d(e.max), d(e.slope), sha(new Float64Array(made)), sha(new Float64Array(probes)), sha(new Float64Array(rays)), sha(new Float64Array(boxes))];
};

// The C++ saves its grid and reloads it before reading anything back: the same answer is the test.
export const ELEVATION_OPS: Record<string, Op> = { "elevation.build": build, "elevation.saved": build };
