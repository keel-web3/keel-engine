// What a web page runs to put WebAssembly parts under its modules. It runs after keel/runtime and before any other module, and wraps
// KEEL_ENGINE.define, because the registry's bytes are the catalog's and can't change. A page with no parts still gets it if a module needs it. A module's own code stays what the catalog says: its
// factory runs first, and the kernels replace exports on the api other modules then see. So calls between modules reach a part, and a module's
// calls to itself don't. On-chain documents never contain this file.
//
// Nothing here can stop a page. Any part that won't load, for any reason, leaves its module on JavaScript, and __KEEL_PARTS__ says why.
// A part that traps while running is dropped there and then: that call and every later one go to JavaScript.

const failure = (error) => (error instanceof Error ? `${error.name}: ${error.message}` : String(error));

export function webPartsLoader(parts, scripts = [], page = globalThis) {
  const engine = page.KEEL_ENGINE, content = page.__KEEL_CONTENT__;
  const report = { began: performance.now(), modules: {} };
  Object.defineProperty(page, "__KEEL_PARTS__", { value: report });

  // Parts pin V8's bits. Firefox and WebKit answer some inputs differently in JavaScript, so a part there would change results.
  const brands = page.navigator?.userAgentData?.brands?.map((b) => b.brand) ?? [];
  const onV8 = brands.includes("Chromium") || /\bChrome\//.test(page.navigator?.userAgent ?? "");

  const start = async (id, part) => {
    const at = performance.now();
    try {
      if (!onV8) throw new Error("parts are proved on Chromium only");
      const wasm = content.bytes(part.wasm);
      const glueUrl = `data:text/javascript;base64,${content.url(part.glue).split(",")[1]}`;
      const glue = await import(/* @vite-ignore */ glueUrl);
      const kp = await glue.startPart(wasm);
      report.modules[id] = { form: "wasm", startMs: performance.now() - at, kernels: part.kernels };
      return { glue, kp };
    } catch (error) {
      report.modules[id] = { form: "js", startMs: performance.now() - at, why: failure(error) };
      return null;
    }
  };
  // All at once and straight away: compiling happens beside the modules' own start, not after it.
  const starting = new Map(Object.entries(parts).map(([id, part]) => [id, start(id, part)]));

  const guarded = (id, fast, slow) => {
    const state = report.modules[id];
    const call = function (...args) {
      if (state.form === "js") return slow.apply(this, args);
      try { return fast.apply(this, args); } catch (error) {
        if (!(error instanceof page.WebAssembly.RuntimeError)) throw error;
        state.form = "js";
        state.why = failure(error);
        return slow.apply(this, args);
      }
    };
    return Object.assign(call, fast);
  };

  const withKernels = async (id, api) => {
    const running = await starting.get(id);
    if (!running) return api;
    try {
      const made = running.glue.overrides(running.kp, api);
      for (const name of Object.keys(made)) if (!(name in api)) throw new TypeError(`the glue adds ${name}, which the module doesn't export`);
      const out = { ...api };
      for (const [name, value] of Object.entries(made)) out[name] = typeof value === "function" && typeof api[name] === "function" ? guarded(id, value, api[name]) : value;
      return out;
    } catch (error) {
      report.modules[id] = { form: "js", startMs: report.modules[id].startMs, why: failure(error) };
      return api;
    }
  };

  const define = engine.define;
  engine.define = (manifest, factory) => define(manifest, starting.has(manifest.id) ? async (ctx) => withKernels(manifest.id, await factory(ctx)) : factory);

  // Modules the shell can't run itself. Their bytes reach here checked, like every item.
  for (const id of scripts) {
    const script = page.document.createElement("script");
    script.textContent = new TextDecoder().decode(content.bytes(id));
    page.document.head.append(script);
    script.remove();
  }
}
