// The TypeScript side of the specimen ops: what native/keel/test/vectors/specimen_ops.cpp is held to.
// Arrays are sha256 of their little-endian bytes, the same bytes on every host.

import { createHash } from "node:crypto";
import { compileObject, expandPrimitivePattern, lookMesh, mergeMeshes, readSpecimen, specimenAtDetail, specimenParts, worldsBounds, type SpecimenPart, type SpecimenProgram } from "../../packages/bake/src/index.ts";
import { SPECIMEN_PROGRAM_NATIVE, decode, encode, encodeSchema, schemaId } from "../../packages/codec/src/index.ts";
import { motionAt } from "../../packages/particles/src/index.ts";
import { canonicalJson } from "../../packages/replay/src/run.ts";
import { d, dOf, s, sOf, u, uOf, type Op, type Tokens } from "./tokens.ts";

type Typed = Float32Array | Float64Array | Uint32Array | Uint8Array;
const hex = (a: Typed): string => createHash("sha256").update(Buffer.from(a.buffer, a.byteOffset, a.byteLength)).digest("hex");
const joined = (list: Typed[]): string => {
  const h = createHash("sha256");
  for (const a of list) h.update(Buffer.from(a.buffer, a.byteOffset, a.byteLength));
  return h.digest("hex");
};
const parsed = (token: string): unknown => JSON.parse(sOf(token));

function meshTokens(m: { positions: Float32Array; normals: Float32Array; attrs: Float32Array; bodies: Float32Array; indices: Uint32Array }): Tokens {
  return [u(m.positions.length / 3), u(m.indices.length), ...[m.positions, m.normals, m.attrs, m.bodies, m.indices].map((a) => s(hex(a)))];
}

function compile([program, seed, detail]: Tokens): Tokens {
  const o = compileObject(readSpecimen(parsed(program!)) as SpecimenProgram, sOf(seed!), uOf(detail!) as 0 | 1 | 2);
  const bones = o.skeletons.map((k) => new Float64Array(Object.values(k.bones).flatMap((b) => [...b.p, ...b.m])));
  const particles = o.particles.map((f) => new Float64Array(f.flatMap((p) => [...p.p, p.size, p.light])));
  const ramps = o.particles.flatMap((f) => f.map((p) => p.ramp)).join(",");
  const volumes = o.volumes.map((v) => v.data.subarray(0, v.count * 10));
  return [...o.center.map(d), d(o.radius), u(o.meshes[0]!.positions.length / 3),
    s(joined(o.meshes.map((m) => m.positions))), s(joined(o.meshes.map((m) => m.normals))), s(joined(o.meshes.map((m) => m.attrs))),
    s(joined(o.meshes.map((m) => m.bodies))), s(joined(o.meshes.map((m) => m.indices))), s(joined(o.meshes.map((m) => m.parts))),
    s(joined(bones)), s(joined(particles)), s(createHash("sha256").update(ramps).digest("hex")), s(joined(volumes))];
}

/** One part as it stands in the whole object: the C++ answers this by building that part alone, so a pass means alone equals whole. */
function partOfWhole([program, seed, detail, index, frame]: Tokens): Tokens {
  const m = compileObject(readSpecimen(parsed(program!)) as SpecimenProgram, sOf(seed!), uOf(detail!) as 0 | 1 | 2).meshes[uOf(frame!)]!;
  const want = uOf(index!), at: number[] = [];
  for (let v = 0; v < m.parts.length; v += 1) if (m.parts[v] === want) at.push(v);
  const pick = (a: Float32Array, n: number): Float32Array => new Float32Array(at.flatMap((v) => Array.from(a.subarray(v * n, v * n + n))));
  return [u(at.length), s(hex(pick(m.positions, 3))), s(hex(pick(m.normals, 3))), s(hex(pick(m.attrs, 4))), s(hex(pick(m.bodies, 3)))];
}

/** The part table's rule, written again here so the C++ is held to it. The level map is proved: each level part must be its full part. */
function manifest([program, level]: Tokens): Tokens {
  const p = readSpecimen(parsed(program!)) as SpecimenProgram, L = uOf(level!) as 0 | 1 | 2, seen = new Map<string, number>();
  const name = (joint: string, finish: string | undefined, kind: string): string => {
    const stem = `${joint}.${finish ? `${finish}.` : ""}${kind}`, n = seen.get(stem) ?? 0;
    seen.set(stem, n + 1);
    return `${stem}[${n}]`;
  };
  const finish = (m: number | undefined): string | undefined => p.materials?.[m ?? 0]?.finish;
  const plain = (part: SpecimenPart): string => { const { detail: _, ...rest } = part; return canonicalJson(rest); };
  const whole: Array<{ part: SpecimenPart; tier: number }> = [...p.parts.map((part) => ({ part, tier: part.detail ?? 0 }))];
  for (const q of p.patterns ?? []) for (const part of expandPrimitivePattern(q)) whole.push({ part, tier: Math.max(q.detail ?? 0, q.part.detail ?? 0) });
  const atLevel = specimenParts(specimenAtDetail(p, L)), mesh = compileObject(p, "0x5eed", L).meshes[0]!;
  const out: string[] = [];
  let id = 0;
  whole.forEach(({ part, tier }, full) => {
    const path = name(part.joint ?? "root", finish(part.material), part.kind);
    if (tier > L) return;
    if (plain(atLevel[id]!) !== plain(part)) throw new Error(`level part ${id} isn't full part ${full}`);
    let vertices = 0, indices = 0;
    for (let v = 0; v < mesh.parts.length; v += 1) if (mesh.parts[v] === id) vertices += 1;
    for (let i = 0; i < mesh.indices.length; i += 3) if (mesh.parts[mesh.indices[i]!] === id) indices += 3;
    out.push(`${path}|structure|${id}|${full}|${tier}|${vertices}|${indices}`);
    id += 1;
  });
  if (id !== atLevel.length) throw new Error("level map misses parts");
  let level_ = 0;
  (p.dynamics ?? []).forEach((e, n) => { const path = name(e.joint, finish(e.material), e.kind), tier = e.detail ?? 0; if (tier <= L) out.push(`${path}|matter|${1000 + level_++}|${1000 + n}|${tier}|-1|-1`); });
  level_ = 0;
  (p.emitters ?? []).forEach((e, n) => { const path = name(e.joint, undefined, e.kind), tier = e.detail ?? 0; if (tier <= L) out.push(`${path}|effect|${2000 + level_++}|${2000 + n}|${tier}|-1|-1`); });
  return out.map(s);
}

export const SPECIMEN_OPS: Record<string, Op> = {
  "specimen.schema": () => [s(schemaId(SPECIMEN_PROGRAM_NATIVE)), s(hex(encodeSchema(SPECIMEN_PROGRAM_NATIVE)))],
  "specimen.pack": ([program]) => {
    const bytes = encode(SPECIMEN_PROGRAM_NATIVE, parsed(program!) as never);
    return [s(hex(bytes)), s(canonicalJson(decode(SPECIMEN_PROGRAM_NATIVE, bytes)))];
  },
  "specimen.read": ([program]) => {
    try {
      const read = readSpecimen(parsed(program!));
      return [s(canonicalJson(read)), s(canonicalJson(specimenParts(read)))];
    } catch (e) {
      return [s("refused"), s((e as Error).message)];
    }
  },
  "specimen.compile": compile,
  "specimen.compile-matter": compile,
  "specimen.saved": compile,
  "specimen.compile-matter.saved": compile,
  "specimen.manifest": manifest,
  "specimen.part": partOfWhole,
  "specimen.shared": ([program, seed]) => {
    const p = readSpecimen(parsed(program!)) as SpecimenProgram;
    return [u(compileObject(p, sOf(seed!)) === compileObject(p, sOf(seed!)) ? 1 : 0)];
  },
  "particles.motion": ([p0, v0, vinf, drag, curl, gravity, tau, period]) => {
    const out = new Float64Array(6);
    motionAt(parsed(p0!) as never, parsed(v0!) as never, parsed(vinf!) as never, dOf(drag!), dOf(curl!), dOf(gravity!), dOf(tau!), dOf(period!), out);
    return Array.from(out, d);
  },
  "mesh.look": ([world, options]) => meshTokens(lookMesh(parsed(world!) as never, parsed(options!) as never)),
  "mesh.merge": ([worlds]) => meshTokens(mergeMeshes((parsed(worlds!) as never[]).map((w) => lookMesh(w)))),
  "mesh.bounds": ([worlds, options]) => worldsBounds(parsed(worlds!) as never, parsed(options!) as never).map(d),
};
