# KEEL native

The C++20 runtime. It's held to the TypeScript engine by the shared vectors in `../vectors`, on every host, to the bit.

```bash
npm run native:vectors   # build and run on this host
npm run wasm:vectors     # the same as WebAssembly under Node (needs emcc)
npm run gate:foundations # size, origin, vectors on TypeScript, native and WebAssembly
```

Every build passes `-ffp-contract=off`, because a fused multiply-add rounds once where the TypeScript rounds twice. Without it the vectors fail on arm64. MSVC uses `/fp:precise`.

| Folder | What |
| --- | --- |
| `keel/` | One library per TS module, see `keel/CMakeLists.txt`: no platform code |
| `gpu/` | The mesh pass on `keel::gpu::Gfx`. Build with `-DKEEL_BUILD_GPU=ON`: `keel_gpu_core` (no SDL, no GL), `keel_gpu` (adds SDL GPU), `keel_gpu_gl` (adds WebGL2 and desktop GL) |
| `tools/` | Shader generators |
| `cmake/plugin.cmake` | The plug-in interface |
| `ORIGIN.json` | Where every file here came from |

## Live shaders

`keel_gpu_gl` runs GLSL ES 3.00 text, compiled by the browser or the driver, and it follows Pixels Level 1: no banned built-in, `highp` everywhere, `invariant gl_Position`. The set is generated from the engine's own strings, with its maths in `gpu/shaders_gles/exact.glsl`. SDL GPU embeds SPIR-V and MSL built from the same strings and the same `exact.glsl`, so it follows the same rules. `keel_gles_check` reads both sets as the GPU gets them.

```bash
node native/tools/meshpass/gen-shaders.mjs --gles --dump <dir>    # regenerate; --check fails if it's out of date
node native/tools/meshpass/gen-shaders.mjs                        # the SDL set's GLSL 450 and its table
node native/tools/shaders.mjs                                     # compiles it to SPIR-V and MSL (glslc, spirv-cross), writes shaders.inc
<build>/gpu/keel_gles_check                                       # fails on a banned built-in in either set, and on a planted one it can't find
node native/tools/meshpass/compile-gles.mjs <dir>                 # compile and link in a real browser, std140 offsets, maths against Math

# one real frame on each backend
cmake -S native -B <build> -G Ninja -DKEEL_BUILD_GPU=ON -DKEEL_BUILD_GFX_SMOKE=ON -DCMAKE_PREFIX_PATH=/opt/homebrew/opt/sdl3
cmake --build <build> --target gfx_smoke && <build>/gpu/gfx_smoke --out <dir>
emcmake cmake -S native -B <wasm> -G Ninja -DCMAKE_BUILD_TYPE=Release -DKEEL_BUILD_GPU=ON -DKEEL_BUILD_GFX_SMOKE=ON
cmake --build <wasm> --target gfx_smoke && node native/tools/meshpass/compile-gles.mjs --page <wasm>/gpu/gfx_smoke.html --out <dir>
```

## Generation

`generate/` is when things get made: paths, `prepare`, `fix`, target profiles, the cache, packs, and `file` and `derive` level sources. `docs/ENVELOPE.md` has the formats and `recipes/targets/` the profiles.

```sh
npm run native:generate     # build and run keel_generate_test
keel_generate_tool get --target recipes/targets/web.json --cache out/cache "hills(seed: 7)"
node tools/test-generate-web.mjs <wasm build>/generate <native build>/generate/keel_generate_tool   # real browser storage
```

## Origin

`keel-engine` is public and MIT. A file enters `native/` only with an entry in `ORIGIN.json` naming its source commit, its licence and the public code it descends from. `npm run native:origin` fails on anything else, and also on private formats, includes of private modules and KILN code, across `native/`, `vectors/`, `recipes/` and `compiler/`. Run it before any push. With `KEEL_PRIVATE_DIR` set it also refuses any file the companion holds.

Private, unclear or KILN code goes in the private companion repo, and moves here only with the owner's approval, file by file.

## Plug-in interface, version 1

A companion plugs in without entering this repository. The public build never needs it.

```bash
cmake -S native -B native/build/engine -G Ninja -DKEEL_PRIVATE_DIR=/path/to/companion
```

The companion holds:

- `plugin.json`: `{"format":"keel-native-plugin@1","interface":1}`. A mismatch stops the configure.
- `native/CMakeLists.txt`, which runs after the public targets exist and links them.

It can call three functions, defined in `cmake/plugin.cmake`:

| Function | Effect |
| --- | --- |
| `keel_plugin_module(<name> ROOT <dir> DEPS <targets>)` | Builds `keel_<name>` from `<dir>/src/<name>`, with `<dir>/include` public |
| `keel_plugin_ops(<target>)` | `<target>` defines `void keel_plugin_ops(keel::vectors::Table&)`, adding ops to the vector runner |
| `keel_plugin_vectors(<dir>)` | Adds `<dir>/manifest.json` to the runner's suites |

The dependency runs one way. A plug-in may include public headers, and nothing here may include a plug-in's. A plug-in that needs a change in public code asks for an interface change, and the version goes up.
