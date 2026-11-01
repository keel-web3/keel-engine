// keel/proof: keccak256 over the part. Anything but a Uint8Array stays in JavaScript.
export const overrides = (kp, js) => ({
  keccak256(data) {
    if (!(data instanceof Uint8Array)) return js.keccak256(data);
    const at = kp.put(data);
    kp.x.kp_keccak256(at, data.length);
    kp.x.kp_free(at);
    return kp.out();
  },
});
