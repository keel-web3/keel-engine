// keel/controls: stickValue over the part.
export const overrides = (kp) => {
  let view = null;
  return {
    stickValue(dx, dy, radius, deadzone = 0.12) {
      const x = kp.x, at = x.kp_stick_value(dx, dy, radius, deadzone);
      if (view === null || view.buffer !== x.memory.buffer) view = new Float64Array(x.memory.buffer, at, 4);
      return { x: view[0], y: view[1], knob: { x: view[2], y: view[3] } };
    },
  };
};
