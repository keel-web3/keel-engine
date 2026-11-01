// keel/targets: resolveTarget over the part. Nothing of an odd shape crosses, and every refusal comes from JavaScript.
const RENDERERS = { frames: 0, program: 1 };
const MESH = ["low", "medium", "high"];
const KEYS = ["detail", "meshDetail", "views", "phases", "variants", "particles"];
const num = (v) => (typeof v === "number" ? v : NaN);

function side(v, schema, f, words) {
  if (!v || v.schema !== schema || typeof v.id !== "string") return false;
  const q = v.quality, mesh = q ? MESH.indexOf(q.meshDetail) : -1;
  if (mesh < 0 || typeof v.stereo !== "boolean" || !Array.isArray(v.renderers) || !Array.isArray(v.input)) return false;
  f.push(num(q.detail), mesh, num(q.views), num(q.phases), num(q.variants), num(q.particles), num(v.surfaces), v.stereo ? 1 : 0, v.renderers.length);
  for (let i = 0; i < v.renderers.length; i += 1) {
    const r = v.renderers[i];
    if (r !== "frames" && r !== "program") return false;
    f.push(RENDERERS[r]);
  }
  for (let i = 0; i < v.input.length; i += 1) {
    if (typeof v.input[i] !== "string") return false;
    words.push(v.input[i]);
  }
  return true;
}

export const overrides = (kp, js) => ({
  resolveTarget(age, device) {
    const f = [], ageWords = [age?.id], deviceWords = [];
    if (!side(age, js.AGE_SCHEMA, f, ageWords)) return js.resolveTarget(age, device);
    ageWords.splice(1, 0, device?.id);
    if (!side(device, js.DEVICE_SCHEMA, f, deviceWords) || !device.budget) return js.resolveTarget(age, device);
    const b = device.budget, tri = b.triangles;
    f.push(num(b.objectBytes), num(b.bundleBytes), tri === undefined ? 0 : 1, tri === undefined ? 0 : num(tri), age.input.length, device.input.length);
    const text = [...ageWords, ...deviceWords].join("\0");
    if (!text.isWellFormed()) return js.resolveTarget(age, device);
    const x = kp.x, nums = kp.put(Float64Array.from(f)), [at, n] = kp.text(text);
    const ok = x.kp_resolve_target(nums, f.length, at, n);
    x.kp_free(nums); x.kp_free(at);
    if (!ok) return js.resolveTarget(age, device);
    const o = kp.out(Float64Array), a = age.quality;
    const quality = { detail: o[1], meshDetail: MESH[o[2]], views: o[3], phases: o[4], variants: o[5], particles: o[6] };
    return {
      schema: js.TARGET_PLAN_SCHEMA, age: age.id, device: device.id, renderer: o[0] === 0 ? "frames" : "program", quality,
      surfaces: age.surfaces, stereo: age.stereo, budget: { ...b },
      reduced: KEYS.filter((_, i) => o[7] & (1 << i)),
    };
  },
});
