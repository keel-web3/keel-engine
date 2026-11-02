// Which Gfx a page starts on, by browser, from what was measured (2026-11-02, the space game's page, 21,460-frame replay; browser-native.md):
//   Chrome 156    WebGPU. Less CPU a frame than WebGL2 (M3 Pro 2.5 against 3.1 ms p50; RTX 3080 Ti 2.6 against 8.0) and a sooner first frame.
//   Firefox 159   WebGPU where it has an adapter (Mac, with a window: 1.0 against 3.0 ms p50, first frame 0.3 s against 1.2 s). Headless
//                 and on the PC it has none, so the page falls back to WebGL2.
//   Safari 17.6   WebGL2: it has no WebGPU. Safari 26 has it, unmeasured here, so Safari stays on WebGL2 until it's measured.
// The other is always the fallback, and ?gpu=webgpu|webgl2 picks one.
export function preferred_backend(nav = typeof navigator === 'undefined' ? null : navigator) {
  if (!nav || !nav.gpu) return 'webgl2'
  const agent = nav.userAgent ?? ''
  const safari = /Safari\//.test(agent) && !/(Chrome|Chromium|CriOS|Edg|Firefox|FxiOS)\//.test(agent)
  return safari ? 'webgl2' : 'webgpu'
}
