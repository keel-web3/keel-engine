# WASM textures

`keel/materials` paints its atlas inside WebAssembly, with no module JavaScript, in the on-chain page shape. Evidence is in `docs/evidence/wasm-textures/`.

## Why the first WASM-only token looked different

The WASM never painted it. `catalog/parts/materials.wasm` holds only `resampleArea` and `quantize`: `paintProceduralAtlas` was cut from the part because it ran 5x slower than JS. So `wasm-only.html` fed those kernels a test pattern made by the host (`x*x+y*y`, `x^y`), while the dual token painted with the module's JS and resampled that.

## Three generators

| Part | Maths | Pixels against the module's JS | Raw | Brotli | Carried |
| --- | --- | --- | ---: | ---: | ---: |
| `textures-exact` | `keel::jsmath`, software fma | Same | 83,968 | 28,495 | not on chain |
| `textures-fdlibm` | fdlibm, no fma | Same | 81,133 | 27,658 | 34,937 |
| `textures-int` | Q16 integers, freestanding | Close: see below | 15,631 | 5,987 | 7,563 |
| Atlas JS, minified, for scale | doubles | | 8,006 | 3,506 | |

`textures-fdlibm.cpp` defines `keel::jsmath` itself, so the linker doesn't pull the software fma version and the painter stays the module's `atlas.cpp`. A sine may round differently from V8, but the picture doesn't move: the field is read by rank, so a last-bit change only shows if it reorders two values.

That sameness is measured, not promised. It holds for 44 option sets in Node and for 4 sets by digest and 40 seeds byte by byte in each browser below. It is not proved for every seed.

`textures-int` has the same draws in the same order. Over 24 option sets, 3,615,744 pixels: 94.4% are the same as the module's, 99.93% are within 8 levels, mean difference 0.04 levels a channel, worst 131. `tools/wasm-textures/int-paint.mjs` is the same code in JS, and equals it byte for byte.

## Time

Median ms, warm. PC is Windows x64, stock Chrome 156 and Firefox 159. Mac is M4 Max, Chrome 156 and Playwright's Firefox 157 and WebKit 26.5, because stock Firefox on the Mac never opened the page headless. Mac load was 17 to 45, so read small differences as noise. Firefox and WebKit clocks are coarse under 1 ms. Raw results are in `docs/evidence/wasm-textures/`.

| Chrome, Mac | JS | Int JS | Exact WASM | fdlibm WASM | Int WASM |
| --- | ---: | ---: | ---: | ---: | ---: |
| 256 atlas, 192 art | 17.9 | 11.7 | 107.1 | 16.4 | 3.4 |
| 1024, 384 art | 92.4 | 42.9 | 413.2 | 61.2 | 13.7 |
| 2048, 768 art | 324.8 | 148.8 | 1606.5 | 225.4 | 53.1 |
| 4096, 1536 art | 1320.8 | 594.5 | 6816.6 | 954.2 | 221.8 |

| Firefox, PC | JS | Int JS | Exact WASM | fdlibm WASM | Int WASM |
| --- | ---: | ---: | ---: | ---: | ---: |
| 256 atlas, 192 art | 21 | 16 | 103 | 19 | 5 |
| 1024, 384 art | 82 | 61 | 395 | 71 | 20 |
| 2048, 768 art | 313 | 230 | 1546 | 269 | 78 |
| 4096, 1536 art | 1405 | 1013 | 6556 | 1156 | 345 |

The integer form also swaps the module's comparison sort for a radix sort, so its gain isn't integers alone. Integer JS and WASM use the same sort, and there WASM is about 2x to 4x ahead on the long jobs, depending on the browser.

## Tiny calls

An empty call into WASM costs 1.5 to 4.5 ns, where a JS call to a small function inlines to almost nothing. One integer sine across the boundary costs 2.2 to 4.8 ns against 1.4 to 10 ns in JS, so tiny calls are about even and WebKit's JS wins. Marshalling is on top: copying a picture out is paid per call. The win is in loops that stay inside.

## Rebuilding

```bash
emcmake cmake -S native -B native/build/parts-o3 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_FLAGS_RELEASE= -DCMAKE_C_FLAGS_RELEASE= -DKEEL_WASM_PARTS=ON -DKEEL_PARTS_OPT=-O3 -DKEEL_BUILD_TESTS=OFF
cmake --build native/build/parts-o3 --target keel_part_textures-exact keel_part_textures-fdlibm keel_part_textures-int
node tools/wasm-textures/build.mjs
node tools/wasm-textures/check-node.mjs out/wasm-textures/parts/textures-exact.wasm out/wasm-textures/parts/textures-fdlibm.wasm
node tools/wasm-textures/check-int.mjs out/wasm-textures/parts/textures-int.wasm
node tools/wasm-textures/build-token.mjs
node tools/wasm-onchain/publish.mjs textures --dry
```

`bench.mjs <browser> <kind> <result.json>` runs the bench page, `summary.mjs` prints it, `report.mjs` writes the byte report from a fork run.
