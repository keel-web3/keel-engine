import { expect, test } from "bun:test";
import {
  EYEWEAR_CONTACT_AIR, EYEWEAR_SEAT_AIR,
  eyewearNosePad, measureEyewearNose, seatEyewearOnHead, transformEyewearPoint,
  type EyewearSeatInput,
} from "../src/character-look/eyewear-seat.ts";
import { LENSES } from "../src/character-look/eyewear.ts";

const fitted: EyewearSeatInput = {
  base: [0, 0, 0],
  ears: [[.071, 0, 0], [-.070, 0, 0]],
  supports: [
    { name: "pad-left", points: [[.006, .011, .10]] },
    { name: "pad-right", points: [[-.006, .0112, .10]] },
  ],
  obstacles: [[0, .025, .082], [.016, .021, .099], [-.016, .021, .099]],
  skin: ([, y]) => y,
  massG: 22,
};

test("both nose pads contact before a frame is reported as seated", () => {
  const seat = seatEyewearOnHead(fitted);
  expect(seat.status).toBe("seated");
  expect(seat.pitch).toBeGreaterThan(0);
  expect(seat.contacts.map(c => c.name)).toEqual(["pad-left", "pad-right"]);
  expect(seat.minimumAir).toBeGreaterThanOrEqual(EYEWEAR_SEAT_AIR);
  expect(Math.max(...seat.contacts.map(c => c.air))).toBeLessThan(EYEWEAR_CONTACT_AIR);
  expect(transformEyewearPoint(fitted.supports[0]!.points[0]!, seat)).toEqual(seat.contacts[0]!.at);
  expect(seatEyewearOnHead(fitted)).toEqual(seat);
});

test("a brow or lens collision cannot substitute for nose contact", () => {
  const seat = seatEyewearOnHead({ ...fitted, obstacles: [[.018, .0015, .10]] });
  expect(seat.status).toBe("floating");
  expect(Math.min(...seat.contacts.map(c => c.air))).toBeGreaterThan(.008);
  expect(seat.minimumAir).toBeGreaterThanOrEqual(EYEWEAR_SEAT_AIR);
});

test("an asymmetric nose reports one-sided support", () => {
  const seat = seatEyewearOnHead({
    ...fitted,
    supports: [fitted.supports[0]!, { name: "pad-right", points: [[-.006, .016, .10]] }],
  });
  expect(seat.status).toBe("one-sided");
  expect(seat.contacts[0]!.air).toBeLessThan(EYEWEAR_CONTACT_AIR);
  expect(seat.contacts[1]!.air).toBeGreaterThan(.004);
});

test("the cap ceiling is checked after gravity rotation", () => {
  const topY = .021;
  const seat = seatEyewearOnHead({ ...fitted, topY });
  expect(seat.status).toBe("seated");
  for (const point of fitted.obstacles) expect(transformEyewearPoint(point, seat)[1]).toBeLessThanOrEqual(topY);
  expect(seatEyewearOnHead({ ...fitted, topY: -.02 }).status).toBe("obstructed");
});

test("missing nose measurements do not fabricate an anchor behind the head", () => {
  expect(measureEyewearNose([], .025, .012)).toBeNull();
  const face = [0,.025,.112, 0,.012,.123, .007,.012,.1155, -.011,.013,.1154];
  expect(measureEyewearNose(face, .025, .012)).toEqual({
    bridge: [0, .025, .112], pads: [[.007, .012, .1155], [-.011, .013, .1154]],
  });
});

test("the silicone pad is closed with a separate inner contact and outer arm mount", () => {
  const pad = eyewearNosePad([.01,.02,.10], [1,0,0]);
  expect(pad.face[0]).toEqual([.01,.02,.10]);
  expect(pad.mount[0]).toBeCloseTo(.01135, 7);
  expect(pad.pos.every(Number.isFinite)).toBe(true);
  expect(pad.nor.length).toBe(pad.pos.length);
  const edges = new Map<string, number>();
  for (let i = 0; i < pad.ix.length; i += 3) {
    const tri = pad.ix.slice(i, i + 3);
    for (let e = 0; e < 3; e++) {
      const a = tri[e]!, b = tri[(e + 1) % 3]!;
      const key = a < b ? a + "/" + b : b + "/" + a;
      edges.set(key, (edges.get(key) ?? 0) + 1);
    }
  }
  expect([...edges.values()].every(n => n === 2)).toBe(true);
});

test("clear, light, dark, colored and mirror optics carry distinct renderer parameters", () => {
  expect(LENSES.clear.alpha).toBeLessThan(.2);
  expect(LENSES["yellow-driving"].alpha).toBeGreaterThan(LENSES.clear.alpha);
  expect(LENSES.smoke.alpha).toBeGreaterThan(.9);
  expect(LENSES["blue-tint"].tint[2]).toBeGreaterThan(LENSES["blue-tint"].tint[0]);
  expect(LENSES["blue-tint"].alphaBot).toBeLessThan(LENSES["blue-tint"].alpha);
  expect(LENSES["silver-mirror"].mirror.every(x => x >= .6)).toBe(true);
  expect(LENSES.iridescent.mirror).not.toEqual(LENSES.iridescent.mirror2);
});
