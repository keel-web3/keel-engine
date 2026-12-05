// The collision contract (pairing/recipes/COLLISION-CONTRACT.md, approved 2026-12-05): one tier policy with the
// renderer, the 1.2.0 behaviour / tier-tolerance columns, pins, proxy chains, overrides, obligations, the compiled
// world and its hash, and the event / report bytes.
import assert from "node:assert/strict";
import test from "node:test";
import { COLLISION_REPORT, COLLISION_REPORT_1, COLLISION_REPORT_2, COLLISION_REPORT_3, COLLISION_REPORT_4, decode } from "@keel-engine/codec";
import { SCREEN_TIERS, nearPx, screenTierOf, screenTierPolicy, tierMinPx } from "@keel-engine/lod";
import { ContactFreezeError, PX_FLOOR, REFERENCE_HEIGHT, deriveBehaviour, defineClassTable, pixelFloor } from "../src/contact/classes.ts";
import { SURFACE_CLASSES } from "../src/contact/table.ts";
import {
  TIERS, TIER_POLICY, applyOverride, collisionReport, collisionReportJson, compileContactWorld, contactWorldHash, createObligationTracker, defineAction,
  encodeCollisionReport, obligationGap, obligationTiers, objectTier, parseTuck, proxyChainFromSpecs, proxyChainHash, proxyChainLayout, resolveTier, tiersToRun, validatePins, validateProxyChain,
  type CollisionEvent, type CollisionProxy, type ContactOverride, type ProxyChain, type TierPin, type WorldObject,
} from "../src/contact/collision.ts";
import { bodyContactType, contactTypeHash, resolveContactType } from "../src/contact/types.ts";

/* ------------------------------------------------------------------ one tier policy */

test("one screen-tier policy: the collision tiers ARE @keel-engine/lod SCREEN_TIERS (no collision-local default)", () => {
  assert.equal(TIER_POLICY, SCREEN_TIERS, "the collision policy is the renderer's object");
  assert.deepEqual([...TIERS], ["hero", "mid", "far"]);
  // Ruling (c): collision owns contactHero and shares mid / far; it reads them from the table, never a literal.
  assert.deepEqual([SCREEN_TIERS.contactHero, SCREEN_TIERS.mid, SCREEN_TIERS.far], [540, 160, 128]);
  assert.equal(nearPx("collision"), SCREEN_TIERS.contactHero);
  assert.deepEqual(TIERS.map(t => tierMinPx(t)), [SCREEN_TIERS.contactHero, SCREEN_TIERS.mid, SCREEN_TIERS.far]);
  assert.deepEqual([600, 540, 539, 160, 159, 128, 40].map(px => screenTierOf(px)), ["hero", "hero", "mid", "mid", "far", "far", "far"]);
  assert.equal(screenTierOf(900, 2), "mid", "a coarser mesh LOD wins");
  assert.equal(screenTierOf(200, 0), "mid", "a finer mesh LOD never refines past the size");
  assert.equal(screenTierOf(900, 9), "far", "levels past the map are far");
  assert.deepEqual(TIERS.map(t => tierMinPx(t)), [540, 160, 128]);
});

/* ------------------------------------------------------------------ 1.2.0: behaviour and the tier column */

test("1.2.0: behaviours derive from the kinds; today's rows read as the design says", () => {
  const L = (a: string, b: string, ph?: string) => SURFACE_CLASSES.law(a, b, ph);
  for (const [a, b] of [["skin", "seat.foam"], ["fabric.denim", "seat.foam.bolster"], ["strand.hair", "seat.foam.back"], ["strand.hair", "skin"], ["skin", "fabric.denim"], ["skin", "seat.foam.lounge"]])
    assert.equal(L(a!, b!).behaviour, "soft", `${a}×${b}`);
  for (const [a, b] of [["skin", "rigid.panel"], ["skin", "skin"], ["skin", "floor"], ["rigid", "rigid.metal"], ["fabric.denim", "rigid.panel.door"], ["strand.hair", "glass"]])
    assert.equal(L(a!, b!).behaviour, "solid", `${a}×${b}`);
  assert.equal(L("strand.hair", "strand.hem").behaviour, "ignore");
  assert.equal(L("seat.foam", "rigid.frame").behaviour, "soft", "a cushion on its frame compresses");
  assert.equal(deriveBehaviour({ kind: "strand" }, { kind: "skin" }), "soft");
});

test("1.2.0: hero is the tolerance everywhere; mid / far are the pixel floors (0.5 px at 160, 1 px at 128 px of 1.7 m)", () => {
  assert.deepEqual([PX_FLOOR.hero, PX_FLOOR.mid, PX_FLOOR.far], [0, .5, 1]);
  assert.equal(REFERENCE_HEIGHT, 1.7);
  assert.deepEqual([pixelFloor("hero"), pixelFloor("mid"), pixelFloor("far")], [0, .0053, .0133]);
  const ids = SURFACE_CLASSES.classes.map(c => c.id);
  for (const a of ids) for (const b of ids) for (const ph of [undefined, ...SURFACE_CLASSES.phases]) {
    const l = SURFACE_CLASSES.law(a, b, ph), t = l.tierTolerance;
    assert.equal(t.hero, l.tolerance, `${a}×${b}`);
    assert.equal(t.mid, Math.max(l.tolerance, .0053), `${a}×${b} mid`);
    assert.equal(t.far, Math.max(l.tolerance, .0133), `${a}×${b} far`);
  }
  assert.deepEqual(SURFACE_CLASSES.law("skin", "seat.foam").tierTolerance, { hero: .012, mid: .012, far: .0133 });
  assert.deepEqual(SURFACE_CLASSES.law("skin", "seat.foam.bolster", "transfer").tierTolerance, { hero: .036, mid: .036, far: .036 });
});

test("1.2.0 rows: behaviour and the tier column are validated, hashed and capped", () => {
  const base = { id: "fixture/tiers", version: "1.0.0", classes: [{ id: "skin", kind: "skin" as const, compress: .003 }, { id: "rigid", kind: "rigid" as const }] };
  const t = defineClassTable({ ...base, pairs: [{ a: "skin", b: "rigid", law: { tolerance: .004, behaviour: "soft", tierTolerance: { mid: .008 } } }] });
  const l = t.law("rigid", "skin");
  assert.equal(l.behaviour, "soft");
  assert.deepEqual(l.tierTolerance, { hero: .004, mid: .008, far: .0133 });
  assert.notEqual(t.hash, defineClassTable({ ...base, pairs: [{ a: "skin", b: "rigid", law: { tolerance: .004, behaviour: "soft", tierTolerance: { mid: .009 } } }] }).hash);
  assert.notEqual(t.hash, defineClassTable({ ...base, pairs: [{ a: "skin", b: "rigid", law: { tolerance: .004, behaviour: "solid", tierTolerance: { mid: .008 } } }] }).hash);
  assert.throws(() => defineClassTable({ ...base, pairs: [{ a: "skin", b: "rigid", law: { behaviour: "squishy" as never } }] }), /behaviour "squishy"/);
  assert.throws(() => defineClassTable({ ...base, pairs: [{ a: "skin", b: "rigid", law: { tierTolerance: { hero: .01 } as never } }] }), /sets only mid \/ far/);
  assert.throws(() => defineClassTable({ ...base, pairs: [{ a: "skin", b: "rigid", law: { tolerance: .004, tierTolerance: { mid: .002 } } }] }), /tighter than the hero tolerance/);
  assert.throws(() => defineClassTable({ ...base, pairs: [{ a: "skin", b: "rigid", law: { tierTolerance: { mid: .03 } } }] }), /tierTolerance\.mid 30\.0 mm is past its cap/);
  assert.throws(() => defineClassTable({ ...base, pairs: [{ a: "skin", b: "rigid", law: { tierTolerance: { mid: .012, far: .011 } } }] }), /far 11\.0 mm is tighter than mid/);
});

/* ------------------------------------------------------------------ pins */

const sample = (object: string, screenPx: number, lod?: number) => (lod === undefined ? { object, screenPx } : { object, screenPx, lod });

test("pins: force / floor / cap per scope, object then pair then action then shot; the pin that set the tier is named", () => {
  const pins: TierPin[] = [
    { id: "crowd.far", mode: "cap", tier: "far", scope: { kind: "object", object: "crowd/*" }, reason: "extras never need more" },
    { id: "idle.hip-hand", mode: "force", tier: "hero", scope: { kind: "pair", a: "her/body:hand.*", b: "her/body:torso" }, reason: "the palm sits on the hip in close-ups" },
    { id: "seated.driver-vs-cockpit", mode: "floor", tier: "hero", scope: { kind: "action", action: "sit:redline-driver" }, during: ["seated"], reason: "the seat contact is the shot" },
    { id: "wide.cap", mode: "cap", tier: "mid", scope: { kind: "shot", shot: "wide-01" }, reason: "a wide shot" },
  ];
  const R = resolveTier(pins);
  assert.deepEqual(R(sample("her", 200), sample("redline", 900), { pairA: "her/body:thigh.l", pairB: "redline/seat:cushion" }), { tier: "mid" }, "the coarser object");
  assert.deepEqual(R(sample("crowd/7", 900), sample("redline", 900), { pairA: "crowd/7:body", pairB: "redline/seat:cushion" }), { tier: "far", pin: "crowd.far" });
  assert.deepEqual(R(sample("her", 100), sample("her", 100), { pairA: "her/body:torso", pairB: "her/body:hand.left" }), { tier: "hero", pin: "idle.hip-hand" });
  assert.deepEqual(R(sample("her", 200), sample("redline", 200), { action: "sit:redline-driver", phase: "seated", pairA: "a:x", pairB: "b:y" }), { tier: "hero", pin: "seated.driver-vs-cockpit" });
  assert.deepEqual(R(sample("her", 200), sample("redline", 200), { action: "sit:redline-driver", phase: "transfer", pairA: "a:x", pairB: "b:y" }), { tier: "mid" }, "outside its phase");
  assert.deepEqual(R(sample("her", 200), sample("redline", 200), { action: "sit:redline-driver", phase: "seated", shot: "wide-01", pairA: "a:x", pairB: "b:y" }), { tier: "mid", pin: "wide.cap" }, "shot pins come last");
  assert.deepEqual(objectTier(sample("crowd/1", 900), pins), { tier: "far", pin: "crowd.far" });
  // Determinism: the order pins are listed in never changes an answer.
  const R2 = resolveTier([...pins].reverse());
  assert.deepEqual(R2(sample("crowd/7", 900), sample("redline", 900), { pairA: "x:a", pairB: "y:b" }), R(sample("crowd/7", 900), sample("redline", 900), { pairA: "x:a", pairB: "y:b" }));
});

test("pins: two pins on one target that disagree are a freeze error; ids, tiers and reasons are checked", () => {
  const p = (id: string, mode: TierPin["mode"], tier: TierPin["tier"], during?: string[]): TierPin => ({ id, mode, tier, scope: { kind: "pair", a: "x:a", b: "y:b" }, reason: "r", ...(during ? { during } : {}) });
  assert.throws(() => validatePins([p("one", "force", "hero"), p("two", "force", "mid")]), /disagree on pair:x:a×y:b/);
  assert.doesNotThrow(() => validatePins([p("one", "force", "hero", ["seated"]), p("two", "force", "mid", ["transfer"])]), "disjoint phases do not clash");
  assert.doesNotThrow(() => validatePins([p("one", "force", "hero"), { ...p("two", "force", "hero"), scope: { kind: "pair", a: "y:b", b: "x:a" } }]), "agreeing pins (either side order) are fine");
  assert.throws(() => validatePins([p("one", "force", "hero"), p("one", "force", "hero")]), /declared twice/);
  assert.throws(() => validatePins([{ ...p("one", "force", "hero"), tier: "ultra" as never }]), /tier "ultra"/);
  assert.throws(() => validatePins([{ ...p("one", "force", "hero"), reason: "" }]), /needs a reason/);
});

test("the gate's tiers: every tier a take's shots reach, always hero; all three without shot data", () => {
  assert.deepEqual(tiersToRun(undefined), ["hero", "mid", "far"]);
  assert.deepEqual(tiersToRun([[sample("her", 900), sample("redline", 700)]]), ["hero"]);
  assert.deepEqual(tiersToRun([[sample("her", 300)], [sample("crowd/1", 60)]]), ["hero", "mid", "far"]);
  assert.deepEqual(tiersToRun([[sample("her", 100)]]), ["hero", "far"], "hero always runs");
});

/* ------------------------------------------------------------------ proxy chains */

const cap = (id: string, layer: string, cls: string, extra: Partial<CollisionProxy> = {}): CollisionProxy =>
  ({ id, layer, class: cls, shape: { kind: "capsule", a: { bone: id, at: [0, 0, 0] }, b: { bone: id, at: [0, .1, 0] }, radius: .04 }, ...extra });
const HER: ProxyChain = {
  hero: [cap("hand.left", "her/body", "skin", { rigidGroup: "hand.l" }), cap("finger.left", "her/body", "skin", { rigidGroup: "hand.l" }), cap("torso", "her/body", "fabric.denim"),
    cap("ischial.left", "her/body", "fabric.denim"), cap("thigh.left", "her/body", "fabric.denim"), cap("hair.tail", "her/hair", "strand.hair"), cap("hair.fringe", "her/hair", "strand.hair")],
  mid: [cap("arm.left", "her/body", "skin", { covers: ["hand.left", "finger.left"] }), cap("torso", "her/body", "fabric.denim"), cap("pelvis", "her/body", "fabric.denim", { covers: ["ischial.left", "thigh.left"] }),
    cap("hair", "her/hair", "strand.hair", { covers: ["hair.tail", "hair.fringe"] })],
  far: [{ id: "body", layer: "her/body", class: "fabric.denim", shape: { kind: "footprint", bone: "pelvis", polygon: [[-.2, -.15], [.2, -.15], [.2, .15], [-.2, .15]] }, covers: ["hand.left", "torso", "ischial.left", "thigh.left"] }],
  dropped: { "finger.left": "covered by the hand at mid; no fingers at far", "hair.tail": "hair is not a far contact", "hair.fringe": "hair is not a far contact" },
};
const SEAT: ProxyChain = (() => {
  const t = [{ id: "cushion", layer: "redline/seat", class: "seat.foam", shape: { kind: "layer" as const, layer: "seat.cushion" } }, { id: "bolster.left", layer: "redline/seat", class: "seat.foam.bolster", shape: { kind: "layer" as const, layer: "seat.bolster.left" } }];
  return { hero: t, mid: t, far: t };
})();

test("proxy chains: the shipping rule (every hero proxy covered at every tier, or dropped with a reason)", () => {
  assert.doesNotThrow(() => validateProxyChain(HER, SURFACE_CLASSES, "her"));
  assert.throws(() => validateProxyChain({ ...HER, dropped: {} }, SURFACE_CLASSES, "her"), /her: hero proxies finger\.left, hair\.fringe, hair\.tail have no far stand-in/);
  assert.throws(() => validateProxyChain({ ...HER, mid: [...HER.mid, cap("x", "her/body", "skin", { covers: ["nope"] })] }), /covers "nope", which is no hero proxy/);
  assert.throws(() => validateProxyChain({ ...HER, hero: [...HER.hero, cap("torso", "her/body", "skin")] }), /hero proxy "torso" is declared twice/);
  assert.throws(() => validateProxyChain({ ...HER, hero: [cap("torso", "her/body", "kevlar"), ...HER.hero.slice(1)] }, SURFACE_CLASSES), /class "kevlar"/);
  assert.match(proxyChainHash(HER), /^[0-9a-f]{16}$/);
  assert.notEqual(proxyChainHash(HER), proxyChainHash({ ...HER, dropped: { ...HER.dropped, "finger.left": "other words" } }));
});

test("ContactType.collision: Ht is unchanged without a chain, follows the chain with one; resolve validates it", () => {
  const proxies = [{ id: "torso", from: "spine", to: "chest", radius: .12 }, { id: "hair.tail", from: "head", to: "tail", radius: .03 }];
  const plain = bodyContactType({ type: "fixture/her", version: 1, proxies, source: "test" });
  const chain = proxyChainFromSpecs(resolveContactType(plain).proxies, "her/body");
  assert.deepEqual(chain.mid.map(p => [p.id, p.class]), [["torso", "skin"], ["hair.tail", "strand.hair"]], "today's proxies are the mid tier");
  const withChain = bodyContactType({ type: "fixture/her", version: 1, proxies, collision: chain, source: "test" });
  assert.equal(contactTypeHash(plain), contactTypeHash({ ...plain }), "stable");
  assert.notEqual(contactTypeHash(withChain), contactTypeHash(plain), "the chain is part of Ht");
  assert.equal(resolveContactType(withChain).collision, chain);
  assert.equal(resolveContactType(plain).collision, undefined);
  assert.throws(() => resolveContactType(bodyContactType({ type: "fixture/her", version: 1, proxies, collision: { ...chain, far: [] }, source: "test" })), /no far stand-in/);
});

/* ------------------------------------------------------------------ overrides */

test("overrides: capped exactly like table rows; a derived tier column is derived again from the new tolerance", () => {
  const law = SURFACE_CLASSES.law("fabric.denim", "seat.foam.bolster");
  const o: ContactOverride = { id: "redline.bolster-firm", scope: { kind: "type", type: "redline/seat" }, a: "fabric", b: "seat.foam.bolster", law: { allowance: .012, tolerance: .018 }, reason: "the REDLINE bolster is firmer", at: "fixture:1" };
  const l = applyOverride(SURFACE_CLASSES, law, o);
  assert.deepEqual([l.allowance, l.tolerance, l.tierTolerance.hero, l.tierTolerance.mid, l.tierTolerance.far, l.name], [.012, .018, .018, .018, .018, "override redline.bolster-firm"]);
  assert.throws(() => applyOverride(SURFACE_CLASSES, law, { ...o, law: { allowance: .03 } }), /override redline\.bolster-firm: .*allowance 30\.0 mm is past the cloth×compliant cap .* \(at fixture:1\)/);
  assert.doesNotThrow(() => applyOverride(SURFACE_CLASSES, SURFACE_CLASSES.law("fabric.denim", "seat.foam.bolster", "transfer"), { ...o, during: ["transfer"], law: { allowance: .03 } }, "transfer"), "phased overrides take the transient cap");
  assert.throws(() => applyOverride(SURFACE_CLASSES, SURFACE_CLASSES.law("skin", "rigid.panel"), { ...o, law: { tierTolerance: { far: .025 } } }), /tierTolerance\.far 25\.0 mm is outside/);
});

/* ------------------------------------------------------------------ obligations */

const SIT = defineAction({
  id: "sit:redline-driver",
  obligations: [
    { id: "sit.ischia", a: "her/body:ischial.*", b: "redline/seat@sit.support", span: { during: ["seated"] }, tiers: ["hero", "mid"] },
    { id: "sit.thigh-underside", a: "her/body:thigh.*", b: "redline/seat@sit.support", span: { during: ["seated"] }, tiers: ["hero", "mid"] },
    { id: "sit.feet", a: "her/body:heel.*", b: "redline/footwell@sit.feet", span: { during: ["seated"] } },
  ],
  pins: [{ id: "seated.driver-vs-cockpit", mode: "floor", tier: "hero", scope: { kind: "action", action: "sit:redline-driver" }, during: ["seated"], reason: "the seat contact is the shot" }],
});
const IDLE = defineAction({ id: "idle.hip-hand", obligations: [{ id: "palm-on-hip.left", a: "her/body:palm.left", b: "her/body:hip.left", gap: [0, .008], span: { ticks: [12, 240] }, settle: .1 }] });

test("obligations: declared as data on actions, validated; default tiers and gap bounds from the pair law", () => {
  assert.match(SIT.at, /contact-collision\.test\.ts:\d+/, "the action's declaration file:line");
  assert.deepEqual(obligationTiers(IDLE.obligations[0]!), ["hero", "mid"], "hand contacts: hero + mid");
  assert.deepEqual(obligationTiers(SIT.obligations[2]!), ["hero", "mid", "far"], "feet: every tier");
  assert.deepEqual(obligationTiers({ id: "x", a: "her/body:scapula.left", b: "redline/seat@sit.back", span: { during: ["seated"] } }), ["hero"]);
  const law = SURFACE_CLASSES.law("fabric.denim", "seat.foam");
  assert.deepEqual(obligationGap(SIT.obligations[0]!, law), [-.010, .012], "[-allowance, touch]");
  assert.deepEqual(obligationGap(IDLE.obligations[0]!, law), [0, .008]);
  const bad = (o: object) => () => defineAction({ id: "a", obligations: [{ id: "o", a: "her/body:x", b: "her/body:y", span: { ticks: [0, 1] }, ...o }] });
  assert.throws(bad({ settle: .5 }), /settle 0\.5 s is outside 0\.\.0\.25/);
  assert.throws(bad({ gap: [.01, 0] }), /min above max/);
  assert.throws(bad({ a: "palm" }), /selector "palm"/);
  assert.throws(bad({ span: { ticks: [5, 2] } }), /span ticks/);
  assert.throws(bad({ tiers: ["ultra"] }), /tiers must list/);
  assert.throws(() => defineAction({ id: "a", obligations: [{ id: "o", a: "x:a", b: "y:b", span: { during: ["s"] } }, { id: "o", a: "x:a", b: "y:b", span: { during: ["s"] } }] }), /declared twice/);
});

test("obligation hooks: begin / end register an action's obligations and pins; spans in take ticks; one owner per tick", () => {
  const tr = createObligationTracker();
  tr.begin(SIT, 100);
  tr.begin(IDLE, 400);
  assert.deepEqual(tr.active(300, "seated").map(a => a.obligation.id), ["sit.ischia", "sit.thigh-underside", "sit.feet"]);
  assert.deepEqual(tr.active(300, "transfer").map(a => a.obligation.id), [], "phase spans bind only in their phase");
  assert.deepEqual(tr.active(411, "seated").map(a => a.obligation.id), ["sit.ischia", "sit.thigh-underside", "sit.feet"], "the idle's span starts at its tick 12");
  const hip = tr.active(412).find(a => a.obligation.id === "palm-on-hip.left")!;
  assert.deepEqual([hip.from, hip.to], [412, 640]);
  assert.deepEqual(tr.pins(300).map(p => p.id), ["seated.driver-vs-cockpit"]);
  assert.equal(tr.owner(500)!.id, "idle.hip-hand", "the latest begun action owns the tick");
  tr.end("idle.hip-hand", 450);
  assert.equal(tr.active(460).length, 0);
  assert.equal(tr.owner(460)!.id, "sit:redline-driver");
  assert.throws(() => tr.begin(SIT, 470), /already active since 100/);
  assert.throws(() => tr.end("idle.hip-hand", 480), /not active/);
  tr.end(SIT.id, 900);
  assert.equal(tr.owner(901), null);
  assert.deepEqual(tr.log.map(e => `${e.kind} ${e.action}@${e.tick}`), ["begin sit:redline-driver@100", "begin idle.hip-hand@400", "end idle.hip-hand@450", "end sit:redline-driver@900"]);
});

/* ------------------------------------------------------------------ the compiled world */

const OBJECTS: WorldObject[] = [
  { object: "redline", type: "redline/seat", hash: "00000000000000aa", collision: SEAT },
  { object: "her", type: "her", hash: "00000000000000bb", collision: HER },
];

test("the compiled world: one flat pair list per (objects, tier), compiled once; ignore, rigid groups and static pairs dropped", () => {
  const W = compileContactWorld({ table: SURFACE_CLASSES, objects: OBJECTS });
  assert.equal(W.policy, SCREEN_TIERS);
  const P = W.pairs(["her", "redline"], "hero");
  assert.equal(W.pairs(["redline", "her", "her"], "hero"), P, "cached: the same list for the same set");
  const names = P.map(p => `${W.side(p.a.object, "hero", p.a.proxy).proxy}×${W.side(p.b.object, "hero", p.b.proxy).proxy}`);
  assert.ok(!names.includes("hair.fringe×hair.tail") && !names.includes("hair.tail×hair.fringe"), "hair × hair is ignore");
  assert.ok(!names.some(n => n === "finger.left×hand.left" || n === "hand.left×finger.left"), "one rigid group never pairs");
  assert.ok(!names.includes("bolster.left×cushion"), "static × static is not a pair");
  // Joints: proxies of one object that share a bone never pair (the fixture's capsules each hang on their own bone).
  const joint = compileContactWorld({ table: SURFACE_CLASSES, objects: [{ ...OBJECTS[1]!, collision: { ...HER, hero: [...HER.hero, { ...cap("forearm.left", "her/body", "skin"), shape: { kind: "capsule", a: { bone: "elbow.l", at: [0, 0, 0] }, b: { bone: "hand.left", at: [0, 0, 0] }, radius: .03 } }], dropped: { ...HER.dropped, "forearm.left": "fixture" } } }] });
  const jn = joint.pairs(["her"], "hero").map(p => [joint.side("her", "hero", p.a.proxy).proxy, joint.side("her", "hero", p.b.proxy).proxy].sort().join("×"));
  assert.ok(!jn.includes("forearm.left×hand.left"), "forearm × hand share the hand bone: a joint");
  assert.ok(jn.includes("forearm.left×torso"), "the forearm still meets the torso");
  for (const p of P) {
    const a = W.side(p.a.object, "hero", p.a.proxy), b = W.side(p.b.object, "hero", p.b.proxy);
    assert.ok(`${a.layer}\u0000${a.proxy}` <= `${b.layer}\u0000${b.proxy}`, "sides ordered by (layer, proxy)");
  }
  const thighBolster = P.find((_, i) => names[i] === "thigh.left×bolster.left" || names[i] === "bolster.left×thigh.left")!;
  assert.ok(thighBolster, names.join(", "));
  assert.deepEqual([thighBolster.behaviour, thighBolster.allowance, thighBolster.tolerance, thighBolster.hold], ["soft", .015, .021, 0]);
  for (const ph of ["transfer", "egress", "stand"]) assert.deepEqual(thighBolster.phased?.[ph], { allowance: .030, tolerance: .036, touch: thighBolster.touch, hold: .25 });
  assert.deepEqual(thighBolster.rule, { kind: "table", table: `${SURFACE_CLASSES.id}@${SURFACE_CLASSES.version}`, row: "fabric×seat.foam.bolster", at: thighBolster.rule.kind === "table" ? thighBolster.rule.at : "" });
  assert.match((thighBolster.rule as { at: string }).at, /packages\/entity\/src\/contact\/table\.ts:\d+#pairs\[\d+\]/);
  // Tiers read their own tolerance column; coarse sides name the hero proxies they cover.
  const far = W.pairs(["her", "redline"], "far");
  const body = far.find(p => W.side(p.a.object, "far", p.a.proxy).proxy === "body" || W.side(p.b.object, "far", p.b.proxy).proxy === "body")!;
  assert.equal(body.tolerance, Math.max(.0133, body.tolerance));
  assert.deepEqual(W.side("her", "far", 0).covers, ["hand.left", "ischial.left", "thigh.left", "torso"]);
  assert.deepEqual(W.side("her", "hero", 0).covers, ["hand.left"]);
});

test("the compiled world: overrides apply by scope and side, are logged as the rule, and two equal ones are an error", () => {
  const firm: ContactOverride = { id: "redline.bolster-firm", scope: { kind: "type", type: "redline/seat" }, a: "her/body:thigh.*", b: "seat.foam.bolster", law: { allowance: .012, tolerance: .018 }, reason: "firmer bolster", at: "fixture:7" };
  const W = compileContactWorld({ table: SURFACE_CLASSES, objects: OBJECTS, overrides: [firm] });
  const r = W.law({ object: "her", proxy: "thigh.left" }, { object: "redline", proxy: "bolster.left" }, "hero");
  assert.equal(r.override, "redline.bolster-firm");
  assert.deepEqual([r.law.allowance, r.law.tolerance], [.012, .018]);
  const p = W.pairs(["her", "redline"], "hero").find(x => x.rule.kind === "override")!;
  assert.deepEqual(p.rule, { kind: "override", id: "redline.bolster-firm", at: "fixture:7" });
  assert.equal(W.law({ object: "her", proxy: "ischial.left" }, { object: "redline", proxy: "bolster.left" }, "hero").override, undefined, "other sides keep the table");
  const W2 = compileContactWorld({ table: SURFACE_CLASSES, objects: OBJECTS, overrides: [firm, { ...firm, id: "again" }] });
  assert.throws(() => W2.pairs(["her", "redline"], "hero"), /overrides redline\.bolster-firm .* and again .* both apply/);
  assert.throws(() => compileContactWorld({ table: SURFACE_CLASSES, objects: OBJECTS, overrides: [{ ...firm, reason: "" }] }), /needs a reason/);
});

test("Hc: one hash for table + instances + chains + overrides + pins + policy; order-free; file:line never hashed", () => {
  const h = compileContactWorld({ table: SURFACE_CLASSES, objects: OBJECTS }).contactHash;
  assert.match(h, /^[0-9a-f]{16}$/);
  assert.equal(compileContactWorld({ table: SURFACE_CLASSES, objects: [...OBJECTS].reverse() }).contactHash, h, "object order is not identity");
  const pin: TierPin = { id: "crowd.far", mode: "cap", tier: "far", scope: { kind: "object", object: "crowd/*" }, reason: "extras", at: "a:1" };
  const hp = compileContactWorld({ table: SURFACE_CLASSES, objects: OBJECTS, pins: [pin] }).contactHash;
  assert.notEqual(hp, h);
  assert.equal(compileContactWorld({ table: SURFACE_CLASSES, objects: OBJECTS, pins: [{ ...pin, at: "b:2" }] }).contactHash, hp, "file:line is not hashed");
  assert.notEqual(compileContactWorld({ table: SURFACE_CLASSES, objects: [{ ...OBJECTS[0]!, hash: "00000000000000ab" }, OBJECTS[1]!] }).contactHash, h, "an instance hash");
  assert.notEqual(compileContactWorld({ table: SURFACE_CLASSES, objects: [OBJECTS[0]!, { ...OBJECTS[1]!, collision: { ...HER, dropped: { ...HER.dropped, "hair.tail": "x" } } }] }).contactHash, h, "a proxy chain");
  assert.notEqual(contactWorldHash({ table: SURFACE_CLASSES, objects: OBJECTS, overrides: [], pins: [], policy: screenTierPolicy({ ...SCREEN_TIERS, mid: 161 }) }), h, "the tier policy");
  assert.equal(contactWorldHash({ table: SURFACE_CLASSES, objects: OBJECTS, overrides: [], pins: [], policy: screenTierPolicy({ ...SCREEN_TIERS, renderNear: 310 }) }), h, "a render-only row is not the collision's");
  assert.throws(() => compileContactWorld({ table: SURFACE_CLASSES, objects: [OBJECTS[0]!, OBJECTS[0]!] }), /listed twice/);
});

/* ------------------------------------------------------------------ events and the report */

/** The acceptance example (manager, 2026-12-05): Her floating above the REDLINE cushion is a missed contact on sit.ischia. */
const FLOATING_HER: CollisionEvent = {
  kind: "missed-contact", tier: "hero", pin: "seated.driver-vs-cockpit",
  a: { object: "redline", layer: "redline/seat", proxy: "sit.support", covers: ["sit.support"], class: "seat.foam" },
  b: { object: "her", layer: "her/body", proxy: "ischial.left", covers: ["ischial.left"], class: "fabric.denim" },
  ticks: [1440, 1800], worst: { tick: 1512, value: .03412345, point: [.2112345, .40000001, -.0300004] }, limit: .012,
  behaviour: "soft", rule: { kind: "obligation", id: "sit.ischia", at: "skyway/src/lobby/driver-performance.ts:812" },
  action: { id: "sit:redline-driver", at: "skyway/src/lobby/driver-performance.ts:790" },
};

/* ------------------------------------------------------------------ strands on layered clothing (SYSTEM.md §9) */

const worn = (id: string, layer: string, cls: string, g: string, regions: string[]) => cap(id, layer, cls, { garment: { layer: g, regions } });
const DRESSED: ProxyChain = (() => {
  const t = [
    worn("neck", "her/body", "skin", "skin", ["collar"]), worn("chest.skin", "her/body", "skin", "skin", ["chest", "shoulder.l"]),
    worn("tee.chest", "her/garment.tee", "fabric.cotton", "base", ["chest", "shoulder.l"]), worn("tee.collar", "her/garment.tee", "fabric.cotton", "base", ["collar"]),
    worn("jacket.chest", "her/garment.jacket", "fabric.leather", "outer", ["chest"]), worn("jacket.shoulder.l", "her/garment.jacket", "fabric.leather", "outer", ["shoulder.l"]),
    cap("hair.tail", "her/hair", "strand.hair"), cap("hair.fringe", "her/hair", "strand.hair"),
  ];
  return { hero: t, mid: t, far: t };
})();
const DRESSED_HER: WorldObject = { object: "her", type: "her", hash: "00000000000000bb", collision: DRESSED };
/** The worn proxies each strand pairs with, sorted ("hair.tail>jacket.chest"). */
const strandPairs = (W: ReturnType<typeof compileContactWorld>, tucks?: Parameters<typeof W.pairs>[2]) => W.pairs(["her"], "hero", tucks).flatMap(p => {
  const a = W.side("her", "hero", p.a.proxy), b = W.side("her", "hero", p.b.proxy);
  const [s, g] = a.class.startsWith("strand") ? [a, b] : [b, a];
  return s.class.startsWith("strand") && !g.class.startsWith("strand") ? [`${s.proxy}>${g.proxy}`] : [];
}).sort();

test("strands on layered clothing: a strand pairs only with the outermost layer at each region, solid, friction per fabric", () => {
  const W = compileContactWorld({ table: SURFACE_CLASSES, objects: [DRESSED_HER] });
  // Chest and shoulder: the jacket is outermost (the tee and the skin beneath are compiled out). Collar: the tee is.
  assert.deepEqual(strandPairs(W), ["hair.fringe>jacket.chest", "hair.fringe>jacket.shoulder.l", "hair.fringe>tee.collar", "hair.tail>jacket.chest", "hair.tail>jacket.shoulder.l", "hair.tail>tee.collar"]);
  const P = W.pairs(["her"], "hero"), jc = P.find(p => [p.a, p.b].some(s => W.side("her", "hero", s.proxy).proxy === "jacket.chest") && [p.a, p.b].some(s => W.side("her", "hero", s.proxy).proxy === "hair.tail"))!;
  assert.deepEqual([jc.behaviour, jc.allowance, jc.tolerance], ["solid", 0, .002]);
  assert.equal((jc.rule as { row: string }).row, "strand×fabric");
  assert.deepEqual(W.law({ object: "her", proxy: "hair.tail" }, { object: "her", proxy: "jacket.chest" }, "hero").law.friction, { static: .387, kinetic: .265 }, "leather");
  // Worn layers still meet each other and the body as before (only strand pairs are filtered).
  const names = P.map(p => [W.side("her", "hero", p.a.proxy).proxy, W.side("her", "hero", p.b.proxy).proxy].sort().join("×"));
  assert.ok(names.includes("jacket.chest×tee.chest") && names.includes("chest.skin×tee.chest"), names.join(", "));
  // An undressed chain is unaffected: no garment, no filter (HER's hair still meets her denim torso).
  const U = compileContactWorld({ table: SURFACE_CLASSES, objects: OBJECTS });
  assert.ok(U.pairs(["her"], "hero").some(p => ["hair.tail", "torso"].every(id => [p.a, p.b].some(s => U.side("her", "hero", s.proxy).proxy === id))));
});

test("strands on layered clothing: hair.tuck under:<layer> swaps the paired layer, per region, only while active", () => {
  assert.deepEqual(parseTuck("none", { strands: "her/hair:*" }), []);
  assert.deepEqual(parseTuck("under:outer", { strands: "her/hair:*" }), [{ id: "hair.tuck", strands: "her/hair:*", under: "outer" }]);
  assert.deepEqual(parseTuck("under:outer@shoulder.l+upper-arm.l,under:base@collar", { strands: "her/hair:*" }).map(t => [t.id, t.under, t.regions]),
    [["hair.tuck#1", "outer", ["shoulder.l", "upper-arm.l"]], ["hair.tuck#2", "base", ["collar"]]]);
  for (const bad of ["under:", "over:outer", "under:Outer", "under:outer@", "under:outer@Collar", "under:skin"]) assert.throws(() => parseTuck(bad, { strands: "her/hair:*" }), ContactFreezeError, bad);
  // Inside the open jacket: the strands lie on the tee everywhere (the skin stays compiled out).
  const open = compileContactWorld({ table: SURFACE_CLASSES, objects: [DRESSED_HER], tucks: parseTuck("under:outer", { strands: "her/hair:*" }) });
  assert.deepEqual(strandPairs(open), ["hair.fringe>tee.chest", "hair.fringe>tee.collar", "hair.tail>tee.chest", "hair.tail>tee.collar"]);
  // One side, one strand set: only the tail goes inside the jacket, at the left shoulder.
  const side = compileContactWorld({ table: SURFACE_CLASSES, objects: [DRESSED_HER], tucks: parseTuck("under:outer@shoulder.l", { strands: "her/hair:hair.tail" }) });
  assert.deepEqual(strandPairs(side), ["hair.fringe>jacket.chest", "hair.fringe>jacket.shoulder.l", "hair.fringe>tee.collar", "hair.tail>jacket.chest", "hair.tail>tee.chest", "hair.tail>tee.collar"]);
  // Tucked into the collar of the tee: against the neck.
  const collar = compileContactWorld({ table: SURFACE_CLASSES, objects: [DRESSED_HER], tucks: parseTuck("under:base@collar", { strands: "her/hair:*" }) });
  assert.ok(strandPairs(collar).includes("hair.tail>neck") && !strandPairs(collar).includes("hair.tail>tee.collar"));
  // A tuck the outfit doesn't allow is an error at compile.
  assert.throws(() => compileContactWorld({ table: SURFACE_CLASSES, objects: [DRESSED_HER], tucks: parseTuck("under:mid", { strands: "her/hair:*" }) }), /no object wears a "mid" layer/);
  assert.throws(() => compileContactWorld({ table: SURFACE_CLASSES, objects: [DRESSED_HER], tucks: parseTuck("under:outer@collar", { strands: "her/hair:*" }) }), /at collar/);
  // An action's tuck binds only while the action is active: the tracker hands it to pairs(), cached per tuck set.
  const W = compileContactWorld({ table: SURFACE_CLASSES, objects: [DRESSED_HER] });
  const TUCK = defineAction({ id: "hair.tuck-into-jacket", obligations: [], tucks: parseTuck("under:outer", { strands: "her/hair:*", id: "tuck.inside" }) });
  const tr = createObligationTracker();
  tr.begin(TUCK, 100); tr.end(TUCK.id, 200);
  assert.deepEqual(tr.tucks(99), []);
  assert.deepEqual(strandPairs(W, tr.tucks(150)), strandPairs(open));
  assert.equal(W.pairs(["her"], "hero", tr.tucks(150)), W.pairs(["her"], "hero", tr.tucks(160)), "cached per tuck set");
  assert.notEqual(W.pairs(["her"], "hero", tr.tucks(150)), W.pairs(["her"], "hero"));
  assert.deepEqual(strandPairs(W, tr.tucks(201)), strandPairs(W));
  assert.equal(W.contactHash, compileContactWorld({ table: SURFACE_CLASSES, objects: [DRESSED_HER] }).contactHash, "action tucks are not world identity");
  assert.notEqual(open.contactHash, W.contactHash, "a world tuck (the recipe's hair.tuck) is");
});

test("strands on layered clothing: garment fields are validated, and old chains / worlds keep their bytes (frozen layouts)", () => {
  assert.equal(proxyChainLayout(HER).version, 1);
  assert.equal(proxyChainLayout(DRESSED).version, 2);
  assert.equal(proxyChainLayout({ ...HER, stack: ["skin", "base", "outer"] }).version, 2);
  assert.notEqual(proxyChainHash(DRESSED), proxyChainHash({ ...DRESSED, hero: DRESSED.hero.map(({ garment: _g, ...p }) => p), mid: DRESSED.mid.map(({ garment: _g, ...p }) => p), far: DRESSED.far.map(({ garment: _g, ...p }) => p) }));
  const one = (p: CollisionProxy): ProxyChain => ({ hero: [p], mid: [p], far: [p] });
  assert.throws(() => validateProxyChain(one(worn("x", "her/body", "fabric", "coat", ["chest"])), SURFACE_CLASSES), /garment layer "coat" is not in its stack/);
  validateProxyChain({ ...one(worn("x", "her/body", "fabric", "coat", ["chest"])), stack: ["skin", "base", "coat"] }, SURFACE_CLASSES);
  assert.throws(() => validateProxyChain(one(worn("x", "her/body", "fabric", "outer", [])), SURFACE_CLASSES), /must list distinct region names/);
  assert.throws(() => validateProxyChain(one(worn("x", "her/body", "fabric", "outer", ["Chest"])), SURFACE_CLASSES), /must list distinct region names/);
  assert.throws(() => validateProxyChain(one(worn("x", "her/hair", "strand.hair", "outer", ["chest"])), SURFACE_CLASSES), /strands are not worn layers/);
});

test("events: canonical sides, grids and key order; the report sorts, hashes and serialises byte-identically", () => {
  const pen: CollisionEvent = { ...FLOATING_HER, kind: "penetration", pin: undefined as never, rule: { kind: "table", table: "keel/surface-classes@1.2.0", row: "fabric×seat", at: "packages/entity/src/contact/table.ts:63#pairs[1]" }, ticks: [1440, 1450], worst: { tick: 1444, value: .0151, point: [0, 0, 0] } };
  const { pin: _p, ...penNoPin } = pen;
  const tunnel: CollisionEvent = { ...penNoPin, kind: "tunnel", tier: "mid", ticks: [10, 11], sweep: { from: 10, to: 11, toi: .41234 } };
  const r = collisionReport({ contactHash: "0123456789abcdef", take: "her-wedge/board", tiersRun: ["far", "hero", "mid"], events: [FLOATING_HER, tunnel, penNoPin] });
  assert.deepEqual(r.tiersRun, ["hero", "mid", "far"]);
  assert.deepEqual(r.events.map(e => `${e.tier} ${e.ticks[0]} ${e.kind}`), ["hero 1440 penetration", "hero 1440 missed-contact", "mid 10 tunnel"]);
  const her = r.events[1]!;
  assert.deepEqual([her.a.layer, her.b.layer], ["her/body", "redline/seat"], "a is the smaller side");
  assert.deepEqual([her.worst.value, ...her.worst.point, her.limit], [.0341, .21123, .4, -.03, .012], "0.1 mm grid, points 10 µm");
  assert.deepEqual(Object.keys(her), ["kind", "tier", "pin", "a", "b", "ticks", "worst", "limit", "behaviour", "rule", "action"], "the serialisation order");
  assert.equal(r.events[2]!.sweep!.toi, .4123);
  // Deterministic: any input order, the same bytes, hash and JSON.
  const r2 = collisionReport({ contactHash: "0123456789abcdef", take: "her-wedge/board", tiersRun: ["mid", "far", "hero"], events: [penNoPin, FLOATING_HER, tunnel].reverse() });
  assert.equal(r2.hash, r.hash);
  assert.equal(collisionReportJson(r2), collisionReportJson(r));
  assert.deepEqual(encodeCollisionReport(r2), encodeCollisionReport(r));
  assert.match(r.hash, /^[0-9a-f]{16}$/);
  // The codec bytes round-trip to the same record (on the grid).
  const back = decode(COLLISION_REPORT_1, encodeCollisionReport(r)) as unknown as { events: { worst: { value: number } }[]; tiersRun: string[]; take: string };
  assert.deepEqual([back.take, back.tiersRun, Math.round(back.events[1]!.worst.value * 1e4) / 1e4], ["her-wedge/board", ["hero", "mid", "far"], .0341]);
  // Every field is part of the hash.
  assert.notEqual(collisionReport({ contactHash: "0123456789abcdef", take: "her-wedge/board", tiersRun: ["hero"], events: [{ ...FLOATING_HER, limit: .0121 }] }).hash,
    collisionReport({ contactHash: "0123456789abcdef", take: "her-wedge/board", tiersRun: ["hero"], events: [FLOATING_HER] }).hash);
  const json = JSON.parse(collisionReportJson(r));
  assert.deepEqual(Object.keys(json), ["schema", "contactHash", "take", "hz", "tiersRun", "events", "hash"]);
  assert.equal(json.schema, "keel/collision-report@1");
  assert.equal(json.hz, 120);
});

test("events: awaiting-dent (amber) takes report layout @2; reports without it keep their @1 bytes", () => {
  const one = collisionReport({ contactHash: "0123456789abcdef", take: "her-redline/seated", tiersRun: ["hero"], events: [FLOATING_HER] });
  assert.equal(one.schema, "keel/collision-report@1");
  // Pinned: the @1 bytes of this report are those of the layout shipped in 6315c7d6 (checked against HEAD's schema).
  assert.equal(one.hash, "14e8c8bcd55bfc16");
  const sink = { ...FLOATING_HER, kind: "awaiting-dent" as const, worst: { ...FLOATING_HER.worst, value: -.018 }, limit: -.024 };
  const two = collisionReport({ contactHash: "0123456789abcdef", take: "her-redline/seated", tiersRun: ["hero"], events: [FLOATING_HER, sink] });
  assert.equal(two.schema, "keel/collision-report@2");
  assert.deepEqual(two.events.map(e => e.kind), ["awaiting-dent", "missed-contact"], "sorted after over-compression, before missed-contact");
  const back = decode(COLLISION_REPORT_2, encodeCollisionReport(two)) as unknown as { events: { kind: string }[] };
  assert.deepEqual(back.events.map(e => e.kind), ["awaiting-dent", "missed-contact"]);
  assert.throws(() => decode(COLLISION_REPORT, encodeCollisionReport(one)));
  // Pinned: @2 bytes as shipped in 8d0beae3 (the @3 change leaves them alone).
  assert.equal(two.hash, "d9214ddd2efde45a");
});

test("events: one event per cause; the secondary rule (also) takes layout @3", () => {
  const deep = { ...FLOATING_HER, kind: "over-compression" as const, worst: { ...FLOATING_HER.worst, value: -.031 }, limit: -.024,
    also: { kind: "table" as const, table: "keel/surface-classes@1.3.0", row: "skin×seat", at: "packages/entity/src/contact/table.ts:75" } };
  const r = collisionReport({ contactHash: "0123456789abcdef", take: "her-redline/seated", tiersRun: ["hero"], events: [deep] });
  assert.equal(r.schema, "keel/collision-report@3");
  const e = r.events[0]!;
  assert.deepEqual([e.rule.kind, e.also?.kind], ["obligation", "table"]);
  assert.deepEqual(Object.keys(e), ["kind", "tier", "pin", "a", "b", "ticks", "worst", "limit", "behaviour", "rule", "also", "action"], "also right after rule");
  const back = decode(COLLISION_REPORT_3, encodeCollisionReport(r)) as unknown as { events: { also: { kind: string; row: string } }[] };
  // Pinned: @3 bytes as shipped in de86f24d (checked against that commit's schema; the @4 change leaves them alone).
  assert.equal(r.hash, "8262c4386b80fca4");
  assert.deepEqual([back.events[0]!.also.kind, back.events[0]!.also.row], ["table", "skin×seat"]);
  assert.notEqual(r.hash, collisionReport({ contactHash: "0123456789abcdef", take: "her-redline/seated", tiersRun: ["hero"], events: [(({ also: _also, ...rest }) => rest)(deep)] }).hash);
});

test("events: an unverified law field the verdict reads makes the event amber; the list (layout @4) is the source note", () => {
  const pen = { ...FLOATING_HER, kind: "penetration" as const, worst: { ...FLOATING_HER.worst, value: .0031 }, limit: .002, behaviour: "solid" as const,
    rule: { kind: "table" as const, table: "keel/surface-classes@1.5.0", row: "strand×fabric", at: "packages/entity/src/contact/table.ts:131#pairs[11]" },
    unverified: ["tolerance", "allowance"] as const };
  const r = collisionReport({ contactHash: "0123456789abcdef", take: "her-walk/jacket", tiersRun: ["hero"], events: [pen] });
  assert.equal(r.schema, "keel/collision-report@4");
  const e = r.events[0]!;
  assert.deepEqual(e.unverified, ["allowance", "tolerance"], "sorted in LAW_FIELDS order");
  assert.deepEqual(Object.keys(e), ["kind", "tier", "pin", "a", "b", "ticks", "worst", "limit", "behaviour", "rule", "unverified", "action"], "after also (absent here)");
  const back = decode(COLLISION_REPORT_4, encodeCollisionReport(r)) as unknown as { events: { unverified: string[] }[] };
  assert.equal(r.hash, "afa8407323361ddf", "@4 as shipped in cfcb5453");
  assert.deepEqual(back.events[0]!.unverified, ["allowance", "tolerance"]);
  const { unverified: _u, ...plain } = pen;
  assert.equal(collisionReport({ contactHash: "0123456789abcdef", take: "her-walk/jacket", tiersRun: ["hero"], events: [plain] }).schema, "keel/collision-report@1", "without it: @1 bytes");
  for (const u of [[], ["tolerance", "tolerance"], ["colour"]]) assert.throws(() => collisionReport({ contactHash: "0123456789abcdef", take: "t", tiersRun: ["hero"], events: [{ ...pen, unverified: u as never }] }), /must list distinct law fields/);
});

test("events: unverified class fields behind an obligation's bound (gapSource) take layout @5", () => {
  const sink = { ...FLOATING_HER, kind: "awaiting-dent" as const, worst: { ...FLOATING_HER.worst, value: -.018 }, limit: -.024,
    unverifiedClass: [{ class: "skin.thigh", field: "halfPressure" }, { class: "skin.glute", field: "halfPressure" }, { class: "skin.thigh", field: "compress" }] };
  const r = collisionReport({ contactHash: "0123456789abcdef", take: "her-redline/seated", tiersRun: ["hero"], events: [sink] });
  assert.equal(r.schema, "keel/collision-report@5");
  assert.deepEqual(r.events[0]!.unverifiedClass, [{ class: "skin.glute", field: "halfPressure" }, { class: "skin.thigh", field: "compress" }, { class: "skin.thigh", field: "halfPressure" }]);
  const back = decode(COLLISION_REPORT, encodeCollisionReport(r)) as unknown as { events: { unverifiedClass: unknown }[] };
  assert.deepEqual(back.events[0]!.unverifiedClass, r.events[0]!.unverifiedClass);
  // Pinned: @5 bytes as shipped in 9407f15c.
  assert.equal(r.hash, "72fcdee4c7c8eb77");
  assert.throws(() => collisionReport({ contactHash: "0123456789abcdef", take: "t", tiersRun: ["hero"], events: [{ ...sink, unverifiedClass: [] }] }), /distinct \{ class, field \}/);
  assert.throws(() => defineAction({ id: "a", obligations: [{ id: "o", a: "her/body:x", b: "s@sit.support", span: { during: ["seated"] }, gapSource: [{ class: "c", field: "f" }, { class: "c", field: "f" }] }] }), /gapSource/);
});

test("events: the floating-Her acceptance example reads as the design says", () => {
  const r = collisionReport({ contactHash: "0123456789abcdef", take: "her-redline/seated", tiersRun: ["hero"], events: [FLOATING_HER] });
  const e = r.events[0]!;
  assert.equal(`${e.kind} ${e.rule.kind === "obligation" ? e.rule.id : ""} ${e.a.layer}:${e.a.proxy} × ${e.b.layer}@${e.b.proxy}, gap ${e.worst.value} > touch ${e.limit}`,
    "missed-contact sit.ischia her/body:ischial.left × redline/seat@sit.support, gap 0.0341 > touch 0.012");
  assert.deepEqual(e.action, { id: "sit:redline-driver", at: "skyway/src/lobby/driver-performance.ts:790" });
  assert.throws(() => collisionReport({ contactHash: "x", take: "t", tiersRun: ["hero"], events: [{ ...FLOATING_HER, ticks: [5, 2] }] }), ContactFreezeError);
});
