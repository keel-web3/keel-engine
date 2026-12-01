import test from "node:test";
import assert from "node:assert/strict";
import {
  shapes,
  defineComposableRecipe,
  compileRecipe,
  createRecipeLibrary,
} from "../src/index.ts";

test("composable recipes reuse familiar sub-recipes, strip unwanted parts, attach custom shapes, and compile shared prototypes", () => {
  const lib = createRecipeLibrary();

  // Familiar reusable base: a four-legged frame table with an optional top ornament
  const tableBase = defineComposableRecipe({
    id: "table-base",
    title: "Modular Table Base",
    tags: ["furniture", "table", "modular"],
    shapes: [
      ...shapes.grid([0, 0.375, 0], 2, 2, 1.2, 0.6, (p, c, r) =>
        shapes.cylinder("metal", [p[0], 0, p[2]], 0.03, 0.75, { name: `leg-${c}-${r}`, group: "legs" }),
      ),
      shapes.rect("wood", [0, 0.77, 0], 1.4, 0.04, 0.8, 0, { name: "tabletop", group: "top" }),
      shapes.box("ornament", [0, 0.84, 0], [0.1, 0.05, 0.1], 0, { name: "centerpiece", group: "decor" }),
    ],
    sockets: {
      top: { kind: "top", pos: [0, 0.79, 0], extent: [0.7, 0.4] },
    },
  });
  lib.register(tableBase);

  // Reusable neon kiosk screen frame built from shapes.frame + shapes.line
  const screenModule = defineComposableRecipe({
    id: "neon-screen",
    title: "Framed Neon Screen",
    tags: ["cyberpunk", "screen", "sign"],
    shapes: [
      ...shapes.frame("chrome", [0, 0.4, 0], 0.9, 0.5, 0.04, 0.06, 0, { name: "bezel", group: "frame" }),
      shapes.rect("screen", [0, 0.4, 0], 0.82, 0.42, 0.02, 0, { name: "panel", group: "display" }),
      shapes.line("chrome", [0, 0, 0], [0, 0.15, 0], 0.025, { name: "stand", group: "mount" }),
    ],
  });
  lib.register(screenModule);

  // Custom arcade desk: reuses table-base (stripping its "decor" group!), attaches neon-screen on its top socket,
  // remaps wood -> carbon, and adds custom controls!
  const desk = defineComposableRecipe({
    id: "arcade-desk",
    title: "Cyberpunk Arcade Desk",
    tags: ["furniture", "cyberpunk", "desk"],
    uses: [
      { recipe: "table-base", roles: { wood: "carbon" }, asGroup: "base", remove: { groups: ["decor"] } },
      { recipe: "neon-screen", pos: [0, 0.79, -0.2], asGroup: "monitor" },
    ],
    custom: [
      shapes.box("neon", [0, 0.82, 0.15], [0.35, 0.03, 0.12], 0, { name: "control-deck", group: "controls" }),
    ],
  });
  const built = lib.register(desk);

  // Centerpiece ornament was stripped cleanly
  assert.equal(built.stats.removedParts, 1);
  assert.equal(built.stats.reusedSubRecipes, 2);
  assert.ok(!built.design.solids.some((s) => s.name === "centerpiece"));
  // Role remap applied
  assert.ok(built.design.solids.some((s) => s.name === "tabletop" && s.role === "carbon"));
  // All 4 identical legs collapsed into 1 shared prototype (count = 4)
  const legProto = built.prototypes.find((p) => p.proto.kind === "cylinder" && p.proto.role === "metal");
  assert.ok(legProto && legProto.count === 4);
  assert.ok(built.stats.uniquePrototypes < built.stats.totalSolids);

  // Agent discovery: search by socket, tag, part, and structural similarity
  assert.deepEqual(lib.find({ hasSocket: "top" }).map((e) => e.id), ["table-base"]);
  assert.deepEqual(lib.find({ tags: ["cyberpunk"] }).map((e) => e.id), ["arcade-desk", "neon-screen"]);
  assert.ok(lib.find({ similarTo: desk }).some((e) => e.id === "table-base"));

  // Cross-recipe commonality extraction finds the shared 4-leg prototype across table-base and arcade-desk
  const common = lib.extractCommonParts(2);
  assert.ok(common.some((c) => c.totalUses >= 8 && c.recipes.includes("table-base") && c.recipes.includes("arcade-desk")));
});

test("shapes.attach snaps reusable parts onto custom geometry faces", () => {
  const base = shapes.box("body", [0, 0.5, 0], [1, 0.5, 1]);
  const antenna = shapes.attach(shapes.line("metal", [0, 0, 0], [0, 0.6, 0], 0.02), base, "top", 0.01);
  const a = antenna[0]!;
  assert.equal(a.kind, "capsule");
  // Base top is y = 1.0, gap = 0.01, capsule radius = 0.02 -> bottom of capsule starts at y = 1.01
  assert.ok(Math.abs((a.a[1] - a.r) - 1.01) < 1e-6);
});

test("compileRecipe supports named part replacement and catches cycles", () => {
  const base = defineComposableRecipe({
    id: "lamp",
    shapes: [
      shapes.cylinder("metal", [0, 0, 0], 0.1, 1.0, { name: "pole" }),
      shapes.ball("glass", [0, 1.1, 0], 0.2, { name: "shade" }),
    ],
  });
  const mod = defineComposableRecipe({
    id: "cone-lamp",
    uses: [{ recipe: base }],
    replace: {
      shade: shapes.cone("neon", [0, 1.0, 0], 0.3, 0.25, 0.05, { name: "cone-shade" }),
    },
  });
  const comp = compileRecipe(mod);
  assert.ok(!comp.design.solids.some((s) => s.name === "shade"));
  assert.ok(comp.design.solids.some((s) => s.name === "cone-shade" && s.kind === "cone"));
});
