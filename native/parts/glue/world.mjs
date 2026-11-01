// keel/world: worldSeed, a named stream's draws and parseLocks over the part. The rest of a stream is JavaScript on top of f, and createWorld stays JavaScript.
export const overrides = (kp, js) => {
  const x = kp.x;
  const free = typeof FinalizationRegistry === "function" ? new FinalizationRegistry((h) => x.kp_stream_free(h)) : null;
  return {
    worldSeed(seed) {
      const [at, n] = kp.text(String(seed));
      const ok = x.kp_world_seed(at, n);
      x.kp_free(at);
      kp.check(ok);
      return kp.outText();
    },
    namedStream(seed, name, cursor = 0) {
      const S = js.namedStream(seed, name, cursor);
      const [a, an] = kp.text(String(seed)), [b, bn] = kp.text(name);
      const h = x.kp_stream_new(a, an, b, bn);
      x.kp_free(a); x.kp_free(b);
      free?.register(S, h);
      S.f = () => x.kp_stream_f(h, S.cursor++);
      return S;
    },
    parseLocks(text) {
      const [at, n] = kp.text(String(text ?? ""));
      const ok = x.kp_parse_locks(at, n);
      x.kp_free(at);
      // (A refusal comes from the TypeScript, so it's the same error.)
      if (!ok) return js.parseLocks(text);
      return JSON.parse(kp.outText());
    },
  };
};
