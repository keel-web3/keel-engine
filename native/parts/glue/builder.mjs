// keel/builder: greedy box merging over the part. The label callback and the dense copy stay in JavaScript; only the merge crosses.
const orderOk = (o) => Array.isArray(o) && o.length === 3 && o.every((a) => a === 0 || a === 1 || a === 2);

export const overrides = (kp, js) => {
  const x = kp.x;
  const read = (min) => {
    const b = kp.out(Int32Array), out = [];
    for (let i = 0; i < b.length; i += 7) out.push({ min: [min[0] + b[i], min[1] + b[i + 1], min[2] + b[i + 2]], size: [b[i + 3], b[i + 4], b[i + 5]], label: b[i + 6] });
    return out;
  };
  const greedyGrid = (labels, size, min, order) => {
    const [sx, sy, sz] = size;
    if (!(labels instanceof Int32Array) || !orderOk(order) || ![sx, sy, sz].every((v) => Number.isInteger(v) && v >= 0) || sx * sy * sz !== labels.length) return js.greedyGrid(labels, size, min, order);
    const at = kp.put(labels);
    const ok = x.kp_greedy(at, sx, sy, sz, order[0], order[1], order[2]);
    x.kp_free(at);
    kp.check(ok);
    return read(min);
  };
  return {
    greedyGrid,
    greedyBoxes(model, { label, order = "best" } = {}) {
      const d = model.dense();
      if (!d.data.length) return [];
      const labels = js.labelGrid(d, label);
      if (order !== "best") return greedyGrid(labels, d.size, d.min, order);
      const at = kp.put(labels);
      const ok = x.kp_greedy_best(at, d.size[0], d.size[1], d.size[2]);
      x.kp_free(at);
      kp.check(ok);
      return read(d.min);
    },
  };
};
