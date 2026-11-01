## What the numbers say

- **Long kernels win, short calls lose.** Of 27 kernels under 1 us in JS, 2 earned a place. An empty call costs 2 to 15 ns. Marshalling is the real cost: 18 kernels are faster than JS inside WASM and slower through the glue.
- **`keel::jsmath` costs more than the boundary.** 20 kernels run slower than JS with nothing crossing, including `lit` torus, `tree-mechanics`, `biome` relief, atlas painting and the quantizer. C++ repeats V8's fused multiply-adds to match its bits, and WebAssembly has no fused instruction, so `std::fma`, `sin` and `pow` run in software. Under load, `std::fma` took 28.6 ns against 4.1 ns for a plain multiply-add. That was traced for `paintTileAtlas` and the quantizer, and is inferred for the rest. Relaxed SIMD's fused add is allowed to differ by host, so it can't hold bits.
- **-O3 beats -Oz here.** A kernel's median time is 1.16x longer at -Oz, and up to 4.52x. -O3 costs a median 11% more brotli bytes. Shipped parts are -O3.
- **Nothing wins on size.** A part replaces no JavaScript, because the JS stays underneath. The 24 dual modules add 1,527,752 raw bytes, 534,209 brotli. In 15 of them the added bytes are more than the module's own JS. `worldgen` adds 114,341 brotli, `codec` 79,981, `city` 45,098.
- **Every part repeats libc and its libraries.** That breaks "nothing is stored twice" between parts. One shared part is Sprint 5's question.
- **Cold is often worse.** 20 of the 39 kept kernels lose on a first call, because the part has to start. `evalExpr` is 0.1 ms in JS against 20.3 ms cold. Warm decides here, as the rule says, and a one-shot use should stay JS.

## Where this falls short

- **Speed is Node on two Macs.** No browser, Windows or phone number exists. Parts need WebAssembly exceptions, and no browser has loaded one yet.
- **The second machine was busy,** with a 1-minute load of 25 to 37. The plan's overload rule didn't stop the run, and turns between forms share the noise, but small differences there mean little.
- **Kernel speed isn't scene speed.** The plan's risk table says whole-scene measurement decides, and none was taken. An override reaches callers through the module's exports only, so a module's own internal calls stay JS.
- **A part isn't a conversion.** Kernels don't meet "Every converted module": no per-part generation, paths, save and reload or part ids come with them, and a dual module's surface is still mostly JS.
- **Ports have no shared suite.** `alchemy`, `arena`, `builder`, `capture`, `decal`, `driver`, `handheld`, `import`, `proof`, `replay`, `studio`, `ui` and `vehicle` have no C++ library, so these kernels are held only by contract vectors and at least 200 seeded inputs in `tools/trial/`. That isn't the drift guard shared vectors give.
- **Contract vectors may not reach a kernel.** Many only check the export surface. The bit check and shared suites do the real holding.
- **Some glue assumes readonly inputs.** `road` and `driver` copy a `Path` once by identity, and `stepVehicle` reads a spec each step as if it won't change. The types say readonly, but typed array contents can still be written.
- **Rebuilds match on this Mac only,** with emcc 6.0.5. No other compiler was tried.

## Kernels held back

These won on speed and have a behaviour difference, so they aren't in a dual envelope. Each needs a glue change, and they're some of the best wins.

| Kernel | Speed | Difference |
| --- | --- | --- |
| `physics` createCharacter step | 2.8x | Copies the world once, where TS reads boxes live |
| `level` generateLevel | 3.7x | `terrain.version` comes back 0, and report times are 0 |
| `view` terrainChunkMesh | 2.5x | Asks `material` once per type and part, not per tile |
| `flora` motion frame | 1.5x | A list refilled in place while asleep wakes it |

## Bugs found in TS, left alone

- `keel/ui` `crisp` never returns when `cov` has NaN or is shorter than `w * h`.
- `keel/decal` `rasterize` never returns with `scale: Infinity`.
- `codec` `fromJSON` puts a union's tag last, where `decode` puts it first.

No bit difference between TS and C++ turned up anywhere.
