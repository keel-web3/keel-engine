// keel/codec: sha256, decode and encodeRetroClip over the part. A schema crosses once. A decoded value crosses as JSON text, so decode takes only a
// schema whose values are plain JSON: fromJSON would put a union's tag last where decode puts it first. Bytes, big numbers, maps and the like,
// options, other schemas' documents and refusals stay in JavaScript, so a refusal is the TypeScript's own.
const whole = Number.isInteger;
const LEAVES = new Set(["uint", "int", "bool", "fixed", "float", "enum", "varuint", "varint", "string", "ref", "num", "self"]);
/** Is a schema's value the same thing as its JSON text? An optional only counts as a struct's field, where left out means an absent key. */
function plain(r) {
  if (LEAVES.has(r.kind)) return true;
  const field = (f) => plain(f.type.kind === "optional" ? f.type.of : f.type);
  switch (r.kind) {
    case "array": case "nullable": case "named": case "rec": case "runs": case "delta": return plain(r.of);
    case "struct": return !r.open && r.ext.length === 0 && r.fields.every(field);
    case "tuple": return r.items.every(plain);
    case "union": return r.variants.every(field);
    default: return false;
  }
}

export const overrides = (kp, js) => {
  const x = kp.x;
  const handles = new WeakMap();
  const handleOf = (schema) => {
    let id = handles.get(schema);
    if (id === undefined) {
      if (plain(js.toRecord(schema, { docs: false }))) {
        const own = js.encodeSchema(schema), at = kp.put(own);
        id = x.kp_schema_add(at, own.length);
        x.kp_free(at);
      } else id = -1;
      handles.set(schema, id);
    }
    return id;
  };
  return {
    sha256(data) {
      if (!(data instanceof Uint8Array)) return js.sha256(data);
      const at = kp.put(data);
      const ok = x.kp_sha256(at, data.length);
      x.kp_free(at);
      return ok ? kp.out() : js.sha256(data);
    },

    decode(schema, bytes, opts) {
      if ((opts && Object.keys(opts).length > 0) || !(bytes instanceof Uint8Array)) return js.decode(schema, bytes, opts);
      const id = handleOf(schema);
      if (id < 0) return js.decode(schema, bytes);
      const at = kp.put(bytes);
      const ok = x.kp_decode(id, at, bytes.length);
      x.kp_free(at);
      return ok ? JSON.parse(kp.outText()) : js.decode(schema, bytes);
    },

    encodeRetroClip(frames, views, anchorPhases = 4) {
      const n = frames.length, each = n > 0 ? frames[0].length : 0;
      if (n === 0 || !whole(views) || !whole(anchorPhases) || !frames.every((f) => f instanceof Uint8Array && f.length === each)) return js.encodeRetroClip(frames, views, anchorPhases);
      const at = x.kp_alloc(n * each);
      const heap = kp.heap();
      frames.forEach((f, i) => heap.set(f, at + i * each));
      const ok = x.kp_retro_clip(at, n, each, views, anchorPhases);
      x.kp_free(at);
      if (!ok) return js.encodeRetroClip(frames, views, anchorPhases);
      const out = kp.out(), head = new Uint32Array(out.buffer, 0, 3), [dataLen, offsetLen, baseLen] = head;
      const offsets = new Uint16Array(out.buffer.slice(12, 12 + offsetLen * 2)), bases = new Uint16Array(out.buffer.slice(12 + offsetLen * 2, 12 + (offsetLen + baseLen) * 2));
      return { data: out.slice(12 + (offsetLen + baseLen) * 2, 12 + (offsetLen + baseLen) * 2 + dataLen), offsets, bases, frames: n, views };
    },
  };
};
