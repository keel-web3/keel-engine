# Target profiles

One profile per target, `keel-target@1`. `packages/keel/src/target.ts` and `native/generate/src/target.cpp` read them. Targets inherit from nothing, so a change here reaches one target.

| Field | Meaning |
| --- | --- |
| `id`, `label` | The file's name, and what people read |
| `route` | `onchain` or `offchain`. Only `onchain` may use the on-chain route, and it's the default for `--target` |
| `generate` | `live`, `first_run` or `build`: see "When things generate" in `MOLTEN.md` |
| `forms` | Envelope forms this target runs, in load order. A form not listed is refused at build time |
| `builder` | `onchain`, `document`, `cmake-wasm`, `cmake-native`, or `none` where the builder comes later |
| `maxBytes` | The largest build allowed, or `null` |
| `poolBytes` | What the engine's pool may hold. Left out means no fixed limit |
| `limits`, `judgedOn` | What holds a build back, and what it's measured on |
| `prepare` | Lines of `<path> generate: <mode> [pool] [pool: bytes] [texture: exact]` |
| `fix` | Lines of `<path> key: value` or `<path> = name(key: value)` |

`onchain` lists only `js` until Sprint 5 proves a WASM member through the Inline audits.
