// keel-modules' tree-render: crownShade, writeSegment and sway over the part. A jitter is a callback, and a frame that isn't float32 isn't what
// the part holds, so those take the JavaScript road. The rest of the module holds live lit objects.
export const overrides = (kp, js) => {
  const x = kp.x;
  const slotAt = x.kp_slot();
  let slot = new Float32Array(x.memory.buffer, slotAt, 16), swayV = null, swayAt = 0;
  const live = () => { if (slot.buffer !== x.memory.buffer) slot = new Float32Array(x.memory.buffer, slotAt, 16); return slot; };
  const words = (at, n) => new Uint32Array(x.memory.buffer, at, n);
  return {
    crownShade(frame, slots, jitter) {
      const floats = [frame.grow, frame.x, frame.y, frame.z, slots.dx, slots.dy, slots.dz, slots.rank];
      if (jitter || !floats.every((a) => a instanceof Float32Array) || !(slots.node instanceof Int32Array)) return js.crownShade(frame, slots, jitter);
      const t = Array.from(words(x.kp_crown_arrays(frame.grow.length, slots.count), 9)), f = new Float32Array(x.memory.buffer), i = new Int32Array(x.memory.buffer), c = slots.count;
      f.set(frame.grow, t[0] >>> 2); f.set(frame.x, t[1] >>> 2); f.set(frame.y, t[2] >>> 2); f.set(frame.z, t[3] >>> 2);
      i.set(slots.node.subarray(0, c), t[4] >>> 2);
      f.set(slots.dx.subarray(0, c), t[5] >>> 2); f.set(slots.dy.subarray(0, c), t[6] >>> 2); f.set(slots.dz.subarray(0, c), t[7] >>> 2); f.set(slots.rank.subarray(0, c), t[8] >>> 2);
      kp.check(x.kp_crown());
      return kp.out(Float32Array);
    },
    writeSegment(array, index, a, b, radius) {
      const s = live(), o = index * 16;
      for (let i = 0; i < 16; i += 1) s[i] = array[o + i];
      x.kp_segment(a[0], a[1], a[2], b[0], b[1], b[2], radius);
      for (let i = 0; i < 16; i += 1) array[o + i] = s[i];
    },
    sway(out, px, y, z, elapsed, wind, height, dir = 0) {
      const at = x.kp_sway(px, y, z, elapsed, wind, height, dir);
      if (at !== swayAt || swayV?.buffer !== x.memory.buffer) { swayV = new Float64Array(x.memory.buffer, at, 2); swayAt = at; }
      out.x = swayV[0]; out.z = swayV[1];
      return out;
    },
  };
};
