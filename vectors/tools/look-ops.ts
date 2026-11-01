// The TypeScript side of the look and sprite ops: what native/keel/test/vectors/look_ops.cpp is held to.

import { createHash } from "node:crypto";
import { auditSpecimen, SPRITE_CAMERA, SPRITE_LOOK, compileObject, createLookTable, paintRoles, readSpecimen, specimenSprite, spriteFraming, type SpecimenProgram } from "../../packages/bake/src/index.ts";
import { SCREENS } from "../../packages/core/src/index.ts";
import { d, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

const sha = (a: Uint8Array | Uint32Array | Float64Array): string => s(createHash("sha256").update(Buffer.from(a.buffer, a.byteOffset, a.byteLength)).digest("hex"));
const parsed = (token: string): unknown => JSON.parse(sOf(token));
const texture = (t: { width: number; height: number; data?: Uint32Array; rgba?: Uint8Array }): Tokens => [u(t.width), u(t.height), sha((t.data ?? t.rgba)!)];

type Paint = { decal?: { decal: { texels: number[] | Uint8Array } } } | null;
function decals(layer: Paint[]): never {
  return layer.map((p) => (p?.decal ? { ...p, decal: { ...p.decal, decal: { ...p.decal.decal, texels: new Uint8Array(p.decal.decal.texels) } } } : p)) as never;
}

/** One texture alone: the C++ asks for that one and no other. */
function oneTexture([ramp, calls, name]: Tokens): Tokens {
  const t = createLookTable({ rampLength: uOf(ramp!) });
  for (const c of parsed(calls!) as Array<{ add?: Paint[]; ramp?: never }>) { if (c.add) t.add(decals(c.add)); else t.ramp(c.ramp!); }
  const pick = { palette: () => t.palette(), looks: () => t.texture(), paints: () => t.paintTexture(), places: () => t.placeTexture(), decals: () => t.decalTexture() }[sOf(name!)]!;
  return texture(pick());
}

function table([ramp, calls]: Tokens): Tokens {
  const t = createLookTable({ rampLength: uOf(ramp!) });
  const returned = (parsed(calls!) as Array<{ add?: Paint[]; ramp?: never }>).map((c) => u(c.add ? t.add(decals(c.add)) : t.ramp(c.ramp!)));
  return [...returned, u(t.count), u(t.colours), u(t.ramps), u(t.paints), u(t.decals), u(t.placements), u(t.version), ...texture(t.palette()), ...texture(t.texture()), ...texture(t.paintTexture()), ...texture(t.placeTexture()), ...texture(t.decalTexture())];
}

const lookOf = (name: string) => (name === "noshadows" ? { ...SPRITE_LOOK, shadows: false } : name === "nocast" ? { ...SPRITE_LOOK, cast: false } : SPRITE_LOOK);

export const LOOK_OPS: Record<string, Op> = {
  "look.table": table,
  "look.texture": oneTexture,
  "look.roles": ([look]) => {
    const t = createLookTable({ rampLength: 5 });
    return [u(t.add(paintRoles(parsed(look!) as never))), ...texture(t.paintTexture()), ...texture(t.texture())];
  },
  "screen.tile": ([id]) => {
    const out = new Float64Array(64 * 64);
    for (let y = 0; y < 64; y += 1) for (let x = 0; x < 64; x += 1) out[y * 64 + x] = SCREENS[sOf(id!) as keyof typeof SCREENS].at(x, y);
    return [sha(out)];
  },
  "sprite.framing": ([program, seed, size]) => {
    const p = readSpecimen(parsed(program!)) as SpecimenProgram, f = spriteFraming(p, compileObject(p, sOf(seed!)), uOf(size!));
    return [f.zoom, f.row, ...f.center, f.shadow.cx, f.shadow.cy, f.shadow.rx, f.shadow.ry, f.body.side, f.body.up, f.body.down].map(d);
  },
  "sprite.draw": ([program, seed, size, phase, view, views, look]) => {
    const v = specimenSprite(readSpecimen(parsed(program!)) as SpecimenProgram, sOf(seed!), uOf(phase!), uOf(view!), uOf(views!), uOf(size!), SPRITE_CAMERA, lookOf(sOf(look!)));
    return [sha(v.pixels), sha(v.shades)];
  },
  "sprite.audit": ([program, seed]) => {
    const a = auditSpecimen(readSpecimen(parsed(program!)) as SpecimenProgram, sOf(seed!));
    return [a.turnRatio, a.thinnestView, a.fill.width, a.fill.height, a.uniquePhases, a.movingPixels, a.loopCloses ? 1 : 0, a.outlineShare, a.bodyPixels].map(d);
  },
};
