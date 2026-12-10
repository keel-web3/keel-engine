// keel/surface-classes@1.5.0: the engine's global surface classes and class-pair laws, seeded from the contact numbers
// in use on keel-contact (bdc19e18) and SKYWAY 7650f125, so the recipe system reads exactly what the solver and the
// gate read today (test/contact-classes.test.ts pins every one):
//   layer-solver.ts DEFAULT_LAYER_RULES          -> allowance   (the solver pushes only beyond it)
//   body-contact.ts BODY_CONTACT_TOLERANCES      -> tolerance / touch / slide (the gate's readings)
//   SKYWAY cars/contact-layers.ts CONTACT_TOLERANCES, cars/boundary-sets.ts layer allowances
// Where today's solver and gate disagree on one contact (lounge cushion: solver 4 mm, gate 12 mm; door: 2 / 5 mm;
// shell: 2 / 10 mm) both numbers are kept, as allowance and tolerance; NOTES lists them as candidates for one law.
//
// Friction, priority, stiffness and settle do not change any reading yet (P5 uses them); they are first estimates.
//
// 1.2.0 (collision contract, pairing/recipes/COLLISION-CONTRACT.md, approved 2026-12-05): every law gains `behaviour`
// (solid / soft / ignore) and the per-tier tolerance column `tierTolerance { hero, mid, far }`. No row sets them yet:
// both are derived (classes.ts deriveBehaviour; mid / far = the pixel floor at SCREEN_TIERS), so no existing number
// changes: seats, hair x seat, hair x skin and cloth are soft; * x rigid, skin x skin and floors solid; hair x hair ignore.
//
// 1.3.0 (P4 sit, approved 2026-12-05): foam load curves on the seat classes and the tissue's half pressure, read only by
// the sit solve (sit.ts). One value per class for every car; a car whose seat should feel different takes a named
// override (collision contract) with `ifdScale`, never a class per car. No law changes. First estimates within the
// published ranges, to be measured: automotive HR cushion foam IFD25 150-300 N with sag (IFD65/IFD25) 2.4-3.2 at 50-80 mm
// over the pan (ASTM D3574 B1; supplier seat specs); lounge cushions firmer and thinner; bolsters firmer than the
// cushion. Tissue: seated gluteal tissue takes half its give near 5 kPa (MRI seated-compression studies report ~40-60 %
// thickness loss at 10-20 kPa interface pressure); garments are thin and stiff (padding, not tissue).
//
// 1.4.0 (seated tissue rows, accepted 2026-12-05): skin.glute / skin.thigh with cited compressions; class-level
// `unverified` marks the values no source pins yet (amber in the sit report).
//
// 1.5.0 (strands on layered clothing, SYSTEM.md §9, owner): hair never passes through the first clothing layer it lies
// on. strand x fabric is `solid` (was derived soft) with no allowance and a 2 mm reading: a strand rests ON the cloth.
// The collision contract (collision.ts, "garment stack") pairs a strand only with the outermost garment layer at each
// body region, or with the layer a named tuck ("hair.tuck", "under:<layer>") puts it on; the layers beneath are
// compiled out. Friction is a row per fabric, equal to today's derived geometric mean of the class estimates, flagged
// unverified: the hair-on-textile tribology reachable as abstracts (head-scarf hair friction: cotton highest, nylon
// lower; Schwartz & Knowlton, J. Soc. Cosmet. Chem. 14 (1963), capstan on wool challis) supports the order, not the
// numbers. Nothing else changes; rows set no new phases.

import { defineClassTable, type FrozenClassTable } from "./classes.ts";

const drape = (stickBelow: number, rest: number) => ({ mode: "drape" as const, stickBelow, rest });

export const SURFACE_CLASSES: FrozenClassTable = defineClassTable({
  id: "keel/surface-classes", version: "1.5.0",
  classes: [
    // a body's own surface
    { id: "skin", kind: "skin", compress: .003, halfPressure: 5000, priority: 50, friction: { static: .8, kinetic: .6 }, note: "bare skin, and a body proxy with no garment over it" },
    // 1.4.0: seated soft tissue (the sit solve's per-region tissue under the garment; anatomy M2 draws it).
    // skin.glute, the tissue under the ischial tuberosity. compress .038: 70 % of the 53.9 +/- 9.3 mm unloaded total
    //   (Slade et al., ISMRM 2023 abstract 2778, MRI, n = 22), between the measured 47-48 % at 30 % body weight (Slade
    //   2023; Mogale et al., Front. Phys. 11:1209538, 2023) and 64.2 +/- 9.1 % seated (Mogale 2023, ultrasound, n = 26),
    //   muscle-tendon up to 72-73 %. halfPressure 2400 Pa: the hyperbola through the cited Ogden fit (Mogale 2023:
    //   mu 1.07 kPa, alpha 6.39) at 47 % and 64 % reductions, read as uniaxial nominal stress = interface pressure; that
    //   reading is an assumption (the studies report no interface pressure), so it is unverified.
    { id: "skin.glute", compress: .038, halfPressure: 2400, unverified: ["halfPressure"], note: "seated gluteal tissue under the ischia; sources above" },
    // skin.thigh, the posterior thigh under the femur. Cited: ~22 % seated thickness change at the proximal thigh
    //   (Mogale 2023). Not cited: the absolute thickness (taken from the sit body's own thigh, ~63 mm under the femur for
    //   Her) and the pressure curve (the glute's), so both values are unverified.
    { id: "skin.thigh", compress: .020, halfPressure: 2400, unverified: ["compress", "halfPressure"], note: "seated posterior-thigh tissue; sources above" },
    // garments (a body proxy under a garment takes the outer garment's class)
    { id: "fabric", kind: "cloth", thickness: .001, compress: .001, halfPressure: 20000, stiffness: .2, priority: 30, friction: { static: .55, kinetic: .4 }, settle: drape(.05, 0) },
    { id: "fabric.denim", thickness: .0012, friction: { static: .6, kinetic: .45 }, note: "thickness: Juciene, Dobilaite, Kazlauskaite, Influence of Industrial Washing on Denim Properties, Materials Science (Medziagotyra) 12(4), 2006, Table 3: 1/2-twill denim, 371 g/m2, 1.20 mm unwashed (FAST, 1.96 Pa); 1.12 to 1.35 mm washed (410-423 g/m2). Friction is a first estimate." },
    { id: "fabric.leather", thickness: .001, compress: .0005, friction: { static: .5, kinetic: .35 }, settle: drape(.04, .0005) },
    { id: "fabric.cotton", thickness: .0006 },
    { id: "fabric.knit", thickness: .0015, compress: .0015, friction: { static: .65, kinetic: .5 } },
    { id: "fabric.nylon", thickness: .0004, compress: .0004, friction: { static: .35, kinetic: .25 }, settle: drape(.03, 0) },
    // strands: hair guides, hem and edge chains
    { id: "strand", kind: "strand", thickness: .001, compress: 0, priority: 10, friction: { static: .3, kinetic: .2 }, settle: drape(.05, 0) },
    { id: "strand.hair" },
    { id: "strand.hem" },
    // seats and soft trim
    { id: "seat", kind: "compliant", compress: .010, foam: { depth: .070, ifd25: 220, sag: 2.8 }, stiffness: .3, priority: 80, friction: { static: .7, kinetic: .5 } },
    { id: "seat.foam", note: "cushion" },
    { id: "seat.foam.back", foam: { depth: .050, ifd25: 150, sag: 2.6 }, note: "seat back and headrest" },
    // 1.1.0: .008 -> .012 (contact engineer, NOTES 2026-12-05 12:10 "bolster compression law"): a side bolster is firmer
    // per unit load but thicker (40-60 mm over the frame) and takes side load on a small patch.
    { id: "seat.foam.bolster", compress: .012, foam: { depth: .050, ifd25: 300, sag: 3 } },
    { id: "seat.foam.lounge", compress: .004, foam: { depth: .040, ifd25: 400, sag: 2.4 }, note: "the VOLTZ lounge chair's firmer cushion" },
    { id: "upholstery", kind: "compliant", compress: .003, foam: { depth: .010, ifd25: 400, sag: 2.4 }, stiffness: .5, priority: 80, friction: { static: .6, kinetic: .45 } },
    { id: "upholstery.headliner" },
    // hard things
    { id: "rigid", kind: "rigid", compress: 0, stiffness: 1, priority: 100, friction: { static: .45, kinetic: .35 } },
    { id: "rigid.metal" },
    { id: "rigid.panel", thickness: .03, note: "a single-sided generated panel, read as a 3 cm skin" },
    { id: "rigid.panel.door" },
    { id: "rigid.panel.sill" },
    { id: "rigid.wheel", friction: { static: .9, kinetic: .7 } },
    { id: "rigid.frame", note: "furniture frames (the lounge chair's)" },
    { id: "rigid.prop", priority: 20, note: "props and affordance tops a hand rests on (armrest, handle, rail)" },
    { id: "glass", kind: "rigid", compress: 0, stiffness: 1, priority: 100, friction: { static: .2, kinetic: .15 } },
    { id: "ceramic", kind: "rigid", compress: 0, stiffness: 1, priority: 20, friction: { static: .5, kinetic: .4 } },
    { id: "surface", kind: "rigid", compress: 0, stiffness: 1, priority: 100, friction: { static: .45, kinetic: .35 }, note: "work tops: desks, counters, tables" },
    { id: "surface.laminate" },
    { id: "floor", kind: "rigid", compress: 0, stiffness: 1, priority: 100, friction: { static: .7, kinetic: .6 }, slide: .012 },
    { id: "floor.concrete" },
    { id: "floor.deck" },
    { id: "floor.footwell" },
  ],
  pairs: [
    // body on seats (DEFAULT_LAYER_RULES seat.* 10 mm; the gate reads 12 mm: body-contact foam, SKYWAY seat/seatTouch)
    { a: "skin", b: "seat", law: { allowance: .010, tolerance: .012, touch: .012 } },
    { a: "fabric", b: "seat", law: { allowance: .010, tolerance: .012, touch: .012 } },
    // the lounge cushion: loungeChairSet allowance 4 mm, LOUNGE_CONTACT_RULES 12 mm
    { a: "skin", b: "seat.foam.lounge", law: { allowance: .004, tolerance: .012, touch: .012 } },
    { a: "fabric", b: "seat.foam.lounge", law: { allowance: .004, tolerance: .012, touch: .012 } },
    // 1.1.0, the bolster compression law (contact engineer, NOTES 2026-12-05 12:10): a thigh on the side bolster.
    // Seated (static): foam 8-12 mm + lateral thigh tissue 3-5 mm + denim 1 mm = 15 mm; tolerance + 6 mm.
    { a: "skin", b: "seat.foam.bolster", law: { allowance: .015, tolerance: .021 } },
    { a: "fabric", b: "seat.foam.bolster", law: { allowance: .015, tolerance: .021 } },
    // Getting in / out: the thigh drags over the bolster top carrying body weight (foam toward densification, 25-30 mm,
    // + tissue): 30 mm as a transient, red only when held above it for more than 0.25 s (15 ticks).
    { a: "skin", b: "seat.foam.bolster", during: ["transfer", "egress", "stand"], law: { allowance: .030, tolerance: .036, hold: .25 } },
    { a: "fabric", b: "seat.foam.bolster", during: ["transfer", "egress", "stand"], law: { allowance: .030, tolerance: .036, hold: .25 } },
    // hair on the seat back (DEFAULT_LAYER_RULES hair seat.back* 5 mm; the gate's head-into-seat reads hair at 12 mm)
    { a: "strand", b: "seat", law: { allowance: .005, tolerance: .012 } },
    // self contact (DEFAULT_LAYER_RULES self: 3 mm; body-contact skin / hand 3 mm, hair 5 mm)
    { a: "skin", b: "skin", law: { allowance: .003, tolerance: .003 } },
    { a: "strand", b: "skin", law: { allowance: .003, tolerance: .005 } },
    // 1.5.0 strands on layered clothing (SYSTEM.md §9): solid against the outer layer, never into it; the layers beneath
    // are not paired at all (collision.ts garment stack). Friction per fabric, unverified (see the header).
    { a: "strand", b: "fabric", law: { behaviour: "solid", allowance: 0, skin: .001, tolerance: .002, friction: { static: .406, kinetic: .283 } }, unverified: ["friction"] },
    { a: "strand", b: "fabric.knit", law: { friction: { static: .442, kinetic: .316 } }, unverified: ["friction"], note: "a sweater holds hair" },
    { a: "strand", b: "fabric.denim", law: { friction: { static: .424, kinetic: .300 } }, unverified: ["friction"] },
    { a: "strand", b: "fabric.leather", law: { friction: { static: .387, kinetic: .265 } }, unverified: ["friction"] },
    { a: "strand", b: "fabric.nylon", law: { friction: { static: .324, kinetic: .224 } }, unverified: ["friction"], note: "slick shells: hair slides" },
    // the car's hard parts (DEFAULT_LAYER_RULES car.door* / car.sill* / car.wheel* 2 mm; the gate: door 5 mm, shell 10 mm)
    { a: "*", b: "rigid", law: { allowance: .002 } },
    { a: "rigid", b: "rigid", law: { allowance: 0, tolerance: .002 } },
    { a: "skin", b: "rigid.panel", law: { tolerance: .010 } },
    { a: "skin", b: "rigid.panel.door", law: { tolerance: .005 } },
    { a: "skin", b: "rigid.frame", law: { tolerance: .010 }, note: "LOUNGE_CONTACT_RULES lounge.chair uses the shell tolerance" },
    { a: "skin", b: "rigid.prop", law: { tolerance: .006 }, note: "body-contact hand-through-prop" },
    // the headliner (cockpitSeatSet roof.headliner allowance 0)
    { a: "skin", b: "upholstery.headliner", law: { allowance: 0 } },
    { a: "strand", b: "upholstery.headliner", law: { allowance: 0 } },
    // floors (DEFAULT_LAYER_RULES floor* 2 mm; the gate: floor 4 mm, footwell 6 mm; plant contact 4 / 6 mm; slide 12 mm)
    { a: "*", b: "floor", law: { allowance: .002, touch: .004 } },
    { a: "skin", b: "floor.footwell", law: { tolerance: .006, touch: .006 } },
  ],
  byMaterial: { metal: "rigid.metal", glass: "glass", chrome: "rigid.metal", rubber: "rigid", leather: "fabric.leather", denim: "fabric.denim" },
  byRole: { skin: "skin", cloth: "fabric", metal: "rigid.metal", glow: "rigid", dark: "rigid", trim: "rigid", primary: "rigid.panel", secondary: "rigid.panel" },
});

/**
 * Today's names -> classes, for the migration (P2/P3) and the parity tests. Solver layer ids (layer-solver.ts
 * DEFAULT_LAYER_RULES, SKYWAY cockpitSeatSet / loungeChairSet / BAY_FLOOR), solver proxies, and gate object ids (SKYWAY
 * carContactObjects / loungeContactObjects, body-contact presets). First match wins; patterns are layer-solver globs.
 */
export const LEGACY_LAYER_CLASSES: readonly (readonly [string, string])[] = [
  ["seat.back*", "seat.foam.back"], ["seat.headrest*", "seat.foam.back"], ["seat.bolster*", "seat.foam.bolster"], ["seat.cushion", "seat.foam"],
  ["seat.*", "seat.foam"], ["roof.headliner", "upholstery.headliner"], ["floor*", "floor"],
  ["car.door*", "rigid.panel.door"], ["car.sill*", "rigid.panel.sill"], ["car.wheel*", "rigid.wheel"], ["self:*", "skin"],
];
export const LEGACY_PROXY_CLASSES: readonly (readonly [string, string])[] = [["hair.*", "strand.hair"], ["*", "skin"]];
export const LEGACY_GATE_OBJECT_CLASSES: readonly (readonly [string, string])[] = [
  ["seat.cushion", "seat.foam"], ["seat.upholstery", "seat.foam"], ["seat.back", "seat.foam.back"], ["footwell", "floor.footwell"],
  ["ground", "floor"], ["door.leaf", "rigid.panel.door"], ["car.shell", "rigid.panel"],
  ["lounge.cushion", "seat.foam.lounge"], ["lounge.floor", "floor"], ["lounge.chair", "rigid.frame"], ["prop.*", "rigid.prop"], ["self.*", "skin"],
];
const globRe = (pat: string) => new RegExp("^" + pat.replace(/[.+^${}()|[\]\\]/g, "\\$&").replace(/\*/g, ".*") + "$");
export function legacyClass(map: readonly (readonly [string, string])[], id: string): string | undefined {
  for (const [p, c] of map) if (globRe(p).test(id)) return c;
  return undefined;
}

/**
 * The body-contact presets' gate tolerances, read from a class table (P3): the body's skin and hair against seat foam,
 * itself, props and floors. With keel/surface-classes@1.0.0 these are the numbers the presets used before P3.
 */
export function bodyContactTolerances(t: FrozenClassTable = SURFACE_CLASSES) {
  const skinSkin = t.law("skin", "skin");
  return {
    foam: t.law("skin", "seat.foam").tolerance,
    skin: skinSkin.tolerance,
    hand: skinSkin.tolerance,
    hair: t.law("strand.hair", "skin").tolerance,
    prop: t.law("skin", "rigid.prop").tolerance,
    slide: t.law("skin", "floor").slide,
    floorContact: t.law("skin", "floor").touch,
    footwellContact: t.law("skin", "floor.footwell").touch,
  } as const;
}
