R"KIT(// --- The UI kit (M18): ui_kit.hpp's painter, line for line, so a kit's pieces paint the same bytes here as in C++. The
  // kit itself is made by molten (the same C++) and handed in as whole numbers: kit_use(ints, digest). ---
  const KIT = { NONE: 0, OUTLINE: 1, BORDER: 2, BORDER_LIGHT: 3, BORDER_DARK: 4, BEVEL_LIGHT: 5, BEVEL_DARK: 6, INNER: 7, FILL: 8, GLOW: 9, SHADOW: 10, RIVET_LIGHT: 11, RIVET_MID: 12, RIVET_DARK: 13 }
  const C_FLAT = 0, C_BEVEL = 1, C_INSET = 2, C_NOTCHED = 3, C_RIVETS = 4, C_GLOW = 5, C_ROUND = 6
  const F_SOLID = 0, F_DITHER = 1, F_GRADIENT = 2, F_SCAN = 3
  const P = { PANEL: 0, DIALOG: 1, BUTTON: 2, BUTTON_FOCUS: 3, BUTTON_OFF: 4, SLOT: 5, SLOT_FOCUS: 6, BAR_TRACK: 7, BAR_FILL: 8, BAR_LOW: 9, TOOLTIP: 10, ALERT: 11, KNOB: 12, DIVIDER: 13 }
  const K_PANEL = 0, K_BUTTON = 1, K_INSET = 2, K_TOOLTIP = 3, K_HEADER = 6
  const S_NORMAL = 0, S_PRESS = 2, S_DISABLED = 3, S_ACTIVE = 4, S_PRIMARY = 5, S_HOVER = 1
  const PIECE_KIND = [K_PANEL, K_PANEL, K_BUTTON, K_BUTTON, K_BUTTON, K_INSET, K_INSET, K_INSET, K_HEADER, K_HEADER, K_TOOLTIP, K_TOOLTIP, K_BUTTON, K_HEADER]
  const PIECE_STATE = [S_NORMAL, S_NORMAL, S_NORMAL, S_ACTIVE, S_DISABLED, S_NORMAL, S_ACTIVE, S_NORMAL, S_NORMAL, S_NORMAL, S_NORMAL, S_NORMAL, S_PRIMARY, S_NORMAL]
  const BAYER = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]
  const shape_key = (s) => [s.corner, s.radius, s.border, s.bevel, s.inner ? 1 : 0, s.glow, s.shadow, s.rivets, s.sunk ? 1 : 0].join(',')

  function frame_template(shape) {
    const margin = Math.max(shape.glow, shape.shadow)
    const band = shape.border + shape.bevel + (shape.inner ? 1 : 0)
    const corner_r = shape.corner === C_ROUND || shape.corner === C_GLOW || shape.corner === C_NOTCHED ? shape.radius : 1
    const k = margin + Math.max(Math.max(band + 1, corner_r + 1), shape.rivets ? shape.border + 3 : 0)
    const size = 2 * k + 1, m = margin, R = size - 2 * m
    const inside = (rx, ry) => {
      if (rx < 0 || ry < 0 || rx >= R || ry >= R) return false
      const cx = Math.min(rx, R - 1 - rx), cy = Math.min(ry, R - 1 - ry)
      switch (shape.corner) {
        case C_NOTCHED: return cx + cy >= shape.radius
        case C_ROUND: case C_GLOW: {
          const r = shape.radius
          if (cx >= r || cy >= r) return true
          const ex = 2 * (r - cx) - 1, ey = 2 * (r - cy) - 1
          return ex * ex + ey * ey <= 4 * r * r + 1
        }
        case C_BEVEL: case C_RIVETS: return !(cx === 0 && cy === 0)
        default: return true
      }
    }
    const N = size * size
    const inn = new Uint8Array(N)
    for (let ty = 0; ty < size; ty += 1) for (let tx = 0; tx < size; tx += 1) inn[ty * size + tx] = inside(tx - m, ty - m) ? 1 : 0
    const depth = new Int32Array(N).fill(-1), out = new Int32Array(N).fill(-1)
    let frontier = []
    for (let i = 0; i < N; i += 1) {
      const x = i % size, y = Math.trunc(i / size)
      if (!inn[i]) continue
      if (x === 0 || y === 0 || x === size - 1 || y === size - 1 || !inn[i - 1] || !inn[i + 1] || !inn[i - size] || !inn[i + size]) depth[i] = 0, frontier.push(i)
    }
    for (let d = 1; frontier.length; d += 1) {
      const next = []
      for (const i of frontier) for (const j of [i - 1, i + 1, i - size, i + size]) {
        if (j < 0 || j >= N || !inn[j] || depth[j] >= 0) continue
        if (Math.abs((j % size) - (i % size)) > 1) continue
        depth[j] = d, next.push(j)
      }
      frontier = next
    }
    frontier = []
    for (let i = 0; i < N; i += 1) if (inn[i]) frontier.push(i)
    for (let d = 1; d <= m && frontier.length; d += 1) {
      const next = []
      for (const i of frontier) for (const j of [i - 1, i + 1, i - size, i + size]) {
        if (j < 0 || j >= N || inn[j] || out[j] >= 0) continue
        if (Math.abs((j % size) - (i % size)) > 1) continue
        out[j] = d, next.push(j)
      }
      frontier = next
    }
    const roles = new Uint8Array(N)
    for (let ty = 0; ty < size; ty += 1) for (let tx = 0; tx < size; tx += 1) {
      const i = ty * size + tx, rx = tx - m, ry = ty - m
      if (!inn[i]) {
        let role = KIT.NONE
        for (let s = 1; s <= shape.shadow; s += 1) {
          const sx = tx - s, sy = ty - s
          if (sx >= 0 && sy >= 0 && inn[sy * size + sx] && (s === 1 || ((tx + ty) & 1) === 0)) { role = KIT.SHADOW; break }
        }
        const o = out[i]
        if (role === KIT.NONE && shape.glow && o >= 1 && o <= shape.glow && (o === 1 || ((tx + ty) & 1) === 0)) role = KIT.GLOW
        roles[i] = role
        continue
      }
      const d = depth[i]
      const dl = rx, dt = ry, dr = R - 1 - rx, db = R - 1 - ry
      const light_side = Math.min(dt, dl) < Math.min(db, dr) || (Math.min(dt, dl) === Math.min(db, dr) && (dt < db ? dt <= dr : dl < db))
      const lit = shape.sunk ? !light_side : light_side
      let role
      if (d === 0) role = KIT.OUTLINE
      else if (d < shape.border) role = shape.corner === C_BEVEL ? (lit ? KIT.BORDER_LIGHT : KIT.BORDER_DARK) : KIT.BORDER
      else if (d < shape.border + shape.bevel) role = lit ? KIT.BEVEL_LIGHT : KIT.BEVEL_DARK
      else if (shape.inner && d === shape.border + shape.bevel) role = KIT.INNER
      else role = KIT.FILL
      roles[i] = role
    }
    if (shape.rivets) {
      const at = m + shape.border + 1, far = size - 1 - at - 1
      for (const [cx, cy] of [[at, at], [far, at], [at, far], [far, far]]) {
        roles[cy * size + cx] = KIT.RIVET_LIGHT, roles[cy * size + cx + 1] = KIT.RIVET_MID
        roles[(cy + 1) * size + cx] = KIT.RIVET_MID, roles[(cy + 1) * size + cx + 1] = KIT.RIVET_DARK
      }
    }
    return { shape, margin, k, size, band, roles }
  }

  function frame_shape(f, kind, state) {
    const square = f.corner === C_FLAT || f.corner === C_BEVEL || f.corner === C_INSET || f.corner === C_RIVETS
    const base = { ...f, sunk: f.corner === C_INSET }
    switch (kind) {
      case K_HEADER: return { ...base, shadow: 0, glow: 0, rivets: 0, inner: false, border: Math.max(1, f.border - 1) }
      case K_BUTTON: {
        const press = state === S_PRESS
        return { ...base, border: Math.max(1, Math.min(2, f.border)), bevel: 1, inner: false, rivets: 0, glow: state === S_HOVER || state === S_ACTIVE ? Math.min(1, f.glow) : 0, shadow: press ? 0 : Math.min(1, f.shadow), radius: Math.min(f.radius, 3), sunk: press !== (f.corner === C_INSET) }
      }
      case K_INSET: return { ...base, corner: square ? C_FLAT : f.corner, border: 1, bevel: 1, inner: false, glow: 0, shadow: 0, rivets: 0, radius: Math.min(f.radius, 2), sunk: true }
      case K_TOOLTIP: return { ...base, border: Math.min(2, f.border), bevel: Math.min(1, f.bevel), rivets: 0, glow: Math.min(1, f.glow), shadow: 1, inner: false }
      default: return base
    }
  }

  const argb = (c) => (c > 0xffffff ? c : c + 0xff000000)
  const opaque = (c) => (argb(c) | 0xff000000) >>> 0
  function mix(a, b, t) {
    let out = (a & 0xff000000) >>> 0
    for (let s = 0; s <= 16; s += 8) {
      const x = (a >>> s) & 255, y = (b >>> s) & 255
      out = (out | (((x * (256 - t) + y * t + 128) >> 8) << s)) >>> 0
    }
    return out
  }
  const BLACK = 0xff000000, WHITE = 0xffffffff
  const light_tone = (c) => ((((c >>> 16) & 255) * 2 + ((c >>> 8) & 255) * 5 + (c & 255)) >> 3) > 128
  const ramp4 = (c) => [mix(c, BLACK, 144), mix(c, BLACK, 72), c, mix(c, WHITE, 96)]
  function ramps_of(t, family) {
    const surface = opaque(t[K.SURFACE]), raised = opaque(t[K.RAISED]), ink = opaque(t[K.INK])
    const s = [mix(surface, BLACK, 160), mix(surface, BLACK, 72), surface, raised, mix(raised, ink, 64), mix(raised, ink, 128)]
    const a = ramp4(opaque(t[K.ACCENT]))
    return { s, a, good: ramp4(opaque(t[K.GOOD])), bad: ramp4(opaque(t[K.BAD])), ink: ramp4(ink), outline: family === 1 ? a[0] : s[0], shade: argb(t[K.SHADE]), light: light_tone(surface) }
  }
  function colours_of(p, fill, level, piece) {
    const s = p.s, a = p.a, r = new Array(14).fill(0)
    r[KIT.OUTLINE] = p.outline, r[KIT.BORDER] = s[1], r[KIT.BORDER_LIGHT] = s[4], r[KIT.BORDER_DARK] = s[1], r[KIT.BEVEL_LIGHT] = s[3], r[KIT.BEVEL_DARK] = s[1], r[KIT.INNER] = s[0]
    r[KIT.FILL] = s[2], r[KIT.GLOW] = a[2], r[KIT.SHADOW] = p.shade, r[KIT.RIVET_LIGHT] = s[5], r[KIT.RIVET_MID] = s[3], r[KIT.RIVET_DARK] = s[0]
    let alt = s[1], f = fill, l = level
    if (p.light) r[KIT.BORDER] = s[3], r[KIT.BORDER_DARK] = s[1], r[KIT.BEVEL_LIGHT] = s[5], r[KIT.BEVEL_DARK] = s[3], r[KIT.INNER] = s[1], alt = s[3]
    const kind = PIECE_KIND[piece], state = PIECE_STATE[piece]
    const accent_border = (ramp) => { r[KIT.BORDER] = ramp[2], r[KIT.BORDER_LIGHT] = ramp[3], r[KIT.BORDER_DARK] = ramp[1] }
    if (kind === K_HEADER) r[KIT.FILL] = s[3], alt = s[2], f = fill === F_SCAN ? F_SCAN : F_SOLID
    else if (kind === K_INSET) r[KIT.FILL] = p.light ? s[4] : s[0], alt = p.light ? s[3] : s[1], r[KIT.BEVEL_LIGHT] = s[3], r[KIT.BEVEL_DARK] = s[0], f = F_SOLID, l = 0
    else if (kind === K_TOOLTIP) r[KIT.FILL] = s[1], alt = s[0], r[KIT.BORDER] = a[1], f = F_SOLID
    else if (kind === K_BUTTON) {
      r[KIT.FILL] = s[3], alt = s[2], r[KIT.BEVEL_LIGHT] = s[4], r[KIT.BEVEL_DARK] = s[1], r[KIT.BORDER] = s[1], f = fill === F_SCAN ? F_SCAN : fill === F_GRADIENT ? F_GRADIENT : F_SOLID, l = 5
      if (state === S_DISABLED) r[KIT.FILL] = s[2], alt = s[1], r[KIT.BEVEL_LIGHT] = s[2], r[KIT.BEVEL_DARK] = s[1], r[KIT.BORDER] = s[1], f = F_DITHER, l = 8
      else if (state === S_ACTIVE) accent_border(a), r[KIT.OUTLINE] = a[0], r[KIT.GLOW] = a[2]
      else if (state === S_PRIMARY) r[KIT.FILL] = a[1], alt = a[0], r[KIT.BEVEL_LIGHT] = a[3], r[KIT.BEVEL_DARK] = a[0], r[KIT.BORDER] = a[0], r[KIT.BORDER_LIGHT] = a[3], r[KIT.BORDER_DARK] = a[0]
    }
    if (piece === P.DIALOG || piece === P.ALERT) accent_border(a)
    if (piece === P.SLOT_FOCUS) accent_border(a), r[KIT.OUTLINE] = a[0]
    if (piece === P.BAR_FILL || piece === P.BAR_LOW) {
      const g = piece === P.BAR_FILL ? p.good : p.bad
      r[KIT.FILL] = g[2], alt = g[1], r[KIT.BORDER] = g[1], r[KIT.BEVEL_LIGHT] = g[3], r[KIT.BEVEL_DARK] = g[0], r[KIT.OUTLINE] = g[0]
    }
    if (piece === P.DIVIDER) r[KIT.BORDER] = s[0], r[KIT.BORDER_LIGHT] = s[4], r[KIT.GLOW] = a[2]
    r[KIT.NONE] = alt
    return { role: r, fill: f, level: l }
  }

  function kput(img, clip, x, y, c) {
    if (x < clip.x0 || y < clip.y0 || x >= clip.x1 || y >= clip.y1) return
    const a = c >>> 24
    if (a === 0) return
    const p = (y * img.w + x) * 4, px = img.px, keep = 255 - a
    px[p] = ((((c >>> 16) & 255) * a + px[p] * keep + 127) / 255) | 0
    px[p + 1] = ((((c >>> 8) & 255) * a + px[p + 1] * keep + 127) / 255) | 0
    px[p + 2] = (((c & 255) * a + px[p + 2] * keep + 127) / 255) | 0
    px[p + 3] = ((255 * a + px[p + 3] * keep + 127) / 255) | 0
  }
  function scaled(s, num, den) {
    const sc = (v) => (v <= 0 ? 0 : Math.max(1, Math.floor((v * num) / den)))
    return { ...s, radius: sc(s.radius), border: sc(s.border), bevel: sc(s.bevel), glow: sc(s.glow), shadow: sc(s.shadow), rivets: s.rivets ? Math.max(4, sc(s.rivets)) : 0 }
  }
  const unit_of = (num, den, per) => Math.max(1, Math.floor((num * per * 2 + den) / (den * 2)))

  function draw_frame(img, clip, x, y, w, h, t, cell, c, u) {
    if (w <= 0 || h <= 0) return
    const m = t.margin * cell, k = t.k, size = t.size, roles = t.roles
    const X0 = x - m, Y0 = y - m, WW = w + 2 * m, HH = h + 2 * m
    const x0 = Math.max(X0, clip.x0), y0 = Math.max(Y0, clip.y0), x1 = Math.min(X0 + WW, clip.x1), y1 = Math.min(Y0 + HH, clip.y1)
    const kx = Math.min(k * cell, WW >> 1), ky = Math.min(k * cell, HH >> 1)
    const fill = c.fill, level = c.level, col = c.role
    for (let py = y0; py < y1; py += 1) {
      const ry = py - Y0
      const ty = ry < ky ? Math.trunc(ry / cell) : ry >= HH - ky ? size - 1 - Math.trunc((HH - 1 - ry) / cell) : k
      const cy = Math.trunc(py / u)
      const grade = fill === F_GRADIENT ? Math.trunc(((py - y) * 14) / Math.max(1, h - 1)) : 0
      for (let pxx = x0; pxx < x1; pxx += 1) {
        const rx = pxx - X0
        const tx = rx < kx ? Math.trunc(rx / cell) : rx >= WW - kx ? size - 1 - Math.trunc((WW - 1 - rx) / cell) : k
        const role = roles[ty * size + tx]
        if (role === KIT.NONE) continue
        if (role !== KIT.FILL) { kput(img, clip, pxx, py, col[role]); continue }
        const cx = Math.trunc(pxx / u)
        let alt = false
        if (fill === F_SCAN) alt = (cy & 1) !== 0
        else if (fill === F_DITHER) alt = BAYER[(cy & 3) * 4 + (cx & 3)] < level
        else if (fill === F_GRADIENT) alt = BAYER[(cy & 3) * 4 + (cx & 3)] < grade
        kput(img, clip, pxx, py, alt ? col[KIT.NONE] : col[KIT.FILL])
      }
    }
    if (t.shape.rivets) {
      const at = t.shape.border + 1, step = t.shape.rivets, wc = Math.trunc(w / cell), hc = Math.trunc(h / cell), inner = k - t.margin
      const rivet = (rx, ry) => {
        const cols = [col[KIT.RIVET_LIGHT], col[KIT.RIVET_MID], col[KIT.RIVET_MID], col[KIT.RIVET_DARK]]
        for (let i = 0; i < 4; i += 1) for (let yy = 0; yy < cell; yy += 1) for (let xx = 0; xx < cell; xx += 1) kput(img, clip, x + (rx + (i & 1)) * cell + xx, y + (ry + (i >> 1)) * cell + yy, cols[i])
      }
      for (let rx = inner + step; rx * 2 < (wc - inner) * 2 - step; rx += step) rivet(rx, at), rivet(rx, hc - at - 2)
      for (let ry = inner + step; ry * 2 < (hc - inner) * 2 - step; ry += step) rivet(at, ry), rivet(wc - at - 2, ry)
    }
  }
  function draw_divider(img, clip, x, y, w, cell, style, c) {
    const block = (bx, by, bw, bh, col) => { for (let yy = by; yy < by + bh; yy += 1) for (let xx = bx; xx < bx + bw; xx += 1) kput(img, clip, xx, yy, col) }
    const wc = Math.trunc(w / cell), col = c.role
    for (let i = 0; i < wc; i += 1) {
      if (style === 3 && Math.trunc(i / 2) % 2 === 1) continue
      block(x + i * cell, y, cell, cell, col[KIT.BORDER])
      block(x + i * cell, y + cell, cell, cell, col[KIT.BORDER_LIGHT])
    }
    if (style === 1 && wc >= 8) block(x, y - cell, cell * 3, cell, col[KIT.GLOW]), block(x + (wc - 3) * cell, y - cell, cell * 3, cell, col[KIT.GLOW])
    if (style === 2 && wc >= 8) {
      const mid = Math.trunc(wc / 2)
      for (let r = 0; r < 3; r += 1) block(x + (mid - (2 - r)) * cell, y + (r - 1) * cell, (5 - 2 * (2 - r)) * cell, cell, col[KIT.GLOW])
      block(x + (mid - 1) * cell, y + 2 * cell, cell * 3, cell, col[KIT.GLOW])
    }
  }
  function icon_colour(p, tone, role) {
    const r = tone === 1 ? p.good : tone === 2 ? p.bad : tone === 3 ? p.ink : p.a
    switch (role) {
      case 1: return p.s[0]
      case 2: return r[1]
      case 3: return r[2]
      case 4: return r[3]
      case 5: return mix(r[3], WHITE, 128)
      default: return 0
    }
  }
  function draw_icon(img, clip, x, y, ic, cell, p) {
    for (let ty = 0; ty < ic.size; ty += 1) for (let tx = 0; tx < ic.size; tx += 1) {
      const role = ic.roles[ty * ic.size + tx]
      if (role === 0) continue
      const col = icon_colour(p, ic.tone, role)
      for (let yy = 0; yy < cell; yy += 1) for (let xx = 0; xx < cell; xx += 1) kput(img, clip, x + tx * cell + xx, y + ty * cell + yy, col)
    }
  }
  // A kit from molten's numbers (ui_kit.hpp kit_ints).
  function kit_from(v, digest) {
    let i = 1
    const k = { version: v[i++], family: v[i++], seed: v[i++], pixel: v[i++] === 1, fill: v[i++], level: v[i++], divider: v[i++], digest, icons: [], cursors: [] }
    k.frame = { corner: v[i++], radius: v[i++], border: v[i++], bevel: v[i++], inner: v[i++] === 1, glow: v[i++], shadow: v[i++], rivets: v[i++], sunk: v[i++] === 1 }
    for (const list of [k.icons, k.cursors]) {
      const n = v[i++]
      for (let j = 0; j < n; j += 1) {
        const ic = { index: v[i++], tone: v[i++], size: v[i++], hot_x: v[i++], hot_y: v[i++] }
        ic.roles = v.slice(i, i + ic.size * ic.size)
        i += ic.size * ic.size
        list.push(ic)
      }
    }
    return k
  }
  function draw_piece(img, clip, k, made, piece, x, y, w, h, theme, num, den) {
    const ramps = ramps_of(theme, k.family)
    const c = colours_of(ramps, k.fill, k.level, piece)
    const cell = k.pixel ? unit_of(num, den, 2) : 1, u = k.pixel ? cell : unit_of(num, den, 1)
    if (piece === P.DIVIDER) { draw_divider(img, clip, x, y, w, k.pixel ? cell : unit_of(num, den, 1), k.divider, c); return }
    const s = frame_shape(k.frame, PIECE_KIND[piece], PIECE_STATE[piece])
    const want = k.pixel ? s : scaled(s, num, den), key = shape_key(want)
    let t = made.get(key)
    if (!t) made.set(key, (t = frame_template(want)))
    draw_frame(img, clip, x, y, w, h, t, cell, c, u)
  }
  // The browser's cursor: the kit's pointer, at a whole scale, as a CSS cursor on `el`.
  function kit_cursor_css(layer, scale, el) {
    const ic = layer.kit.cursors[0], n = ic.size * scale
    const img = image(n, n), all = { x0: 0, y0: 0, x1: n, y1: n }
    draw_icon(img, all, 0, 0, ic, scale, ramps_of(layer.theme, layer.kit.family))
    const c = document.createElement('canvas')
    c.width = c.height = n
    const g = c.getContext('2d'), out = g.createImageData(n, n)
    for (let i = 0; i < img.px.length; i += 4) {
      const a = img.px[i + 3]
      if (a === 0) continue
      for (let k = 0; k < 3; k += 1) out.data[i + k] = Math.min(255, Math.round((img.px[i + k] * 255) / a))
      out.data[i + 3] = a
    }
    g.putImageData(out, 0, 0)
    el.style.cursor = `url(${c.toDataURL()}) ${ic.hot_x * scale} ${ic.hot_y * scale}, auto`
    return true
  }

  )KIT"
