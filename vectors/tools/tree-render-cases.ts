// The inputs of the tree-render suite. Outputs come from tree-render-ops.ts, only when its source is here: see keel-modules.ts.

import { SPECIES_NAMES } from "./tree-growth-ops.ts";
import { d, s, u, type Tokens } from "./tokens.ts";

type Line = (op: string, input: Tokens) => string;

const COLORS = { trunk: ["#3f2d22", "#5a4230", "#7a5c42"], leaves: ["#3f7a3a", "#5a9a48", "#86ba5e"], spring: ["#f6bacb", "#f9d0dc", "#fde6ec"], autumn: ["#c8562a", "#e08a2e", "#a83a22"], leafScale: 0.22 };
const BLOSSOM = { ...COLORS, blossom: true };
const PLANTER = { y: 0.4, radius: 4, rootReach: 3.6, lip: [3.4, 0.25], wall: { depth: 1.6, flare: 0.08 }, planter: { colors: ["#40382f", "#5a5044", "#6f6558"], hang: 1 } };
const CARVED = { y: 0, radius: 5, lip: [4, 0.1], wall: { depth: 3.2, flare: 0.1 }, surface: [3.9, 0.3, 0.2] };
const HARD = { y: 0, radius: 3, lip: [2.6, 0], wall: { depth: 0.3, flare: 0 }, planter: { hard: true } };
const OPEN = { y: -0.2, radius: 4.4 };
const FLUTES = [[0, 0, 0], [1, 0.3, 7], [12.5, 0.8, 3], [300, 0.05, 11], [2041.25, 1.4, 19999]];

export function TREE_RENDER_CASES(line: Line): string[] {
  const out: string[] = [];
  for (const text of ["", "-roots,-fruit", "roots=off leaves=0", "sway=false,+sway", "-sway,sway=on", "nonsense,-bark", "crownShade=off  rootBreak=off", "-sprays,-clumps,-rootSink"]) out.push(line("tree-render.features", [s(text)]));
  for (const [a, b, c] of [[0, 1, 0.5], [0.25, 0, 0.1], [0.8, 0.1, 2], [1, 2, -3], [-5, 5, 4294967295.5], [0, 1, 7e12]] as const) out.push(line("tree-render.math", [d(a), d(b), d(c)]));
  for (const seed of [0, 1, 0x51f7, 4294967295, -5, 1.5]) out.push(line("tree-render.random", [d(seed)]));
  for (const [e, w, seed] of FLUTES) for (const [x, y, z] of [[0, 0, 0], [1.2, 3.4, -0.7], [-6, 11, 2]]) out.push(line("tree-render.wind", [s(JSON.stringify([e, w, seed, x, y, z, 8, 0.7, 0.33, 2.1]))]));
  const writes: Array<[string, number[]]> = [["clear", []], ["box", [1, 2, 3, 0.5, 0.6, 0.7, 1.1]], ["slab", [1, 2, 3, 0.3, 0.1, 0.4, 0.2, 0.42, 0.05, 0.7]], ["slab", [0, 0, 0, 0, 1, 0, 0.2, 0.4, 0.1, 1]], ["voxel", [1, 2, 3, 0.4, 2.2, 0.6]], ["segment", [0, 0, 0, 0.3, 1, 0.2, 0.08]], ["segment", [0, 2, 0, 0, 1, 0, 0.3]], ["segment", [0, 0, 0, 0, 0, 0, 0.1]], ["segment", [0, 0, 0, 1, 0, 0, -1]], ["blade", [1, 2, 3, 0.1, 0.9, 0.2, 0.3, 0.4, 1.2, 0.05, 2]], ["blade", [1, 2, 3, 0, 0.5, 0, 0.3, 0.5, 0.4, 0, 1]], ["shard", [1, 2, 3, 0.4, 0.3, 0.2, 1.1, 0.4, -0.3]]];
  for (const [kind, args] of writes) out.push(line("tree-render.write", [s(kind), s(JSON.stringify(args))]));
  for (const name of ["wood", "leaf", "blade", "bud", "box", "softBlade", "spray", "needle:pine", "needle:spruce", "needle:redwood", "sprig:pine:10", "sprig:spruce:24", "sprig:redwood:4", "species:palm", "species:cherry", "species:pine"]) out.push(line("tree-render.shape", [s(name)]));
  for (const [kind, species] of [["blossom", ""], ["catkin", "willow"], ["catkin", "oak"], ["cone", "spruce"], ["cone", "pine"], ["mango", ""], ["bell", ""], ["nothing", ""]] as const) out.push(line("tree-render.look", [s(kind), s(species)]));
  const big = { species: "oak", seed: 42, maxNodes: 900 };
  for (const [g, ground] of [PLANTER, CARVED, HARD, OPEN].entries()) for (const trunk of [0.06, 0.3, 0.5, 0.7, 1.1]) for (const seed of [1, 2 + g, 77, 4242]) out.push(line("tree-render.roots", [s(JSON.stringify(big)), d(trunk), s(JSON.stringify(ground)), d(seed)]));
  for (const places of [{ seed: 3, count: 200, inner: 12, outer: 60, variants: 4 }, { seed: 4294967295, count: 90, inner: 5, outer: 40, variants: 8, gap: 4, clump: 0, scale: [0.7, 1.1] }, { seed: 9, count: 60, inner: 0, outer: 25, variants: 1, clump: 1 }]) out.push(line("tree-render.places", [s(JSON.stringify(places))]));
  const year = (species: string, day: number): string => JSON.stringify({ species, day, year: 2026, hemisphere: "north", climate: "temperate" });
  const draws = [{ colors: COLORS }, { colors: BLOSSOM, ground: PLANTER, seed: 5 }, { colors: COLORS, ground: CARVED, features: "-clumps,-sprays" }, { colors: COLORS, ground: HARD, features: "-crownShade,-roots" }, { colors: COLORS, form: "voxel" }, { colors: COLORS, skin: { leaves: ["#88ccee", "#aaddff", "#cceeff"], leafSize: 1.4 } }, { colors: COLORS, features: "-sway,-leaves,-snow,-rootSink" }];
  const motions = [{ elapsed: 0, wind: 0 }, { elapsed: 12.5, wind: 0.6, windDir: 0.9 }, { elapsed: 3, wind: 0.3, field: 0, snow: 0.7 }, { elapsed: 40, wind: 1.2, field: 0.5, snow: 0.2, windDir: 2 }, { elapsed: 8, wind: 0.2, dead: true }];
  const names = [...SPECIES_NAMES];
  for (const [i, species] of names.entries()) {
    const text = s(JSON.stringify({ species, seed: 11 + i * 17, maxNodes: 500 }));
    const cycle = d(9 + (i % 3) * 7.5);
    out.push(line("tree-render.shade", [text, cycle]));
    for (const [n, day] of [20, 100, 165, 290].entries()) {
      const motion = motions[(i + n) % motions.length]!, draw = draws[(i * 3 + n) % draws.length]!;
      out.push(line("tree-render.pose", [text, cycle, s(year(species, day)), s(JSON.stringify(motion)), s(JSON.stringify(draw))]));
    }
    out.push(line("tree-render.pose-limb", [text, cycle, s(year(species, 165)), s(JSON.stringify(motions[1])), s(JSON.stringify({ colors: COLORS })), u(1)]));
    for (const level of [0, 1, 2]) {
      out.push(line("tree-render.bake", [text, cycle, s(JSON.stringify(COLORS)), u(level)]));
      out.push(line("tree-render.bake-limb", [text, cycle, s(JSON.stringify(COLORS)), u(level), u(level)]));
    }
    out.push(line("tree-render.shared", [text, cycle, s(JSON.stringify(COLORS))]));
  }
  return out;
}
