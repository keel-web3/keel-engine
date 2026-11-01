# WebAssembly parts

One standalone `.wasm` per module, built from its C++ with `-flto` and WebAssembly's own exceptions, needing no JavaScript runtime.

A part holds kernels, not a whole module. Its glue, `glue/<module>.mjs`, exports `overrides(kp, js)`: functions with the same names and results as the module's own exports, over the part. Everything else stays the module's JavaScript. The TypeScript engine stays, and calls WASM where that wins.

| File | Holds |
| --- | --- |
| `kp.hpp`, `kp.cpp` | The flat interface: alloc, free, one result buffer, errors, an empty call |
| `src/<module>.cpp` | The kernels, each with a `repeat` entry so the trial can time it with nothing crossing the boundary |
| `glue/<module>.mjs` | Marshals in and out, and hands anything it can't take, such as a callback, back to JavaScript |
| `glue/kp.mjs` | Starts a part and carries bytes across |

`tools/trial/` measures them and `docs/MODULE-TRIAL.md` is the result. What ships is in `catalog/parts/`: the part cut down to the kernels that earned it, with the trial's repeat entries gone. `docs/ENVELOPE.md` says how a host runs one.
