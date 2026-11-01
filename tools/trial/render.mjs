// screenTile is the one computing function render exports with no GL in it. The rest of the module is shader text and GL calls.
const SCREENS = ["bayer2", "bayer4", "bayer8", "chunky", "halftone", "coarseDot", "lines", "diagonal", "hatch", "stipple", "ign", "checker", "weave"];

export default {
  id: "keel/render",
  suites: [],
  port: true,
  kernels: [{
    name: "screenTile",
    workload: "all 13 screens at the 192 square tile",
    make(js, glue, kp) {
      const x = kp.x;
      x.kp_screen_prepare(192);
      for (const id of SCREENS) { const [at, n] = kp.text(id); x.kp_screen_hold(at, n); x.kp_free(at); }
      return {
        runJs: () => SCREENS.map((id) => js.screenTile(id)),
        runWasm: () => SCREENS.map((id) => glue.screenTile(id)),
        inner: (m) => x.kp_screen_repeat(m),
        check() {
          let count = 0;
          const outcome = (f, ...a) => { try { return { v: f(...a) }; } catch (e) { return { e: e.message }; } };
          for (const id of [...SCREENS, "nope", "constructor", ""]) for (const tile of [undefined, 0, 1, 2, 3, 7, 8, 16, 63, 64, 65, 96, 192, 193, 256, 257]) {
            const a = outcome(js.screenTile, id, tile), b = outcome(glue.screenTile, id, tile);
            if (a.e !== b.e) throw new Error(`screenTile refusal differs for ${id} ${tile}: ${a.e} / ${b.e}`);
            if (a.v && (a.v.constructor !== b.v.constructor || Buffer.compare(a.v, b.v))) throw new Error(`screenTile differs for ${id} ${tile}`);
            count += 1;
          }
          return count;
        },
      };
    },
  }],
};
