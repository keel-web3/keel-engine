export const overrides = (kp) => ({
  boxDistance: (p, lo, hi) => kp.x.kp_box_distance(p[0], p[1], p[2], lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]),
});
