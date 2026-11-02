// Ports native/gpu/src/gfx_gl.cpp (keel::gpu::Gfx on GL) onto a WebGL2 context, call for call: the emscripten build of that file is
// what this replaces. WebGL's own coordinates: a texture's row 0 is the picture's bottom row and clip z is -w..w; nothing flips.
//   const gfx = make_webgl2_gfx(canvas)    // or a WebGL2RenderingContext
// Differences from C++: read_rgba8 and finish return Promises (gfx.js). capture_programs(true) records every create_program text, for
// tools/wgsl-ahead.mjs; captured() returns them as [{ vertex, fragment }].

import { bytes_of, declared_samplers, say, texture_desc, sampler_desc, pipeline_desc, texture_region } from './gfx.js'
import { gles_shader_text } from './gles_text.js'

const SAY = 'gl'

function texel_format(gl, f) {
  switch (f) {
    case 'rgba8': return { internal: gl.RGBA8, format: gl.RGBA, type: gl.UNSIGNED_BYTE, view: Uint8Array }
    case 'r8': return { internal: gl.R8, format: gl.RED, type: gl.UNSIGNED_BYTE, view: Uint8Array }
    case 'rgba16i': return { internal: gl.RGBA16I, format: gl.RGBA_INTEGER, type: gl.SHORT, view: Int16Array }
    case 'rgba32ui': return { internal: gl.RGBA32UI, format: gl.RGBA_INTEGER, type: gl.UNSIGNED_INT, view: Uint32Array }
    case 'rgba16f': return { internal: gl.RGBA16F, format: gl.RGBA, type: gl.HALF_FLOAT, view: Uint16Array }
    case 'rgba32f': return { internal: gl.RGBA32F, format: gl.RGBA, type: gl.FLOAT, view: Float32Array }
    case 'depth32f': return { internal: gl.DEPTH_COMPONENT32F, format: gl.DEPTH_COMPONENT, type: gl.FLOAT, view: Float32Array }
    default: return null
  }
}
function gl_compare(gl, c) {
  switch (c) {
    case 'less': return gl.LESS
    case 'less_equal': return gl.LEQUAL
    case 'equal': return gl.EQUAL
    case 'greater': return gl.GREATER
    case 'greater_equal': return gl.GEQUAL
    default: return gl.ALWAYS
  }
}
/** The data as the typed array a texel type wants, over the same bytes. */
function typed(data, View) {
  if (data === null || data === undefined) return null
  if (data instanceof View) return data
  const b = bytes_of(data)
  if (b.byteOffset % View.BYTES_PER_ELEMENT === 0) return new View(b.buffer, b.byteOffset, b.byteLength / View.BYTES_PER_ELEMENT)
  return new View(b.slice().buffer)
}

class GfxWebGL2 {
  constructor(gl) {
    this.gl = gl
    this.fbo_ = gl.createFramebuffer()
    this.read_fbo_ = gl.createFramebuffer()
    this.draw_fbo_ = gl.createFramebuffer()
    this.ubos_ = [gl.createBuffer(), gl.createBuffer()]
    gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1)
    gl.pixelStorei(gl.PACK_ALIGNMENT, 1)
    gl.frontFace(gl.CCW)
    this.default_ = { id: null, target: gl.TEXTURE_2D, format: 'rgba8', width: gl.canvas.width, height: gl.canvas.height, is_default: true }
    this.vaos_ = new Map()  // pipeline -> Map(buffer -> Map(offset -> vao))
    this.index_buffer_ = null
    this.attached_colours_ = 0
    this.pipeline_ = null
    this.index_type_ = gl.UNSIGNED_INT
    this.index_size_ = 4
    this.index_offset_ = 0
    this.capture_ = null
  }

  backend() { return 'gl' }
  bottom_up() { return true }
  renderer() {
    const gl = this.gl
    const ext = gl.getExtension('WEBGL_debug_renderer_info')
    return (ext ? gl.getParameter(ext.UNMASKED_RENDERER_WEBGL) : gl.getParameter(gl.RENDERER)) + ' / ' + gl.getParameter(gl.VERSION) + (ext ? '' : ' (masked)')
  }

  // ---- resources

  create_buffer(use, bytes) {
    const gl = this.gl
    const b = { id: gl.createBuffer(), target: use === 'index' ? gl.ELEMENT_ARRAY_BUFFER : gl.ARRAY_BUFFER, kind: 'buffer' }
    this.bind_for_update(b)
    gl.bufferData(b.target, bytes, gl.STATIC_DRAW)
    return b
  }
  update_buffer(b, data, bytes, offset = 0) {
    const gl = this.gl
    this.bind_for_update(b)
    const view = bytes_of(data)
    gl.bufferSubData(b.target, offset, view, 0, bytes ?? view.byteLength)
  }

  create_texture(desc, error) {
    const gl = this.gl
    const d = texture_desc(desc)
    const f = texel_format(gl, d.format)
    if (!f) return say(error, "this format isn't available on GL", SAY)
    const t = { id: gl.createTexture(), target: d.array || d.layers > 1 ? gl.TEXTURE_2D_ARRAY : gl.TEXTURE_2D, format: d.format, width: d.width, height: d.height, is_default: false, kind: 'texture' }
    gl.bindTexture(t.target, t.id)
    if (t.target === gl.TEXTURE_2D) gl.texImage2D(t.target, 0, f.internal, d.width, d.height, 0, f.format, f.type, null)
    else gl.texImage3D(t.target, 0, f.internal, d.width, d.height, d.layers, 0, f.format, f.type, null)
    gl.texParameteri(t.target, gl.TEXTURE_MAX_LEVEL, 0)
    gl.texParameteri(t.target, gl.TEXTURE_MIN_FILTER, gl.NEAREST)
    gl.texParameteri(t.target, gl.TEXTURE_MAG_FILTER, gl.NEAREST)
    gl.bindTexture(t.target, null)
    return t
  }
  update_texture(t, region, data) {
    const gl = this.gl
    const r = texture_region(region)
    const f = texel_format(gl, t.format)
    const w = r.width ? r.width : t.width, h = r.width ? r.height : t.height
    gl.bindTexture(t.target, t.id)
    const px = typed(data, f.view)
    if (t.target === gl.TEXTURE_2D) gl.texSubImage2D(t.target, 0, r.x, r.y, w, h, f.format, f.type, px)
    else gl.texSubImage3D(t.target, 0, r.x, r.y, r.layer, w, h, 1, f.format, f.type, px)
    gl.bindTexture(t.target, null)
  }

  create_sampler(desc) {
    const gl = this.gl
    const d = sampler_desc(desc)
    const s = { id: gl.createSampler(), kind: 'sampler' }
    const filter = d.filter === 'linear' ? gl.LINEAR : gl.NEAREST, wrap = d.wrap === 'repeat' ? gl.REPEAT : gl.CLAMP_TO_EDGE
    gl.samplerParameteri(s.id, gl.TEXTURE_MIN_FILTER, filter)
    gl.samplerParameteri(s.id, gl.TEXTURE_MAG_FILTER, filter)
    for (const axis of [gl.TEXTURE_WRAP_S, gl.TEXTURE_WRAP_T, gl.TEXTURE_WRAP_R]) gl.samplerParameteri(s.id, axis, wrap)
    return s
  }

  /** Records each program's text from now on (true), or stops (false). */
  capture_programs(on = true) { this.capture_ = on ? (this.capture_ ?? []) : null }
  captured() { return this.capture_ ?? [] }

  create_program(vertex_glsl, fragment_glsl, error) {
    const gl = this.gl
    if (this.capture_ && !this.capture_.some((p) => p.vertex === vertex_glsl && p.fragment === fragment_glsl)) this.capture_.push({ vertex: vertex_glsl, fragment: fragment_glsl })
    const vs = this.compile(gl.VERTEX_SHADER, vertex_glsl, error)
    const fs = vs ? this.compile(gl.FRAGMENT_SHADER, fragment_glsl, error) : null
    if (!fs) {
      if (vs) gl.deleteShader(vs)
      return null
    }
    const id = gl.createProgram()
    gl.attachShader(id, vs)
    gl.attachShader(id, fs)
    gl.linkProgram(id)
    gl.deleteShader(vs)
    gl.deleteShader(fs)
    if (!gl.getProgramParameter(id, gl.LINK_STATUS)) {
      const log = gl.getProgramInfoLog(id)
      gl.deleteProgram(id)
      return say(error, 'link: ' + log, SAY)
    }
    const p = { id, vertex_units: [], fragment_units: [], names: new Map(), kind: 'program' }
    gl.useProgram(id)
    const units = (text, slots) => {
      for (const name of declared_samplers(text)) {
        let unit = p.names.get(name)
        if (unit === undefined) {
          unit = p.names.size
          p.names.set(name, unit)
          const location = gl.getUniformLocation(id, name)
          if (location !== null) gl.uniform1i(location, unit)
        }
        slots.push(unit)
      }
    }
    units(vertex_glsl, p.vertex_units)
    units(fragment_glsl, p.fragment_units)
    gl.useProgram(this.pipeline_ ? this.pipeline_.program.id : null)
    for (let binding = 0; binding < 2; binding++) {
      const block = gl.getUniformBlockIndex(id, binding ? 'KeelFragment' : 'KeelVertex')
      if (block !== gl.INVALID_INDEX) gl.uniformBlockBinding(id, block, binding)
    }
    return p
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
    return { program: d.program, vao: this.gl.createVertexArray(), desc: d, kind: 'pipeline' }
  }

  destroy(h) {
    if (!h) return
    const gl = this.gl
    switch (h.kind) {
      case 'buffer':
        for (const byBuffer of this.vaos_.values()) {
          const byOffset = byBuffer.get(h)
          if (byOffset) for (const vao of byOffset.values()) gl.deleteVertexArray(vao)
          byBuffer.delete(h)
        }
        if (this.index_buffer_ === h) this.index_buffer_ = null
        gl.deleteBuffer(h.id)
        break
      case 'texture':
        if (!h.is_default) gl.deleteTexture(h.id)
        break
      case 'sampler': gl.deleteSampler(h.id); break
      case 'program': gl.deleteProgram(h.id); break
      case 'pipeline': {
        if (this.pipeline_ === h) this.pipeline_ = null
        const byBuffer = this.vaos_.get(h)
        if (byBuffer) for (const byOffset of byBuffer.values()) for (const vao of byOffset.values()) gl.deleteVertexArray(vao)
        this.vaos_.delete(h)
        gl.deleteVertexArray(h.vao)
        break
      }
    }
  }

  // ---- a frame

  begin_frame() {}
  end_frame() { this.gl.flush() }
  finish() {
    // Chrome treats gl.finish() as a flush, and a fence can't be waited on inside one task, so a one-pixel read of the canvas is what
    // makes the CPU wait for the GPU here. The canvas is drawn last in a frame (a blit to default_target), so it waits for all of it.
    const gl = this.gl
    gl.finish()
    const was = gl.getParameter(gl.READ_FRAMEBUFFER_BINDING)
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null)
    gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, this.finish_pixel_ ??= new Uint8Array(4))
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, was)
    return Promise.resolve()
  }

  begin_pass(pass) {
    const gl = this.gl
    const colours = pass.colours ?? []
    let width = 0, height = 0
    const to_default = colours.length > 0 && colours[0].texture.is_default
    gl.bindFramebuffer(gl.FRAMEBUFFER, to_default ? null : this.fbo_)
    if (!to_default) {
      const buffers = []
      const count = Math.min(8, colours.length)
      for (let i = 0; i < count; i++) {
        const c = colours[i]
        const t = c.texture
        this.attach(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0 + i, t, c.layer ?? 0)
        buffers.push(gl.COLOR_ATTACHMENT0 + i)
        width = t.width, height = t.height
      }
      for (let i = count; i < this.attached_colours_; i++) gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0 + i, gl.TEXTURE_2D, null, 0)
      this.attached_colours_ = count
      if (count) {
        gl.drawBuffers(buffers)
      } else {
        gl.drawBuffers([gl.NONE])
        gl.readBuffer(gl.NONE)
      }
      if (pass.depth) {
        const t = pass.depth.texture
        gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, t.id, 0)
        width = t.width, height = t.height
      } else {
        gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.DEPTH_ATTACHMENT, gl.TEXTURE_2D, null, 0)
      }
      const status = gl.checkFramebufferStatus(gl.FRAMEBUFFER)
      if (status !== gl.FRAMEBUFFER_COMPLETE) console.error(`keel gfx (gl): framebuffer incomplete: 0x${status.toString(16)}`)
    } else {
      width = this.default_.width, height = this.default_.height
    }
    gl.viewport(0, 0, width, height)
    gl.disable(gl.SCISSOR_TEST)
    for (let i = 0; i < colours.length; i++) {
      const c = colours[i]
      if (c.clear) this.clear_colour(i, c.texture, c.clear_colour ?? [0, 0, 0, 0])
    }
    if (pass.depth && pass.depth.clear) {
      gl.depthMask(true)
      gl.clearBufferfv(gl.DEPTH, 0, [pass.depth.clear_depth ?? 1])
    }
    this.pipeline_ = null
  }
  end_pass() {
    const gl = this.gl
    gl.disable(gl.SCISSOR_TEST)
    gl.bindFramebuffer(gl.FRAMEBUFFER, null)
    gl.bindVertexArray(null)
    this.pipeline_ = null
  }

  bind_pipeline(p) {
    const gl = this.gl
    this.pipeline_ = p
    const d = p.desc
    gl.useProgram(p.program.id)
    gl.bindVertexArray(p.vao)
    if (d.depth_test) gl.enable(gl.DEPTH_TEST)
    else gl.disable(gl.DEPTH_TEST)
    gl.depthFunc(gl_compare(gl, d.depth_compare))
    gl.depthMask(!!d.depth_write)
    if (d.cull === 'none') {
      gl.disable(gl.CULL_FACE)
    } else {
      gl.enable(gl.CULL_FACE)
      gl.cullFace(d.cull === 'back' ? gl.BACK : gl.FRONT)
    }
    if (d.blend === 'none') {
      gl.disable(gl.BLEND)
    } else {
      gl.enable(gl.BLEND)
      gl.blendFunc(d.blend === 'alpha' ? gl.SRC_ALPHA : gl.ONE, d.blend === 'additive' ? gl.ONE : gl.ONE_MINUS_SRC_ALPHA)
    }
  }
  set_uniforms(stage, data, bytes) {
    // (Fresh storage a block, by stage: see gfx_gl.cpp. A ring of offsets stalled the driver.)
    const gl = this.gl
    const index = stage === 'vertex' ? 0 : 1
    const view = bytes_of(data)
    const n = bytes ?? view.byteLength
    gl.bindBuffer(gl.UNIFORM_BUFFER, this.ubos_[index])
    gl.bufferData(gl.UNIFORM_BUFFER, n === view.byteLength ? view : view.subarray(0, n), gl.STREAM_DRAW)
    gl.bindBufferRange(gl.UNIFORM_BUFFER, index, this.ubos_[index], 0, n)
  }
  /** By name (true if the program has it), or as bind_texture(stage, slot, texture, sampler). */
  bind_texture(a, b, c, d) {
    if (typeof b === 'number') {
      const units = a === 'vertex' ? this.pipeline_.program.vertex_units : this.pipeline_.program.fragment_units
      if (b >= 0 && b < units.length) this.bind_unit(units[b], c, d)
      return
    }
    const unit = this.pipeline_.program.names.get(a)
    if (unit === undefined) return false
    this.bind_unit(unit, b, c)
    return true
  }
  bind_vertex_buffer(slot, buffer, offset = 0) {
    const gl = this.gl
    const d = this.pipeline_.desc
    // (One slot, the common case: a vertex array per buffer, so a scene of many meshes doesn't respecify attributes a draw.)
    if (d.layouts.length === 1) {
      let byBuffer = this.vaos_.get(this.pipeline_)
      if (!byBuffer) this.vaos_.set(this.pipeline_, (byBuffer = new Map()))
      let byOffset = byBuffer.get(buffer)
      if (!byOffset) byBuffer.set(buffer, (byOffset = new Map()))
      const found = byOffset.get(offset)
      if (found) {
        gl.bindVertexArray(found)
        gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.index_buffer_ ? this.index_buffer_.id : null)
        return
      }
      const vao = gl.createVertexArray()
      gl.bindVertexArray(vao)
      gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, this.index_buffer_ ? this.index_buffer_.id : null)
      byOffset.set(offset, vao)
    }
    gl.bindBuffer(gl.ARRAY_BUFFER, buffer.id)
    const layout = d.layouts[slot]
    for (const a of d.attributes) {
      if ((a.slot ?? 0) !== slot) continue
      const at = offset + (a.offset ?? 0)
      gl.enableVertexAttribArray(a.location)
      switch (a.format) {
        case 'float1': case 'float2': case 'float3': case 'float4':
          gl.vertexAttribPointer(a.location, Number(a.format[5]), gl.FLOAT, false, layout.stride, at)
          break
        case 'int1': case 'int2': case 'int3': case 'int4':
          gl.vertexAttribIPointer(a.location, Number(a.format[3]), gl.INT, layout.stride, at)
          break
        default:
          gl.vertexAttribPointer(a.location, 4, gl.UNSIGNED_BYTE, true, layout.stride, at)
      }
      gl.vertexAttribDivisor(a.location, layout.instanced ? 1 : 0)
    }
  }
  bind_index_buffer(buffer, type = 'u32', offset = 0) {
    const gl = this.gl
    this.index_buffer_ = buffer
    gl.bindBuffer(gl.ELEMENT_ARRAY_BUFFER, buffer.id)
    this.index_type_ = type === 'u16' ? gl.UNSIGNED_SHORT : gl.UNSIGNED_INT
    this.index_size_ = type === 'u16' ? 2 : 4
    this.index_offset_ = offset
  }
  set_scissor(x, y, width, height) {
    const gl = this.gl
    gl.enable(gl.SCISSOR_TEST)
    gl.scissor(x, y, width, height)
  }
  draw(vertices, instances = 1, first_vertex = 0) { this.gl.drawArraysInstanced(this.mode(), first_vertex, vertices, instances) }
  draw_indexed(indices, instances = 1, first_index = 0) {
    this.gl.drawElementsInstanced(this.mode(), indices, this.index_type_, this.index_offset_ + first_index * this.index_size_, instances)
  }

  // ---- outside a pass

  blit(src, dst, flip_vertical = false, filter = 'nearest') {
    const gl = this.gl
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, this.read_fbo_)
    this.attach(gl.READ_FRAMEBUFFER, gl.COLOR_ATTACHMENT0, src, 0)
    gl.readBuffer(gl.COLOR_ATTACHMENT0)
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, dst.is_default ? null : this.draw_fbo_)
    if (!dst.is_default) this.attach(gl.DRAW_FRAMEBUFFER, gl.COLOR_ATTACHMENT0, dst, 0)
    gl.blitFramebuffer(0, 0, src.width, src.height, 0, flip_vertical ? dst.height : 0, dst.width, flip_vertical ? 0 : dst.height, gl.COLOR_BUFFER_BIT, filter === 'linear' ? gl.LINEAR : gl.NEAREST)
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null)
    gl.bindFramebuffer(gl.DRAW_FRAMEBUFFER, null)
  }
  default_target() { return this.default_ }
  set_default_target_size(width, height) { this.default_.width = width, this.default_.height = height }

  /** A Promise of R, G, B, A bytes, the picture's top row first, or null. `row0_is_bottom` defaults to bottom_up(). */
  read_rgba8(t, row0_is_bottom = true) {
    const gl = this.gl
    if (t.format !== 'rgba8' || t.is_default) {
      say(null, 'read_rgba8: only an rgba8 texture', SAY)
      return Promise.resolve(null)
    }
    const row = t.width * 4
    const raw = new Uint8Array(row * t.height)
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, this.read_fbo_)
    this.attach(gl.READ_FRAMEBUFFER, gl.COLOR_ATTACHMENT0, t, 0)
    gl.readBuffer(gl.COLOR_ATTACHMENT0)
    gl.readPixels(0, 0, t.width, t.height, gl.RGBA, gl.UNSIGNED_BYTE, raw)
    gl.bindFramebuffer(gl.READ_FRAMEBUFFER, null)
    const out = new Uint8Array(raw.length)
    for (let y = 0; y < t.height; y++) out.set(raw.subarray(row * y, row * (y + 1)), row * (row0_is_bottom ? t.height - 1 - y : y))
    return Promise.resolve(out)
  }

  take_errors() {
    let count = 0
    for (let e = this.gl.getError(); e !== this.gl.NO_ERROR && count < 64; e = this.gl.getError()) if (count++ < 4) console.error(`keel gfx (gl): error 0x${e.toString(16)}`)
    return count
  }

  // ---- private

  bind_for_update(b) {
    // (An index buffer binds into the vertex array that's bound: none, here, so a pipeline's isn't disturbed.)
    if (b.target === this.gl.ELEMENT_ARRAY_BUFFER) this.gl.bindVertexArray(null), (this.pipeline_ = null)
    this.gl.bindBuffer(b.target, b.id)
  }
  attach(target, point, t, layer) {
    const gl = this.gl
    if (t.target === gl.TEXTURE_2D_ARRAY) gl.framebufferTextureLayer(target, point, t.id, 0, layer)
    else gl.framebufferTexture2D(target, point, gl.TEXTURE_2D, t.id, 0)
  }
  clear_colour(index, t, c) {
    const gl = this.gl
    if (t.format === 'rgba16i') gl.clearBufferiv(gl.COLOR, index, Int32Array.from(c, (v) => Math.trunc(v)))
    else if (t.format === 'rgba32ui') gl.clearBufferuiv(gl.COLOR, index, Uint32Array.from(c, (v) => Math.trunc(v)))
    else gl.clearBufferfv(gl.COLOR, index, Float32Array.from(c))
  }
  compile(stage, text, error) {
    const gl = this.gl
    const shader = gl.createShader(stage)
    gl.shaderSource(shader, text)
    gl.compileShader(shader)
    if (gl.getShaderParameter(shader, gl.COMPILE_STATUS)) return shader
    const log = gl.getShaderInfoLog(shader)
    gl.deleteShader(shader)
    return say(error, (stage === gl.VERTEX_SHADER ? 'vertex' : 'fragment') + ' shader: ' + log, SAY)
  }
  bind_unit(unit, t, s) {
    const gl = this.gl
    gl.activeTexture(gl.TEXTURE0 + unit)
    gl.bindTexture(t.target, t.id)
    gl.bindSampler(unit, s.id)
  }
  mode() { return this.pipeline_.desc.topology === 'triangle_strip' ? this.gl.TRIANGLE_STRIP : this.gl.TRIANGLES }
}

/** keel::gpu::make_gl_gfx for a page: a canvas (a WebGL2 context is made with no antialias, depth or alpha, as the WASM page makes it) or a context. */
export function make_webgl2_gfx(gl_or_canvas, error) {
  let gl = gl_or_canvas
  if (typeof HTMLCanvasElement !== 'undefined' && gl_or_canvas instanceof HTMLCanvasElement || (typeof OffscreenCanvas !== 'undefined' && gl_or_canvas instanceof OffscreenCanvas)) {
    gl = gl_or_canvas.getContext('webgl2', { antialias: false, depth: false, alpha: false, stencil: false, premultipliedAlpha: false, preserveDrawingBuffer: false, powerPreference: 'high-performance' })
  }
  if (!gl) return say(error, 'no WebGL2 context', SAY)
  // (Float targets: rgba16f and rgba32f colour attachments, and depth32f is core.)
  gl.getExtension('EXT_color_buffer_float')
  return new GfxWebGL2(gl)
}

/** gl_shader_text: a keelmesh_* shader's GLSL ES text as this backend compiles it. */
export function gl_shader_text(_gfx, name) { return gles_shader_text(name) }
export function gl_take_errors(gfx) { return gfx.take_errors() }
