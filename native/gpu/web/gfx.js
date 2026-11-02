// Ports native/gpu/include/keel/gpu/gfx.hpp: keel::gpu::Gfx's enums, defaults and helpers, shared by gfx_webgl2.js and gfx_webgpu.js.
// A backend is an object with the C++ methods by their C++ names (create_texture, begin_pass, draw_indexed, ...). Two places differ
// from C++, because a browser can't wait for the GPU: read_rgba8 returns a Promise of the bytes (null when it can't), and finish()
// returns a Promise. Everything else returns at once, as in C++.

const freeze = (names) => Object.freeze(Object.fromEntries(names.map((n) => [n, n])))

export const Backend = freeze(['sdl', 'gl', 'pack', 'webgpu'])
export const Stage = freeze(['vertex', 'fragment'])
export const Format = freeze(['none', 'rgba8', 'bgra8', 'r8', 'rgba16i', 'rgba32ui', 'rgba16f', 'rgba32f', 'depth32f'])
export const Filter = freeze(['nearest', 'linear'])
export const Wrap = freeze(['clamp', 'repeat'])
export const BufferUse = freeze(['vertex', 'index'])
export const IndexType = freeze(['u16', 'u32'])
export const VertexFormat = freeze(['float1', 'float2', 'float3', 'float4', 'int1', 'int2', 'int3', 'int4', 'u8norm4'])
export const Topology = freeze(['triangles', 'triangle_strip'])
export const Cull = freeze(['none', 'back', 'front'])
export const Blend = freeze(['none', 'premultiplied', 'alpha', 'additive'])
export const Compare = freeze(['less', 'less_equal', 'equal', 'greater', 'greater_equal', 'always'])

export const use_sampled = 1
export const use_colour_target = 2
export const use_depth_target = 4

/** Bytes a texel. */
export function format_bytes(f) {
  switch (f) {
    case 'rgba8': case 'bgra8': case 'depth32f': return 4
    case 'r8': return 1
    case 'rgba16i': case 'rgba16f': return 8
    case 'rgba32ui': case 'rgba32f': return 16
    default: return 0
  }
}

// The C++ structs' defaults, filled in by whatever takes a partial one.
export const texture_desc = (d = {}) => ({ format: 'rgba8', width: 1, height: 1, layers: 1, array: false, use: use_sampled, ...d })
export const texture_region = (r = {}) => ({ x: 0, y: 0, layer: 0, width: 0, height: 0, ...r })
export const sampler_desc = (d = {}) => ({ filter: 'nearest', wrap: 'clamp', ...d })
export const pipeline_desc = (d = {}) => ({
  program: null, layouts: [], attributes: [], topology: 'triangles', blend: 'none', cull: 'none',
  depth_test: false, depth_write: false, depth_compare: 'less_equal', colours: [], depth: 'none', ...d,
})
export const colour_attachment = (c = {}) => ({ texture: null, layer: 0, clear: false, clear_colour: [0, 0, 0, 0], ...c })
export const depth_attachment = (d = {}) => ({ texture: null, clear: false, clear_depth: 1, store: true, ...d })
export const vertex_attribute = (a = {}) => ({ location: 0, slot: 0, format: 'float1', offset: 0, ...a })
export const vertex_layout = (l = {}) => ({ stride: 0, instanced: false, ...l })

/** A view of any ArrayBufferView (or ArrayBuffer) as bytes. */
export function bytes_of(data) {
  if (data instanceof ArrayBuffer) return new Uint8Array(data)
  return new Uint8Array(data.buffer, data.byteOffset, data.byteLength)
}

/** `error` out-params: C++'s std::string*, here an object with a `message` that a failure fills. Null when there is none. */
export function say(error, text, backend) {
  if (error && typeof error === 'object') error.message = text
  else console.error(`keel gfx (${backend}): ${text}`)
  return null
}

/** A stage's sampler names in declaration order: its slots (gfx_gl.cpp declared_samplers). */
export function declared_samplers(s) {
  const out = []
  const word = (c) => /[A-Za-z0-9_]/.test(c)
  for (let i = 0; i < s.length;) {
    if (s.startsWith('//', i)) {
      const e = s.indexOf('\n', i)
      i = e < 0 ? s.length : e
    } else if (s.startsWith('/*', i)) {
      const e = s.indexOf('*/', i + 2)
      i = e < 0 ? s.length : e + 2
    } else if (s.startsWith('uniform', i) && (i === 0 || !word(s[i - 1]))) {
      let end = s.indexOf(';', i)
      if (end < 0) end = s.length
      const statement = s.slice(i, end)
      if (statement.includes('ampler') && !statement.includes('{')) {
        let last = statement.length
        while (last && /\s/.test(statement[last - 1])) last--
        let first = last
        while (first && word(statement[first - 1])) first--
        out.push(statement.slice(first, last))
      }
      i = end
    } else {
      i++
    }
  }
  return out
}

/** FNV-1a, 64 bits, over the UTF-8 bytes: how ahead.cpp and the WGSL table find a text. A 16-digit hex string. */
export function text_key(text) {
  const bytes = new TextEncoder().encode(text)
  // Two 32-bit halves: h = (h ^ b) * 0x100000001b3 mod 2^64, without BigInt in the loop.
  let hi = 0xcbf29ce4, lo = 0x84222325
  for (let i = 0; i < bytes.length; i++) {
    lo ^= bytes[i]
    // h * (2^40 + 0x1b3): lo * 0x1b3 is under 2^41, exact in a double.
    lo >>>= 0
    const p = lo * 0x1b3
    hi = (Math.imul(hi, 0x1b3) + Math.imul(lo, 0x100) + Math.floor(p / 4294967296)) >>> 0
    lo = p >>> 0
  }
  return hi.toString(16).padStart(8, '0') + lo.toString(16).padStart(8, '0')
}
