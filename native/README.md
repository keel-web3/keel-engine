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
| `gpu/` | `keel_gpu`, the mesh pass on SDL3. Build with `-DKEEL_BUILD_GPU=ON` |
| `tools/` | Shader generators |
| `cmake/plugin.cmake` | The plug-in interface |
| `ORIGIN.json` | Where every file here came from |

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
