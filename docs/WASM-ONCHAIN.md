# WASM on chain

Two works on Sepolia run a real part under the registered Inline shell, read through `tokenURI`. Evidence is in `docs/evidence/sprint-5/`.

| Work | Collection | Runs |
| --- | --- | --- |
| Dual | `0xfFbA7Da7517cE05EE8F7716823D1B8504e25ee57` #1 | `keel/materials`: its JavaScript, its glue, and kernels from `materials.wasm` |
| WASM only | `0x56C7F8fa93c3E1290D30f4544e3030e4d03C9772` #1 | The same WASM with no module JavaScript, under a `wasm/main` envelope |

## How WASM gets through Inline

A resource with media type `application/wasm` needs nothing special. The compiler compresses it like any other member and carries it as URI81 text. The shell decodes it, checks it, and adds `'wasm-unsafe-eval'` to the work's frame only when the graph has a WASM item. A page reads it with `__KEEL_CONTENT__.bytes(id)`.

The shell's content object has `url`, `bytes` and `resources`, and nothing else. `text` and `json` don't exist here, though `keel-python-runtime`'s older gateway had them. There is no top-level await, so a page starts from an async function.

## Sharing one object

This follows `keel-python-runtime`: pin one object and let every work name it. Objects are addressed by content, so a second work with the same WASM reuses it with no new storage. The dual work stored the WASM member. The WASM-only work paid for 10,379 new bytes and reused 25,600.

## Workers

The registered shell sets no `worker-src`, so workers fall back to `script-src`, which allows `blob:`. A blob worker compiled and ran the WASM in Chrome, Firefox and WebKit from chain bytes.

The SDK viewer's `packages/viewer/src/sandbox.ts` said `worker-src 'none'`. It now says `blob:` only when the work has the WebAssembly capability, and keeps `'none'` otherwise. A worker inherits the policy, so it has no network.

## Rebuilding

```bash
KEEL_BUILT_ROOT=<checkout with built dist/> node tools/wasm-onchain/build.mjs
node tools/wasm-onchain/publish.mjs dual --dry
node tools/wasm-onchain/readback.mjs dual <collection>
node tools/wasm-onchain/play.mjs out/wasm-onchain/dual/sepolia/token.html chrome
node tools/wasm-onchain/report.mjs
```

`publish.mjs` sends one transaction at a time. Before each send it checks the chain id, waits for the RPC to reach the last receipt's block, and takes a live gas estimate. It saves each hash before waiting, so a resume reads that receipt rather than sending again. A failed receipt writes `FAILED` and stops every later run.
