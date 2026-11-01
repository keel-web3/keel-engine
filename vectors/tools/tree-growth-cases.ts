// The inputs of the tree-growth suite. Outputs come from tree-growth-ops.ts, only when its source is here: see keel-modules.ts.

import { SPECIES_NAMES } from "./tree-growth-ops.ts";
import { d, s, u, type Tokens } from "./tokens.ts";

type Line = (op: string, input: Tokens) => string;

export function TREE_GROWTH_CASES(line: Line): string[] {
  const out: string[] = [];
  for (let n = 2; n <= 7001; n += 37) out.push(line("js.log2", [d(n)]));
  for (const x of [0, -0, 1, 2, 0.5, 1e-310, 1e300, -1, Infinity, Number.NaN]) out.push(line("js.log2", [d(x)]));
  for (let i = 1; i < 200; i += 1) out.push(line("js.cbrt", [d(i / 200.5)]));
  for (const id of [...SPECIES_NAMES, "nonsense"]) out.push(line("tree-growth.species", [s(id)]));
  const mixes = [{ cherry: 80, oak: 20 }, { pine: 1, willow: 1, nope: 9 }, { maple: 3, spruce: 2, birch: 5 }, { palm: 5, oak: 4 }, { oak: -1 }, { acacia: 1, redwood: 1 }];
  for (const mix of mixes) out.push(line("tree-growth.blend", [s(JSON.stringify(mix))]));
  const trees: unknown[] = [];
  for (const [i, species] of [...SPECIES_NAMES, "nonsense"].entries()) trees.push({ species, seed: 7 + i * 31, maxNodes: 900 });
  trees.push({ species: "oak", seed: 42 }, { species: "cherry", seed: 4294967295, maxNodes: 2400 }, { species: "pine", seed: -5, maxNodes: 2400 }, { species: "palm", seed: 11 }, { species: "willow", seed: 3, maxNodes: 40 });
  for (const mix of mixes.slice(0, 4)) trees.push({ species: "ignored", seed: 9, maxNodes: 1500, mix });
  for (const tree of trees) {
    const text = s(JSON.stringify(tree));
    out.push(line("tree-growth.grow", [text]), line("tree-growth.parts", [text]));
    for (const limb of [0, 2]) out.push(line("tree-growth.limb", [text, u(limb)]));
    out.push(line("tree-growth.steps", [text, u(5)]));
    for (const age of [0, 0.03, 0.2, 0.55, 0.92, 0.985, 1]) out.push(line("tree-growth.age", [text, d(age), d(120)]));
    for (const cycle of [0.2, 2.5, 9, 15.25, 21.7, 24, 26, 40]) {
      out.push(line("tree-growth.frame", [text, d(cycle), s("{}")]));
    }
    out.push(line("tree-growth.frame", [text, d(14), s(JSON.stringify({ ground: -0.4 }))]), line("tree-growth.frame", [text, d(24.5), s(JSON.stringify({ grand: true }))]), line("tree-growth.frame", [text, d(12), s(JSON.stringify({ grand: 0.4, ground: 0.2 }))]));
    out.push(line("tree-growth.bend", [text, d(14), s(JSON.stringify([{ node: 40, weight: 3 }, { node: 90, weight: -1 }, { node: 0, weight: 5 }, { node: 999999, weight: 5 }, { node: 150, weight: 0.2 }]))]));
    out.push(line("tree-growth.sectors", [text, s("[3,1]"), s("oak")]), line("tree-growth.sectors", [text, s("[0.5,0.3,0.2]"), s("cherry")]));
  }
  for (const species of SPECIES_NAMES) {
    for (const [day, hemisphere, climate] of [[1, "north", "temperate"], [75, "north", "alpine"], [120, "south", "maritime"], [200, "equatorial", "monsoon"], [290, "north", "desert"], [330, "south", "highland"], [365, "north", "elsewhere"]] as const) {
      out.push(line("tree-growth.year", [s(species), d(day), d(2026 + day), s(hemisphere), s(climate)]));
    }
  }
  const scenes = [{ grow: { species: "oak", seed: 21, maxNodes: 1400 }, cycle: 16, script: [{ steps: 60, wind: 0.5, dir: 0.7 }, { steps: 40, wind: 0.9, snow: 0.4 }] }, { grow: { species: "willow", seed: 4, maxNodes: 900 }, cycle: 20.5, script: [{ cycle: 21, steps: 80, wind: 1, loads: [{ node: 30, mass: 40 }] }] }, { grow: { species: "pine", seed: 8, maxNodes: 1200 }, cycle: 12, options: { gale: 60, wood: { strength: 400000 } }, script: [{ steps: 120, wind: 1, dir: 2 }, { cycle: 12.5, steps: 30, wind: 0.2 }] }];
  for (const scene of scenes) out.push(line("tree-growth.drive", [s(JSON.stringify(scene))]));
  return out;
}
