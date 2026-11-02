// keel::gpu::Gfx on WebGPU, behaving as gfx_gl.cpp does, so passes written for GL (MeshPass, the GLSL ES texts) run unchanged.
//   const gfx = await make_webgpu_gfx(canvas, { ahead })    // ahead: ahead_wgsl.js's table (tools/wgsl-ahead.mjs)
// GL's coordinates, kept: bottom_up() is true. The ahead WGSL flips clip y and maps z -w..w to 0..w, so a texture's row 0 is the
// picture's bottom row and gl_FragCoord counts rows from it, as on WebGL; front faces wind clockwise to match. set_scissor takes rows
// from row 0, as GL's does. The default target is a texture of the canvas's size, GL's way up; end_frame copies it to the canvas the
// right way up.
// Differences from C++ (gfx.js): read_rgba8 and finish return Promises. create_program finds the WGSL by the GLSL texts' keys and fails
// for a program the table hasn't got. Uniforms: one ring of 256-byte-aligned blocks a submit, bound with dynamic offsets.

import { bytes_of, format_bytes, say, texture_desc, sampler_desc, pipeline_desc, texture_region, text_key, use_colour_target, use_depth_target } from './gfx.js'
import { gles_shader_text } from './gles_text.js'

const SAY = 'webgpu'
const BIND = 16384          // bytes a uniform binding reads (the biggest keel block is 2000)
const CHUNK = 1 << 20       // a ring chunk; more chunks when a submit needs them

const FORMATS = {
  rgba8: 'rgba8unorm', bgra8: 'bgra8unorm', r8: 'r8unorm', rgba16i: 'rgba16sint', rgba32ui: 'rgba32uint', rgba16f: 'rgba16float',
  rgba32f: 'rgba32float', depth32f: 'depth32float',
}
const COMPARE = { less: 'less', less_equal: 'less-equal', equal: 'equal', greater: 'greater', greater_equal: 'greater-equal', always: 'always' }
const VERTEX = {
  float1: 'float32', float2: 'float32x2', float3: 'float32x3', float4: 'float32x4',
  int1: 'sint32', int2: 'sint32x2', int3: 'sint32x3', int4: 'sint32x4', u8norm4: 'unorm8x4',
}
const BLEND = {
  premultiplied: { src: 'one', dst: 'one-minus-src-alpha' },
  alpha: { src: 'src-alpha', dst: 'one-minus-src-alpha' },
  additive: { src: 'one', dst: 'one' },
}
const integer = (f) => f === 'rgba16i' || f === 'rgba32ui'

// The blit: a triangle over the target, uv 0..1 from row 0 (or flipped), nearest by texel or linear by the sampler.
const BLIT = `
override flip: f32 = 0.0;
struct V { @builtin(position) at: vec4<f32>, @location(0) uv: vec2<f32> }
@vertex fn vs(@builtin(vertex_index) i: u32) -> V {
  let p = vec2<f32>(f32((i << 1u) & 2u), f32(i & 2u)) * 2.0 - 1.0;
  var v: V;
  v.at = vec4<f32>(p, 0.0, 1.0);
  let y = (1.0 - p.y) * 0.5;
  v.uv = vec2<f32>((p.x + 1.0) * 0.5, select(y, 1.0 - y, flip > 0.5));
  return v;
}
@group(0) @binding(0) var src: texture_2d<f32>;
@group(0) @binding(1) var smp: sampler;
@fragment fn nearest(v: V) -> @location(0) vec4<f32> {
  let size = vec2<i32>(textureDimensions(src));
  let at = clamp(vec2<i32>(floor(v.uv * vec2<f32>(size))), vec2<i32>(0), size - 1);
  return textureLoad(src, at, 0);
}
@fragment fn linear(v: V) -> @location(0) vec4<f32> { return textureSampleLevel(src, smp, v.uv, 0.0); }
`

class GfxWebGPU {
  constructor(device, context, canvas_format, ahead, adapter_info) {
    this.device = device
    this.context = context
    this.canvas_format_ = canvas_format
    this.ahead_ = ahead ?? {}
    this.info_ = adapter_info
    this.filterable32_ = device.features.has('float32-filterable')
    this.errors_ = 0
    device.addEventListener('uncapturederror', (e) => {
      if (this.errors_++ < 4) console.error(`keel gfx (webgpu): ${e.error.message}`)
    })
    this.align_ = device.limits.minUniformBufferOffsetAlignment
    this.encoder_ = null
    this.pass_ = null
    this.chunks_ = []           // { buffer, staging, used }
    this.chunk_ = 0
    this.groups0_ = new Map()   // 'a,b' chunk pair -> bind group
    this.last_ = [null, null]   // last block a stage: bytes
    this.at_ = [null, null]     // its { chunk, offset } this submit, or null
    this.units_ = []            // unit -> { texture, sampler }, kept across pipelines as GL keeps texture units
    this.modules_ = new Map()   // WGSL text -> module
    this.layout0_ = device.createBindGroupLayout({
      entries: [0, 1].map((binding) => ({ binding, visibility: GPUShaderStage.VERTEX | GPUShaderStage.FRAGMENT, buffer: { type: 'uniform', hasDynamicOffset: true } })),
    })
    this.dummies_ = new Map()
    this.nearest_ = device.createSampler({ magFilter: 'nearest', minFilter: 'nearest' })
    this.linear_ = device.createSampler({ magFilter: 'linear', minFilter: 'linear' })
    this.default_ = null
    this.drew_default_ = false
    this.set_default_target_size(context ? context.canvas.width : 1, context ? context.canvas.height : 1)
    this.blit_module_ = device.createShaderModule({ code: BLIT })
    this.blit_layout_ = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'float' } },
        { binding: 1, visibility: GPUShaderStage.FRAGMENT, sampler: { type: 'filtering' } },
      ],
    })
    this.blit_unfilterable_layout_ = device.createBindGroupLayout({
      entries: [
        { binding: 0, visibility: GPUShaderStage.FRAGMENT, texture: { sampleType: 'unfilterable-float' } },
        { binding: 1, visibility: GPUShaderStage.FRAGMENT, sampler: { type: 'non-filtering' } },
      ],
    })
    this.blits_ = new Map()
  }

  backend() { return 'webgpu' }
  bottom_up() { return true }
  renderer() {
    const i = this.info_ ?? {}
    return [i.vendor, i.architecture, i.device, i.description].filter(Boolean).join(' / ') || 'WebGPU'
  }

  // ---- resources

  create_buffer(use, bytes) {
    const data = typeof bytes === 'number' ? null : bytes_of(bytes)
    const size = Math.max(4, ((data ? data.byteLength : bytes) + 3) & ~3)
    const buffer = this.device.createBuffer({
      size, usage: (use === 'index' ? GPUBufferUsage.INDEX : GPUBufferUsage.VERTEX) | GPUBufferUsage.COPY_DST, mappedAtCreation: !!data,
    })
    if (data) {
      new Uint8Array(buffer.getMappedRange()).set(data)
      buffer.unmap()
    }
    return { buffer, size, kind: 'buffer' }
  }
  update_buffer(b, data, bytes, offset = 0) {
    let view = bytes_of(data)
    if (bytes !== undefined && bytes !== view.byteLength) view = view.subarray(0, bytes)
    if (view.byteLength & 3) {
      const padded = new Uint8Array((view.byteLength + 3) & ~3)
      padded.set(view)
      view = padded.subarray(0, Math.min(padded.length, b.size - offset))
    }
    this.before_upload()
    this.device.queue.writeBuffer(b.buffer, offset, view)
  }

  create_texture(desc, error) {
    const d = texture_desc(desc)
    const format = FORMATS[d.format]
    if (!format) return say(error, "this format isn't available on WebGPU", SAY)
    let usage = GPUTextureUsage.TEXTURE_BINDING | GPUTextureUsage.COPY_SRC
    if (d.format !== 'depth32f') usage |= GPUTextureUsage.COPY_DST
    // (Any colour texture can be a blit's target, as any GL texture can be a framebuffer's.)
    if (d.format !== 'depth32f' || d.use & use_depth_target || d.use & use_colour_target) usage |= GPUTextureUsage.RENDER_ATTACHMENT
    const layers = Math.max(1, d.layers)
    const texture = this.device.createTexture({ size: [d.width, d.height, layers], format, usage })
    return {
      texture, format: d.format, width: d.width, height: d.height, layers, array: d.array || layers > 1, is_default: false,
      kind: 'texture', views: new Map(),
    }
  }
  update_texture(t, region, data) {
    const r = texture_region(region)
    const w = r.width ? r.width : t.width, h = r.width ? r.height : t.height
    const bytes = bytes_of(data)
    this.before_upload()
    this.device.queue.writeTexture(
      { texture: t.texture, origin: [r.x, r.y, r.layer] }, bytes,
      { bytesPerRow: w * format_bytes(t.format), rowsPerImage: h }, [w, h, 1],
    )
  }

  create_sampler(desc) {
    const d = sampler_desc(desc)
    const wrap = d.wrap === 'repeat' ? 'repeat' : 'clamp-to-edge'
    const sampler = this.device.createSampler({ magFilter: d.filter, minFilter: d.filter, addressModeU: wrap, addressModeV: wrap, addressModeW: wrap })
    // (A twin that doesn't filter, for a texture WebGPU won't filter: rgba32f without float32-filterable, depth.)
    const flat = d.filter === 'linear' ? this.device.createSampler({ addressModeU: wrap, addressModeV: wrap, addressModeW: wrap }) : sampler
    return { sampler, flat, filter: d.filter, kind: 'sampler' }
  }

  create_program(vertex_glsl, fragment_glsl, error) {
    const key = text_key(vertex_glsl) + text_key(fragment_glsl)
    const a = this.ahead_[key]
    if (!a) return say(error, `no WGSL for program ${key}: run native/gpu/web/tools/wgsl-ahead.mjs over it`, SAY)
    const names = new Map()
    a.units.forEach((u, i) => names.set(u.name, i))
    return {
      key, vertex: this.module(a.vertex), fragment: this.module(a.fragment), units: a.units, names, outputs: a.outputs ?? [{ location: 0, kind: 'float' }],
      vertex_units: a.vertex_units, fragment_units: a.fragment_units, kind: 'program',
    }
  }
  embedded_program(vertex_name, fragment_name, error) {
    const vs = gles_shader_text(vertex_name), fs = gles_shader_text(fragment_name)
    if (!vs || !fs) return say(error, 'no live shader ' + (vs ? fragment_name : vertex_name), SAY)
    const why = { message: '' }
    const p = this.create_program(vs, fs, why)
    if (!p) say(error, `${vertex_name} + ${fragment_name}: ${why.message}`, SAY)
    return p
  }

  create_pipeline(desc, error) {
    const d = pipeline_desc(desc)
    if (!d.program) return say(error, 'a pipeline needs a program', SAY)
    const buffers = d.layouts.map((l, slot) => ({
      arrayStride: l.stride, stepMode: l.instanced ? 'instance' : 'vertex',
      attributes: d.attributes.filter((a) => (a.slot ?? 0) === slot).map((a) => ({ shaderLocation: a.location, offset: a.offset ?? 0, format: VERTEX[a.format ?? 'float1'] })),
    }))
    return { program: d.program, desc: d, buffers, variants: new Map(), kind: 'pipeline' }
  }

  destroy(h) {
    if (!h) return
    switch (h.kind) {
      case 'buffer': h.buffer.destroy(); break
      case 'texture':
        if (!h.is_default) h.texture.destroy()
        for (const u of this.units_) if (u && u.texture === h) u.texture = null
        break
      case 'pipeline': if (this.pipeline_ === h) this.pipeline_ = null; break
    }
  }

  // ---- a frame

  begin_frame() {}
  end_frame() {
    if (this.drew_default_ && this.context) {
      this.drew_default_ = false
      this.blit_to(this.default_, this.context.getCurrentTexture().createView(), this.canvas_format_, true, 'nearest')
    }
    this.flush()
  }
  finish() {
    this.flush()
    return this.device.queue.onSubmittedWorkDone()
  }

  begin_pass(pass) {
    const colours = pass.colours ?? []
    const formats = []
    const colourAttachments = colours.map((c) => {
      const t = c.texture
      formats.push(t.format)
      if (t.is_default) this.drew_default_ = true
      const k = c.clear_colour ?? [0, 0, 0, 0]
      return {
        view: this.target_view(t, c.layer ?? 0), loadOp: c.clear ? 'clear' : 'load', storeOp: 'store',
        clearValue: integer(t.format) ? { r: Math.trunc(k[0]), g: Math.trunc(k[1]), b: Math.trunc(k[2]), a: Math.trunc(k[3]) } : { r: k[0], g: k[1], b: k[2], a: k[3] },
      }
    })
    const target = colours.length ? colours[0].texture : pass.depth?.texture
    this.size_ = [target.width, target.height]
    const desc = { colorAttachments: colourAttachments }
    if (pass.depth) {
      desc.depthStencilAttachment = {
        view: this.target_view(pass.depth.texture, 0), depthLoadOp: pass.depth.clear ? 'clear' : 'load',
        depthStoreOp: pass.depth.store === false ? 'discard' : 'store', depthClearValue: pass.depth.clear_depth ?? 1,
      }
    }
    this.pass_ = this.encoder().beginRenderPass(desc)
    this.pass_formats_ = formats.join(',') + '|' + (pass.depth ? 'depth' : '')
    this.pass_colours_ = formats
    this.pass_depth_ = !!pass.depth
    this.pipeline_ = null
    this.bound_ = null
    this.vertex_ = []
    this.index_ = null
    this.group0_ = null
    this.group1_ = null
  }
  end_pass() {
    this.pass_.end()
    this.pass_ = null
    this.pipeline_ = null
  }

  bind_pipeline(p) { this.pipeline_ = p }
  set_uniforms(stage, data, bytes) {
    const index = stage === 'vertex' ? 0 : 1
    let view = bytes_of(data)
    if (bytes !== undefined && bytes !== view.byteLength) view = view.subarray(0, bytes)
    this.last_[index] = view.slice()
    this.at_[index] = this.push(this.last_[index])
  }
  /** By name (true if the program has it), or as bind_texture(stage, slot, texture, sampler). */
  bind_texture(a, b, c, d) {
    const program = this.pipeline_.program
    if (typeof b === 'number') {
      const units = a === 'vertex' ? program.vertex_units : program.fragment_units
      if (b >= 0 && b < units.length) this.units_[units[b]] = { texture: c, sampler: d }
      return
    }
    const unit = program.names.get(a)
    if (unit === undefined) return false
    this.units_[unit] = { texture: b, sampler: c }
    return true
  }
  bind_vertex_buffer(slot, buffer, offset = 0) { this.vertex_[slot] = { buffer, offset } }
  bind_index_buffer(buffer, type = 'u32', offset = 0) { this.index_ = { buffer, format: type === 'u16' ? 'uint16' : 'uint32', offset } }
  set_scissor(x, y, width, height) {
    const [w, h] = this.size_
    const x0 = Math.min(Math.max(0, x), w), y0 = Math.min(Math.max(0, y), h)
    const x1 = Math.min(Math.max(x0, x + width), w), y1 = Math.min(Math.max(y0, y + height), h)
    this.pass_.setScissorRect(x0, y0, x1 - x0, y1 - y0)
  }
  draw(vertices, instances = 1, first_vertex = 0) {
    if (this.prepare()) this.pass_.draw(vertices, instances, first_vertex, 0)
  }
  draw_indexed(indices, instances = 1, first_index = 0) {
    if (this.prepare()) this.pass_.drawIndexed(indices, instances, first_index, 0, 0)
  }

  // ---- outside a pass

  blit(src, dst, flip_vertical = false, filter = 'nearest') {
    if (dst.is_default) this.drew_default_ = true
    this.blit_to(src, this.target_view(dst, 0), FORMATS[dst.format], flip_vertical, filter)
  }
  default_target() { return this.default_ }
  set_default_target_size(width, height) {
    width = Math.max(1, width), height = Math.max(1, height)
    if (this.default_ && this.default_.width === width && this.default_.height === height) return
    if (this.default_) this.default_.texture.destroy()
    const t = this.create_texture({ format: 'rgba8', width, height, use: use_colour_target })
    t.is_default = true
    this.default_ = t
  }

  /** A Promise of R, G, B, A bytes, the picture's top row first, or null. `row0_is_bottom` defaults to bottom_up(). */
  async read_rgba8(t, row0_is_bottom = true) {
    if (t.format !== 'rgba8' || t.is_default) {
      say(null, 'read_rgba8: only an rgba8 texture', SAY)
      return null
    }
    const row = t.width * 4, stride = (row + 255) & ~255
    const buffer = this.device.createBuffer({ size: stride * t.height, usage: GPUBufferUsage.COPY_DST | GPUBufferUsage.MAP_READ })
    this.encoder().copyTextureToBuffer({ texture: t.texture }, { buffer, bytesPerRow: stride, rowsPerImage: t.height }, [t.width, t.height, 1])
    this.flush()
    await buffer.mapAsync(GPUMapMode.READ)
    const raw = new Uint8Array(buffer.getMappedRange())
    const out = new Uint8Array(row * t.height)
    for (let y = 0; y < t.height; y++) out.set(raw.subarray(stride * y, stride * y + row), row * (row0_is_bottom ? t.height - 1 - y : y))
    buffer.unmap()
    buffer.destroy()
    return out
  }

  take_errors() {
    const n = this.errors_
    this.errors_ = 0
    return n
  }

  // ---- private

  module(code) {
    let m = this.modules_.get(code)
    if (!m) this.modules_.set(code, (m = this.device.createShaderModule({ code })))
    return m
  }
  encoder() {
    if (!this.encoder_) this.encoder_ = this.device.createCommandEncoder()
    return this.encoder_
  }
  /** Submits what's recorded, uniforms first, and starts the ring again. */
  flush() {
    if (this.pass_) return
    for (const c of this.chunks_) if (c.used) this.device.queue.writeBuffer(c.buffer, 0, c.staging, 0, (c.used + 3) & ~3)
    if (this.encoder_) this.device.queue.submit([this.encoder_.finish()])
    this.encoder_ = null
    for (const c of this.chunks_) c.used = 0
    this.chunk_ = 0
    this.at_ = [null, null]
  }
  /** writeBuffer and writeTexture run before anything submitted after them: submit what's recorded first, as GL would have run it. */
  before_upload() {
    if (this.encoder_ && !this.pass_) this.flush()
  }
  push(bytes) {
    let c = this.chunks_[this.chunk_]
    let at = c ? (c.used + this.align_ - 1) & ~(this.align_ - 1) : 0
    if (!c || at + bytes.byteLength > CHUNK) {
      if (c) this.chunk_++
      c = this.chunks_[this.chunk_]
      if (!c) {
        c = { buffer: this.device.createBuffer({ size: CHUNK + BIND, usage: GPUBufferUsage.UNIFORM | GPUBufferUsage.COPY_DST }), staging: new Uint8Array(CHUNK + BIND), used: 0 }
        this.chunks_.push(c)
      }
      at = 0
    }
    c.staging.set(bytes, at)
    c.used = at + bytes.byteLength
    return { chunk: this.chunk_, offset: at }
  }
  target_view(t, layer) {
    const key = 't' + layer
    let v = t.views.get(key)
    if (!v) t.views.set(key, (v = t.texture.createView({ dimension: '2d', baseArrayLayer: layer, arrayLayerCount: 1 })))
    return v
  }
  sample_view(t, array) {
    const key = array ? 'array' : '2d'
    let v = t.views.get(key)
    if (!v) t.views.set(key, (v = t.texture.createView(array ? { dimension: '2d-array' } : { dimension: '2d', arrayLayerCount: 1 })))
    return v
  }
  dummy(kind, array) {
    const key = kind + array
    let t = this.dummies_.get(key)
    if (!t) this.dummies_.set(key, (t = this.create_texture({ format: kind === 'uint' ? 'rgba32ui' : kind === 'sint' ? 'rgba16i' : 'rgba8', array })))
    return t
  }
  filterable(format) {
    return format === 'rgba8' || format === 'bgra8' || format === 'r8' || format === 'rgba16f' || (format === 'rgba32f' && this.filterable32_)
  }

  /** The draw's pipeline variant and bind groups: false when it can't draw. */
  prepare() {
    const p = this.pipeline_
    if (!p) return false
    const program = p.program
    // Units: what each reads, and how (a sampler filters only a texture WebGPU filters).
    const reads = []
    let shape = ''
    for (let i = 0; i < program.units.length; i++) {
      const u = program.units[i]
      if (!u.type) continue
      const bound = this.units_[i]
      const texture = bound?.texture ?? this.dummy(u.kind, u.array)
      let sample = u.kind === 'uint' ? 'uint' : u.kind === 'sint' ? 'sint' : 'unfilterable-float'
      let sampler = null
      if (u.sampler !== null) {
        if (sample === 'unfilterable-float' && this.filterable(texture.format)) sample = 'float'
        sampler = bound?.sampler ? (sample === 'float' ? bound.sampler.sampler : bound.sampler.flat) : (sample === 'float' ? this.linear_ : this.nearest_)
      }
      reads.push({ u, texture, sample, sampler })
      shape += sample[0] + (sample === 'float' && sampler !== null ? 'f' : '')
    }
    const key = this.pass_formats_ + '|' + shape
    let v = p.variants.get(key)
    if (!v) p.variants.set(key, (v = this.variant(p, reads)))
    if (!v) return false
    if (this.bound_ !== v) {
      this.pass_.setPipeline(v.pipeline)
      this.bound_ = v
      this.group1_ = null
    }
    // Uniforms: GL keeps a block's last data, so a stage that hasn't set any this submit gets its last block again.
    for (let s = 0; s < 2; s++) if (!this.at_[s]) this.at_[s] = this.push(this.last_[s] ?? new Uint8Array(16))
    const [a, b] = this.at_
    const pair = a.chunk + ',' + b.chunk
    let g0 = this.groups0_.get(pair)
    if (!g0) {
      g0 = this.device.createBindGroup({
        layout: this.layout0_,
        entries: [{ binding: 0, resource: { buffer: this.chunks_[a.chunk].buffer, size: BIND } }, { binding: 1, resource: { buffer: this.chunks_[b.chunk].buffer, size: BIND } }],
      })
      this.groups0_.set(pair, g0)
    }
    this.pass_.setBindGroup(0, g0, [a.offset, b.offset])
    if (v.layout1) {
      const entries = []
      for (const r of reads) {
        entries.push({ binding: r.u.texture, resource: this.sample_view(r.texture, r.u.array) })
        if (r.sampler) entries.push({ binding: r.u.sampler, resource: r.sampler })
      }
      // (Bind groups are cheap next to their lookups by a key of every view; one a draw that changes them.)
      const ids = entries.map((e) => e.resource)
      if (!this.group1_ || this.group1_.ids.length !== ids.length || this.group1_.ids.some((r, i) => r !== ids[i])) {
        this.group1_ = { ids, group: this.device.createBindGroup({ layout: v.layout1, entries }) }
        this.pass_.setBindGroup(1, this.group1_.group)
      }
    }
    for (let slot = 0; slot < p.buffers.length; slot++) {
      const vb = this.vertex_[slot]
      if (vb) this.pass_.setVertexBuffer(slot, vb.buffer.buffer, vb.offset)
    }
    if (this.index_) this.pass_.setIndexBuffer(this.index_.buffer.buffer, this.index_.format, this.index_.offset)
    return true
  }

  variant(p, reads) {
    const d = p.desc, program = p.program
    const entries = []
    for (const r of reads) {
      const visibility = (program.vertex_units.includes(program.units.indexOf(r.u)) ? GPUShaderStage.VERTEX : 0) | (program.fragment_units.includes(program.units.indexOf(r.u)) ? GPUShaderStage.FRAGMENT : 0)
      const dimension = /3d/.test(r.u.type) ? '3d' : r.u.array ? '2d-array' : '2d'
      entries.push({ binding: r.u.texture, visibility, texture: { sampleType: r.sample, viewDimension: dimension } })
      if (r.sampler) entries.push({ binding: r.u.sampler, visibility, sampler: { type: r.sample === 'float' ? 'filtering' : 'non-filtering' } })
    }
    const layout1 = entries.length ? this.device.createBindGroupLayout({ entries }) : null
    const writes = new Map(program.outputs.map((o) => [o.location, o]))
    const targets = this.pass_colours_.map((f, i) => {
      const t = { format: FORMATS[f] }
      if (!writes.has(i)) t.writeMask = 0
      else if (d.blend !== 'none' && !integer(f) && f !== 'rgba32f') {
        const b = BLEND[d.blend]
        t.blend = { color: { srcFactor: b.src, dstFactor: b.dst }, alpha: { srcFactor: b.src, dstFactor: b.dst } }
      }
      return t
    })
    const desc = {
      layout: this.device.createPipelineLayout({ bindGroupLayouts: layout1 ? [this.layout0_, layout1] : [this.layout0_] }),
      vertex: { module: program.vertex, entryPoint: 'main', buffers: p.buffers },
      fragment: { module: program.fragment, entryPoint: 'main', targets },
      primitive: { topology: d.topology === 'triangle_strip' ? 'triangle-strip' : 'triangle-list', frontFace: 'cw', cullMode: d.cull === 'none' ? 'none' : d.cull },
    }
    if (this.pass_depth_) {
      desc.depthStencil = {
        format: 'depth32float', depthWriteEnabled: !!(d.depth_test && d.depth_write), depthCompare: d.depth_test ? COMPARE[d.depth_compare] : 'always',
      }
    }
    return { pipeline: this.device.createRenderPipeline(desc), layout1 }
  }

  blit_to(src, view, format, flip, filter) {
    const can_filter = filter === 'linear' && this.filterable(src.format)
    const key = format + (flip ? 'f' : '') + (can_filter ? 'l' : 'n')
    let pipeline = this.blits_.get(key)
    if (!pipeline) {
      pipeline = this.device.createRenderPipeline({
        layout: this.device.createPipelineLayout({ bindGroupLayouts: [can_filter ? this.blit_layout_ : this.blit_unfilterable_layout_] }),
        vertex: { module: this.blit_module_, entryPoint: 'vs', constants: { flip: flip ? 1 : 0 } },
        fragment: { module: this.blit_module_, entryPoint: can_filter ? 'linear' : 'nearest', targets: [{ format }] },
        primitive: { topology: 'triangle-list' },
      })
      this.blits_.set(key, pipeline)
    }
    const group = this.device.createBindGroup({
      layout: can_filter ? this.blit_layout_ : this.blit_unfilterable_layout_,
      entries: [{ binding: 0, resource: this.sample_view(src, false) }, { binding: 1, resource: can_filter ? this.linear_ : this.nearest_ }],
    })
    const pass = this.encoder().beginRenderPass({ colorAttachments: [{ view, loadOp: 'load', storeOp: 'store' }] })
    pass.setPipeline(pipeline)
    pass.setBindGroup(0, group)
    pass.draw(3)
    pass.end()
  }
}

/** The same Gfx on WebGPU, for a canvas (null: no default target on screen). `ahead`: the WGSL table, ahead_wgsl.js's `ahead`. */
export async function make_webgpu_gfx(canvas, { ahead, error, power = 'high-performance' } = {}) {
  if (typeof navigator === 'undefined' || !navigator.gpu) return say(error, 'no WebGPU', SAY)
  const adapter = await navigator.gpu.requestAdapter({ powerPreference: power })
  if (!adapter) return say(error, 'no WebGPU adapter', SAY)
  const features = ['float32-filterable'].filter((f) => adapter.features.has(f))
  // (MeshPass's G-buffer is rgba8 + rgba32ui + rgba16i + rgba8, 40 bytes a pixel: past WebGPU's default 32, inside what desktops have.)
  const limits = { maxColorAttachmentBytesPerSample: adapter.limits.maxColorAttachmentBytesPerSample, maxTextureDimension2D: adapter.limits.maxTextureDimension2D }
  if (limits.maxColorAttachmentBytesPerSample < 40) return say(error, `this adapter draws ${limits.maxColorAttachmentBytesPerSample} bytes a pixel; MeshPass's G-buffer needs 40`, SAY)
  const device = await adapter.requestDevice({ requiredFeatures: features, requiredLimits: limits })
  let context = null, format = 'bgra8unorm'
  if (canvas) {
    context = canvas.getContext('webgpu')
    if (!context) return say(error, 'no WebGPU canvas context', SAY)
    format = navigator.gpu.getPreferredCanvasFormat()
    context.configure({ device, format, alphaMode: 'opaque' })
  }
  return new GfxWebGPU(device, context, format, ahead, adapter.info)
}
