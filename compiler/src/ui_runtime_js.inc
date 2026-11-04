R"UI(
// --- The UI layer (M17): molten_ui.hpp's twin, line for line, so a screen paints the same bytes here as in C++. ---
// A screen is built each frame into a ScreenDoc tree, laid out and painted apart from the game's own pass. What the player
// does to it (focus, scroll, a popup shut, a dialog's reveal) is kept here, never in the game's tables.
export const ui = (() => {
  const fdiv = (a, b) => Math.floor(a / b)
  // Exact whole division for big numerators: a float quotient corrected to the whole one.
  const idiv = (a, b) => {
    let q = Math.floor(a / b)
    if (q * b > a) q -= 1
    else if ((q + 1) * b <= a) q += 1
    return q
  }
  const isqrt = (n) => {
    if (n <= 0) return 0
    let s = Math.floor(Math.sqrt(n))
    while (s * s > n) s -= 1
    while ((s + 1) * (s + 1) <= n) s += 1
    return s
  }
  const clampi = (v, lo, hi) => (v < lo ? lo : v > hi ? hi : v)

  const T = { SCREEN: 0, TITLE: 1, NOTE: 2, TEXT: 3, ALERT: 4, BUTTON: 5, BAR: 6, PANEL: 7, SCROLL: 8, MENU: 9, POPUP: 10, DIALOG: 11, HUD: 12, INVENTORY: 13, SLOT: 14, CHAT: 15, SUBTITLE: 16, TOOLTIP: 17, TABLE: 18, LIST: 19, ROW: 20, CELL: 21, LINE: 22 }
  const TYPE_NAMES = ['screen', 'title', 'note', 'text', 'alert', 'button', 'bar', 'panel', 'scroll', 'menu', 'popup', 'dialog', 'hud', 'inventory', 'slot', 'chat', 'subtitle', 'tooltip', 'table', 'list', 'row', 'cell', 'line']
  const ON_SCREEN = 0, ON_WORLD = 1, ON_PANEL = 2
  const target_name = (t) => (t === ON_WORLD ? 'world' : t === ON_PANEL ? 'panel' : 'screen')
  const IN = { UP: 0, DOWN: 1, LEFT: 2, RIGHT: 3, CONFIRM: 4, BACK: 5, POINT: 6, NONE: 7 }
  const INPUT_NAMES = ['up', 'down', 'left', 'right', 'confirm', 'back', 'point']
  const input_of = (s) => { const i = INPUT_NAMES.indexOf(s); return i < 0 ? IN.NONE : i }
  const KEY_NAMES = ['ink', 'dim', 'surface', 'raised', 'accent', 'good', 'bad', 'line', 'shade', 'gap', 'pad', 'radius', 'border', 'text', 'title', 'small', 'outline', 'shadow']
  const K = { INK: 0, DIM: 1, SURFACE: 2, RAISED: 3, ACCENT: 4, GOOD: 5, BAD: 6, LINE_COLOUR: 7, SHADE: 8, GAP: 9, PAD: 10, RADIUS: 11, BORDER: 12, TEXT_SIZE: 13, TITLE_SIZE: 14, SMALL_SIZE: 15, OUTLINE: 16, SHADOW: 17, KEYS: 18 }
  const key_of = (s) => KEY_NAMES.indexOf(s)
  const default_theme = () => [0xe8eef6, 0x93a1b5, 0x161d2a, 0x25324a, 0xffb347, 0x6fdc8c, 0xff6b6b, 0x3a4a66, 0xa0000000, 8, 12, 6, 2, 22, 34, 16, 0, 0, 0]

  const colour = (c) => {
    const a = c > 0xffffff ? Math.floor(c / 0x1000000) & 255 : 255
    return { r: Math.floor(c / 65536) & 255, g: Math.floor(c / 256) & 255, b: c & 255, a }
  }
  const image = (w, h) => ({ w, h, px: new Uint8Array(w * h * 4) })

  function put(img, clip, x, y, c, k) {
    if (k <= 0 || x < clip.x0 || y < clip.y0 || x >= clip.x1 || y >= clip.y1) return
    const a = (c.a * (k > 16 ? 16 : k) + 8) >> 4
    if (a === 0) return
    const p = (y * img.w + x) * 4, px = img.px, keep = 255 - a
    px[p] = ((c.r * a + px[p] * keep + 127) / 255) | 0
    px[p + 1] = ((c.g * a + px[p + 1] * keep + 127) / 255) | 0
    px[p + 2] = ((c.b * a + px[p + 2] * keep + 127) / 255) | 0
    px[p + 3] = ((255 * a + px[p + 3] * keep + 127) / 255) | 0
  }
  function rect_distance(x, y, x0, y0, x1, y1, r) {
    const px = x * 16 + 8, py = y * 16 + 8
    const cx = (x0 + x1) * 8, cy = (y0 + y1) * 8
    const hx = (x1 - x0) * 8, hy = (y1 - y0) * 8
    const rr = Math.min(r * 16, Math.min(hx, hy))
    const qx = (px > cx ? px - cx : cx - px) - (hx - rr), qy = (py > cy ? py - cy : cy - py) - (hy - rr)
    if (qx > 0 && qy > 0) return isqrt(qx * qx + qy * qy) - rr
    return Math.max(qx, qy) - rr
  }
  function fill_rect(img, clip, x0, y0, x1, y1, r, c) {
    if (x1 <= x0 || y1 <= y0) return
    for (let y = Math.max(y0, clip.y0); y < Math.min(y1, clip.y1); y += 1) {
      for (let x = Math.max(x0, clip.x0); x < Math.min(x1, clip.x1); x += 1) put(img, clip, x, y, c, clampi(8 - rect_distance(x, y, x0, y0, x1, y1, r), 0, 16))
    }
  }
  function frame(img, clip, x0, y0, x1, y1, r, border, fill, line) {
    if (x1 <= x0 || y1 <= y0) return
    const ir = Math.max(0, r - border)
    for (let y = Math.max(y0, clip.y0); y < Math.min(y1, clip.y1); y += 1) {
      for (let x = Math.max(x0, clip.x0); x < Math.min(x1, clip.x1); x += 1) {
        const outer = clampi(8 - rect_distance(x, y, x0, y0, x1, y1, r), 0, 16)
        const inner = border > 0 ? clampi(8 - rect_distance(x, y, x0 + border, y0 + border, x1 - border, y1 - border, ir), 0, 16) : outer
        if (outer - inner > 0) put(img, clip, x, y, line, outer - inner)
        put(img, clip, x, y, fill, inner)
      }
    }
  }

  // --- The font: ui_font.inc, as molten_ui.hpp has it. ---
  const FONT_DATA = [)UI" MOLTEN_UI_FONT R"UI(]
  const FONT = new Map()
  for (let i = 0; i + 2 < FONT_DATA.length;) {
    const code = FONT_DATA[i], paths = FONT_DATA[i + 2], g = { advance: FONT_DATA[i + 1], paths: [] }
    i += 3
    for (let p = 0; p < paths; p += 1) {
      const points = FONT_DATA[i + 1], path = [FONT_DATA[i]]
      i += 2
      for (let k = 0; k < points * 2; k += 1) path.push(FONT_DATA[i + k])
      i += points * 2
      g.paths.push(path)
    }
    FONT.set(code, g)
  }
  const codes_of = (s) => { const out = []; for (const ch of s) out.push(ch.codePointAt(0)); return out }
  const glyph = (code) => FONT.get(code) ?? FONT.get(63)
  const unit = (u, s) => fdiv(u * s * 2, 3)
  const width_sub = (codes, from, to, s) => { let u = 0; for (let i = from; i < to; i += 1) u += glyph(codes[i]).advance; return unit(u, s) }
  const text_width = (text, s) => { const c = codes_of(text); return fdiv(width_sub(c, 0, c.length, s) + 15, 16) }

  const rasters = new Map()
  function raster(code, s, weight, phase) {
    const key = code + ',' + s + ',' + weight + ',' + phase
    const found = rasters.get(key)
    if (found) return found
    const xphase = Math.trunc(phase / 16), yphase = phase % 16
    const r = { x: 0, y: 0, w: 0, h: 0, k: null }
    rasters.set(key, r)
    const g = glyph(code)
    const hw = Math.trunc(weight * s / 48)
    let lo_x = 1 << 30, lo_y = 1 << 30, hi_x = -(1 << 30), hi_y = -(1 << 30)
    const pts = []
    for (const path of g.paths) {
      const p = []
      for (let i = 1; i + 1 < path.length; i += 2) {
        const x = xphase + unit(path[i], s), y = yphase - unit(path[i + 1], s)
        p.push(x, y)
        lo_x = Math.min(lo_x, x), hi_x = Math.max(hi_x, x), lo_y = Math.min(lo_y, y), hi_y = Math.max(hi_y, y)
      }
      pts.push(p)
    }
    if (pts.length === 0) { r.k = new Uint8Array(0); return r }
    r.x = fdiv(lo_x - hw - 16, 16), r.y = fdiv(lo_y - hw - 16, 16)
    r.w = fdiv(hi_x + hw + 16, 16) - r.x + 1, r.h = fdiv(hi_y + hw + 16, 16) - r.y + 1
    const best = new Float64Array(r.w * r.h).fill(2 ** 40)
    const inside = new Uint8Array(r.w * r.h)
    for (let pi = 0; pi < pts.length; pi += 1) {
      const p = pts[pi], flags = g.paths[pi][0], n = p.length / 2
      const segs = n === 1 ? 1 : (flags & 1) ? n : n - 1
      for (let si = 0; si < segs; si += 1) {
        const ax = p[si * 2], ay = p[si * 2 + 1], bx = p[((si + 1) % n) * 2], by = p[((si + 1) % n) * 2 + 1]
        const dx = bx - ax, dy = by - ay, l2 = dx * dx + dy * dy
        const x0 = fdiv(Math.min(ax, bx) - hw - 16, 16), x1 = fdiv(Math.max(ax, bx) + hw + 16, 16)
        const y0 = fdiv(Math.min(ay, by) - hw - 16, 16), y1 = fdiv(Math.max(ay, by) + hw + 16, 16)
        for (let y = y0; y <= y1; y += 1) {
          for (let x = x0; x <= x1; x += 1) {
            const qx = x * 16 + 8 - ax, qy = y * 16 + 8 - ay
            const t = qx * dx + qy * dy
            let d2
            if (l2 === 0 || t <= 0) d2 = qx * qx + qy * qy
            else if (t >= l2) d2 = (qx - dx) * (qx - dx) + (qy - dy) * (qy - dy)
            else { const c = qx * dy - qy * dx; d2 = idiv(c * c, l2) }
            const at = (y - r.y) * r.w + (x - r.x)
            if (d2 < best[at]) best[at] = d2
          }
        }
      }
      if ((flags & 2) && n >= 3) {
        for (let y = 0; y < r.h; y += 1) {
          const py = (y + r.y) * 16 + 8
          for (let x = 0; x < r.w; x += 1) {
            const px = (x + r.x) * 16 + 8
            let inn = false
            for (let i = 0, j = n - 1; i < n; j = i, i += 1) {
              const ax = p[i * 2], ay = p[i * 2 + 1], bx = p[j * 2], by = p[j * 2 + 1]
              if ((ay > py) === (by > py)) continue
              const lhs = (px - ax) * (by - ay), rhs = (py - ay) * (bx - ax)
              if (by > ay ? lhs < rhs : lhs > rhs) inn = !inn
            }
            if (inn) inside[y * r.w + x] = 1
          }
        }
      }
    }
    r.k = new Uint8Array(best.length)
    for (let i = 0; i < best.length; i += 1) {
      const d = isqrt(best[i])
      let k = clampi(hw + 8 - d, 0, 16)
      if (inside[i]) k = 16
      r.k[i] = k
    }
    return r
  }

  function draw_line(img, clip, x, y, text, s, weight, c, limit = Infinity) {
    const codes = codes_of(text)
    const baseline = y * 16 + unit(19, s)
    let units = 0
    for (let i = 0; i < codes.length && i < limit; i += 1) {
      const g = glyph(codes[i])
      const pen = x * 16 + unit(units, s)
      units += g.advance
      if (g.paths.length === 0) continue
      const whole = fdiv(pen, 16), phase = pen - whole * 16
      const base = fdiv(baseline, 16), drop = baseline - base * 16
      const r = raster(codes[i], s, weight, phase * 16 + drop)
      for (let yy = 0; yy < r.h; yy += 1) {
        for (let xx = 0; xx < r.w; xx += 1) {
          const k = r.k[yy * r.w + xx]
          if (k > 0) put(img, clip, whole + r.x + xx, base + r.y + yy, c, k)
        }
      }
    }
  }

  function wrap(text, s, width) {
    const lines = []
    for (const para of text.split('\n')) {
      const codes = codes_of(para)
      let from = 0
      if (codes.length === 0) lines.push('')
      while (from < codes.length) {
        let to = from, cut = from
        while (to < codes.length && width_sub(codes, from, to + 1, s) <= width * 16) {
          to += 1
          if (to < codes.length && codes[to] === 32) cut = to
        }
        if (to >= codes.length) cut = codes.length
        else if (cut === from) cut = Math.max(from + 1, to)
        lines.push(String.fromCodePoint(...codes.slice(from, cut)))
        from = cut
        while (from < codes.length && codes[from] === 32) from += 1
      }
    }
    return lines
  }

  const number = (v) => String(v)
  const quote = (t) => {
    let out = '"'
    for (const c of t) {
      if (c === '"' || c === '\\') out += '\\' + c
      else if (c === '\n') out += '\\n'
      else if (c.charCodeAt(0) < 32) out += ' '
      else out += c
    }
    return out + '"'
  }

  const framed = (t) => t === T.PANEL || t === T.MENU || t === T.POPUP || t === T.DIALOG || t === T.SCROLL || t === T.INVENTORY || t === T.TABLE || t === T.CHAT || t === T.ALERT || t === T.SUBTITLE
  const overlay = (t) => t === T.POPUP || t === T.DIALOG || t === T.ALERT || t === T.SUBTITLE || t === T.TOOLTIP
  const stretches = (t) => t === T.TITLE || t === T.BUTTON || t === T.BAR || t === T.MENU || t === T.PANEL || t === T.SCROLL || t === T.TABLE || t === T.LIST || t === T.CHAT
  const weight_of = (n) => (n.type === T.TITLE ? 44 : n.type === T.BUTTON ? 36 : 30)
  const node = (type, id) => ({ type, parent: -1, theme: 0, count: 0, id, text: '', label: '', action: '', value: '', amount: 0, top: 0, enabled: true, back: false, kids: [], ons: [], x: 0, y: 0, w: 0, h: 0, from: 0, shown: 0, lines: [], placed: false })

  /*KIT-CODE*/class Layer {
    constructor(theme = default_theme()) {
      this.theme = theme
      this.nodes = []
      this.screens = []
      this.focus = ''
      this.hover = ''
      this.scrolled = new Map()
      this.shut = new Set()
      this.since = new Map()
      this.ticks = 0
      this.hidden = false
      this.laid_w = 0
      this.laid_h = 0
      this.stack = []
      this.themes = [theme]
      this.num = 1
      this.den = 1
      /*KIT-STATE*/this.table_cols = new Map()
    }
    /*KIT-METHODS*/begin() {
      this.nodes = [], this.screens = [], this.stack = []
      this.themes = [this.theme]
      this.laid_w = this.laid_h = 0
    }
    screen(name, target, anchor, panel, x, y, z, width, size_w, size_h) {
      const s = { name, panel, target, anchor, root: -1, size_w, size_h, at: [Number(x), Number(y), Number(z)], width: Number(width) }
      s.root = this.add(T.SCREEN, name)
      this.screens.push(s)
      this.stack.push(s.root)
    }
    end_screen() { this.stack = [] }
    open(type, id, count = 0) {
      const n = this.add(type, id)
      this.nodes[n].count = count
      this.stack.push(n)
    }
    close() { if (this.stack.length > 1) this.stack.pop() }
    text(type, id, value, label = '') {
      const n = this.add(type, id)
      this.nodes[n].text = value, this.nodes[n].label = label
    }
    bar(id, label, amount, top) {
      const n = this.add(T.BAR, id)
      this.nodes[n].label = label, this.nodes[n].amount = Number(amount), this.nodes[n].top = Number(top)
    }
    button(type, id, label, enabled, back, action, value) {
      const b = this.nodes[this.add(type, id)]
      b.label = label, b.enabled = enabled, b.back = back, b.action = action, b.value = value
    }
    on(input, action, value) { if (this.stack.length) this.nodes[this.stack[this.stack.length - 1]].ons.push({ input, action, value }) }
    style(key, value) {
      if (!this.stack.length || key < 0 || key >= K.KEYS) return
      const n = this.nodes[this.stack[this.stack.length - 1]]
      const t = this.themes[n.theme].slice()
      t[key] = Number(value)
      this.themes.push(t)
      n.theme = this.themes.length - 1
    }
    end() {
      const here = new Set(this.nodes.map((n) => n.id))
      for (const id of [...this.shut]) if (!here.has(id)) this.shut.delete(id)
      const kept_since = new Map()
      this.nodes.forEach((n, i) => {
        if (n.type !== T.DIALOG && n.type !== T.ALERT) return
        const key = this.reveal_key(i)
        kept_since.set(key, this.since.get(key) ?? this.ticks)
      })
      this.since = kept_since
      const f = this.focus_list(this.scope())
      let kept = false
      for (const i of f) kept = kept || this.nodes[i].id === this.focus
      if (!kept) this.focus = f.length === 0 ? '' : this.nodes[f[0]].id
    }
    tick() { this.ticks += 1 }

    route(input, px = 0, py = 0) {
      const out = []
      const top = this.scope()
      if (top < 0) return out
      const f = this.focus_list(top)
      const N = this.nodes
      let at = this.find(this.focus)
      if (input === IN.POINT) {
        at = -1
        for (const i of f) {
          const n = N[i]
          if (n.placed && px >= n.x && py >= n.y && px < n.x + n.w && py < n.y + n.h) at = i
        }
        if (at < 0) return out
        this.focus = N[at].id
        input = IN.CONFIRM
      }
      for (let n = at >= 0 ? at : top; n >= 0; n = N[n].parent) {
        for (const o of N[n].ons) if (o.input === input) return [{ action: o.action, value: o.value }]
        if (n === top) break
      }
      const pos = at >= 0 && f.indexOf(at) >= 0 ? f.indexOf(at) : f.length
      const grid = at >= 0 ? this.up_to(at, T.INVENTORY) : -1
      if (input === IN.UP || input === IN.DOWN || input === IN.LEFT || input === IN.RIGHT) {
        if (f.length === 0) {
          const s = this.first_of(top, T.SCROLL) >= 0 ? this.first_of(top, T.SCROLL) : this.first_of(top, T.CHAT)
          if (s >= 0 && (input === IN.UP || input === IN.DOWN)) this.scrolled.set(N[s].id, Math.max(0, (this.scrolled.get(N[s].id) ?? 0) + (input === IN.UP ? -1 : 1)))
          return s >= 0 ? out : this.screen_ons(input, top)
        }
        let next = pos
        if (grid >= 0) {
          const cols = N[grid].count > 0 ? N[grid].count : 4
          const slots = f.filter((i) => this.up_to(i, T.INVENTORY) === grid)
          const k = slots.indexOf(at)
          let to = k + (input === IN.LEFT ? -1 : input === IN.RIGHT ? 1 : input === IN.UP ? -cols : cols)
          if (to < 0 || to >= slots.length) {
            if (input === IN.UP && to < 0) next = f.indexOf(slots[0]) - 1
            else if (input === IN.DOWN && to >= slots.length) next = f.indexOf(slots[slots.length - 1]) + 1
            else to = k
            if (input === IN.UP || input === IN.DOWN) {
              if (next < 0 || next >= f.length) next = pos
            } else {
              next = f.indexOf(slots[to])
            }
          } else {
            next = f.indexOf(slots[to])
          }
        } else if (input === IN.UP || input === IN.DOWN) {
          const n = f.length
          next = pos >= n ? 0 : (pos + (input === IN.UP ? n - 1 : 1)) % n
        }
        this.focus = N[f[next]].id
        this.keep_in_view(f[next])
        return out
      }
      if (input === IN.CONFIRM) {
        const d = at >= 0 ? this.up_to(at, T.DIALOG) : (N[top].type === T.DIALOG ? top : -1)
        if (d >= 0 && !this.revealed(d)) {
          this.since.set(this.reveal_key(d), this.ticks - 100000)
          return out
        }
        if (at < 0) return this.screen_ons(input, top)
        if (N[at].enabled && N[at].action !== '') out.push({ action: N[at].action, value: N[at].value })
        return out
      }
      if (input === IN.BACK) {
        for (const i of f) if (N[i].back && N[i].enabled && N[i].action !== '') return [{ action: N[i].action, value: N[i].value }]
        if (N[top].type === T.POPUP || N[top].type === T.DIALOG) {
          this.shut.add(N[top].id)
          this.focus = ''
          return out
        }
        return this.screen_ons(input, top)
      }
      return out
    }
    screen_ons(input, top) {
      if (this.nodes[top].type === T.POPUP || this.nodes[top].type === T.DIALOG) return []
      for (let k = this.screens.length - 1; k >= 0; k -= 1) {
        for (const o of this.nodes[this.screens[k].root].ons) if (o.input === input) return [{ action: o.action, value: o.value }]
      }
      return []
    }

    focus_list(top) {
      if (top >= 0 && (this.nodes[top].type === T.POPUP || this.nodes[top].type === T.DIALOG)) return this.focusables(top)
      const out = []
      for (const s of this.screens) out.push(...this.focusables(s.root))
      return out
    }
    scope() {
      const N = this.nodes
      let found = -1
      for (let i = 0; i < N.length; i += 1) {
        if ((N[i].type === T.POPUP || N[i].type === T.DIALOG) && !this.shut.has(N[i].id) && !this.shut_above(i)) found = i
      }
      if (found >= 0) return found
      for (const s of this.screens) if (this.focusables(s.root).length) found = s.root
      if (found >= 0) return found
      return this.screens.length === 0 ? -1 : this.screens[this.screens.length - 1].root
    }
    focusables(under) { const out = []; if (under >= 0) this.walk(under, under, out); return out }
    find(id) { return this.nodes.findIndex((n) => n.id === id) }
    reveal_key(n) {
      const d = this.nodes[n]
      let key = d.id + '\n' + (d.type === T.ALERT ? d.text : '')
      for (const k of d.kids) if (d.type === T.DIALOG && this.nodes[k].type === T.TEXT) key += this.nodes[k].text + '\n'
      return key
    }
    dialog_shown(d) {
      const at = this.since.get(this.reveal_key(d))
      return at === undefined ? 0 : Math.min(100000, (this.ticks - at) * 2)
    }
    revealed(d) {
      let chars = 0
      for (const k of this.nodes[d].kids) if (this.nodes[k].type === T.TEXT) chars += codes_of(this.nodes[k].text).length
      return this.dialog_shown(d) >= chars
    }

    layout(width, height) {
      this.laid_w = width, this.laid_h = height
      for (const n of this.nodes) n.placed = false
      for (const s of this.screens) if (s.target === ON_SCREEN) this.place_screen(s, width, height, height, 720)
    }
    draw(img) {
      if (img.w !== this.laid_w || img.h !== this.laid_h) this.layout(img.w, img.h)
      if (this.hidden) return
      const all = { x0: 0, y0: 0, x1: img.w, y1: img.h }
      for (const s of this.screens) if (s.target === ON_SCREEN) this.paint_screen(img, all, s, img.h, 720)
    }
    draw_panel(name, height) {
      for (const s of this.screens) {
        if (s.name !== name || s.target === ON_SCREEN) continue
        const sw = s.size_w > 0 ? s.size_w : 400, sh = s.size_h > 0 ? s.size_h : 240
        const w = Math.max(1, fdiv(sw * height, sh))
        const img = image(w, height)
        this.nodes.forEach((n, i) => { if (this.root_of(i) === s.root) n.placed = false })
        this.place_screen(s, w, height, height, sh)
        if (!this.hidden) this.paint_screen(img, { x0: 0, y0: 0, x1: w, y1: height }, s, height, sh)
        return img
      }
      return null
    }
    root_of(n) { while (n >= 0 && this.nodes[n].parent >= 0) n = this.nodes[n].parent; return n }
    screen_of(n) { const r = this.root_of(n); return this.screens.find((s) => s.root === r) ?? null }

    elements_json() {
      const parts = []
      this.nodes.forEach((n, i) => {
        const s = this.screen_of(i)
        if (s === null) return
        let out = '{"id":' + quote('ui:' + n.id) + ',"type":"' + TYPE_NAMES[n.type] + '","screen":' + quote(s.name) + ',"on":"' + target_name(s.target) + '"'
        out += ',"placed":' + (n.placed ? 'true' : 'false') + ',"rect":[' + n.x + ',' + n.y + ',' + n.w + ',' + n.h + ']'
        out += ',"focus":' + (n.id !== '' && n.id === this.focus ? 'true' : 'false')
        out += ',"parent":' + (n.parent >= 0 ? quote('ui:' + this.nodes[n.parent].id) : 'null')
        out += ',"text":' + quote(n.type === T.BUTTON || n.type === T.SLOT || n.type === T.BAR ? n.label : n.text)
        if (n.action !== '') out += ',"action":' + quote(n.action) + ',"value":' + (n.value === '' ? '{}' : n.value)
        parts.push(out + '}')
      })
      return '[' + parts.join(',') + ']'
    }
    doc_json() {
      return '[' + this.screens.map((s) => '{"schema":"keel-ui-screen@1","screen":' + quote(s.name) + ',"layer":"' + target_name(s.target) + '","root":' + this.node_json(s.root)/*KIT-DOC*/ + '}').join(',') + ']'
    }
    node_json(n) {
      const d = this.nodes[n]
      let out = '{"type":"' + TYPE_NAMES[d.type] + '","id":' + quote(d.id)
      if (d.text !== '') out += ',"text":' + quote(d.text)
      if (d.label !== '') out += ',"label":' + quote(d.label)
      if (d.type === T.BAR) out += ',"value":' + number(d.amount) + ',"max":' + number(d.top)
      if (d.action !== '') out += ',"action":' + quote(d.action) + ',"args":' + (d.value === '' ? '{}' : d.value)
      if (!d.enabled) out += ',"enabled":false'
      if (d.back) out += ',"back":true'
      if (d.count > 0) out += ',"count":' + d.count
      if (d.kids.length) out += ',"children":[' + d.kids.map((k) => this.node_json(k)).join(',') + ']'
      return out + '}'
    }

    add(type, id) {
      const n = node(type, id)
      n.parent = this.stack.length === 0 ? -1 : this.stack[this.stack.length - 1]
      n.theme = n.parent >= 0 ? this.nodes[n.parent].theme : 0
      this.nodes.push(n)
      const at = this.nodes.length - 1
      if (n.parent >= 0) this.nodes[n.parent].kids.push(at)
      return at
    }
    shut_above(n) {
      for (let p = this.nodes[n].parent; p >= 0; p = this.nodes[p].parent) {
        if ((this.nodes[p].type === T.POPUP || this.nodes[p].type === T.DIALOG) && this.shut.has(this.nodes[p].id)) return true
      }
      return false
    }
    walk(n, top, out) {
      const d = this.nodes[n]
      if (n !== top && (d.type === T.POPUP || d.type === T.DIALOG)) return
      if ((d.type === T.BUTTON || d.type === T.SLOT) && d.enabled && d.action !== '') out.push(n)
      for (const k of d.kids) this.walk(k, top, out)
    }
    up_to(n, type) { for (; n >= 0; n = this.nodes[n].parent) if (this.nodes[n].type === type) return n; return -1 }
    first_of(n, type) {
      if (this.nodes[n].type === type) return n
      for (const k of this.nodes[n].kids) { const f = this.first_of(k, type); if (f >= 0) return f }
      return -1
    }
    keep_in_view(n) {
      const s = this.up_to(n, T.SCROLL)
      if (s < 0) return
      const sc = this.nodes[s]
      let child = n
      while (this.nodes[child].parent !== s) child = this.nodes[child].parent
      const idx = sc.kids.indexOf(child)
      const rows = sc.count > 0 ? sc.count : 4
      let off = this.scrolled.get(sc.id) ?? 0
      if (idx < off) off = idx
      if (idx >= off + rows) off = idx - rows + 1
      this.scrolled.set(sc.id, off)
    }

    th(n) { return this.themes[n.theme] }
    px(du) { return fdiv(du * this.num, this.den) }
    size_of(n, key) { return Math.max(6, this.px(this.th(n)[key])) }
    font_of(n) {
      if (n.type === T.TITLE) return this.size_of(n, K.TITLE_SIZE)
      if (n.type === T.NOTE || n.type === T.TOOLTIP || n.type === T.CELL || n.type === T.SLOT || n.type === T.BAR) return this.size_of(n, K.SMALL_SIZE)
      return this.size_of(n, K.TEXT_SIZE)
    }
    framed_node(d) {
      if (d.type !== T.SCREEN) return framed(d.type)
      for (const k of d.kids) {
        const t = this.nodes[k].type
        if (t === T.TITLE || t === T.NOTE || t === T.TEXT || t === T.BUTTON || t === T.TABLE || t === T.LIST) return true
      }
      return false
    }

    measure(n, width) {
      const N = this.nodes, d = N[n], t = this.th(d)
      const pad = this.px(t[K.PAD]), gap = this.px(t[K.GAP]), s = this.font_of(d)
      d.lines = []
      switch (d.type) {
        case T.TITLE: case T.NOTE: case T.TEXT: case T.CELL: case T.TOOLTIP: case T.LINE:
          d.lines = wrap(d.text, s, Math.max(s, width))
          d.w = 0
          for (const l of d.lines) d.w = Math.max(d.w, text_width(l, s))
          d.h = d.lines.length * s
          return
        case T.ALERT: case T.SUBTITLE:
          d.lines = wrap(d.text, s, Math.max(s, width - pad * 2))
          d.w = 0
          for (const l of d.lines) d.w = Math.max(d.w, text_width(l, s))
          d.w += pad * 2, d.h = d.lines.length * s + pad
          return
        case T.BUTTON: d.w = Math.min(width, text_width(d.label, s) + pad * 2), d.h = s + pad; return
        case T.SLOT: d.w = d.h = this.px(64); d.lines = wrap(d.label, s, Math.max(s, d.w - 4)); return
        case T.BAR: d.w = Math.min(width, this.px(260)), d.h = s + this.px(4); return
        default: break
      }
      const inner = this.framed_node(d) ? pad : 0
      const room = Math.max(1, width - inner * 2)
      d.w = d.h = 0
      if (d.type === T.ROW) {
        for (const k of d.kids) {
          this.measure(k, room)
          d.w += N[k].w + (d.w > 0 ? gap : 0), d.h = Math.max(d.h, N[k].h)
        }
        return
      }
      if (d.type === T.INVENTORY) {
        const cols = d.count > 0 ? d.count : 4, cell = this.px(64)
        let count = 0
        for (const k of d.kids) {
          this.measure(k, room)
          if (N[k].type === T.SLOT) count += 1
        }
        const rows = Math.trunc((count + cols - 1) / cols)
        d.w = cols * cell + (cols - 1) * gap + inner * 2, d.h = rows * cell + Math.max(0, rows - 1) * gap + inner * 2
        let above = 0
        for (const k of d.kids) if (N[k].type !== T.SLOT && !overlay(N[k].type)) above += N[k].h + gap
        d.h += above
        return
      }
      if (d.type === T.CHAT) {
        const rows = d.count > 0 ? d.count : 5
        const all = []
        for (const k of d.kids) for (const l of wrap(N[k].text, s, room)) all.push(l)
        const over = Math.max(0, all.length - rows)
        const back = Math.min(over, this.scrolled.get(d.id) ?? 0)
        d.from = over - back
        for (let i = d.from; i < all.length && i < d.from + rows; i += 1) d.lines.push(all[i])
        d.w = Math.min(width, this.px(420)), d.h = rows * s + inner * 2
        return
      }
      const cols = []
      if (d.type === T.TABLE) {
        for (const k of d.kids) {
          if (N[k].type !== T.ROW) continue
          let c = 0
          for (const cell of N[k].kids) {
            this.measure(cell, room)
            let w = N[cell].w
            if (N[cell].type === T.CELL) w = Math.max(w, text_width(N[cell].label, this.font_of(N[cell])))
            if (cols.length <= c) cols.push(0)
            cols[c] = Math.max(cols[c], w)
            c += 1
          }
        }
      }
      let shown = 0
      const rows = d.type === T.SCROLL ? (d.count > 0 ? d.count : 4) : 1 << 30
      const off = d.type === T.SCROLL ? Math.max(0, Math.min(this.scrolled.get(d.id) ?? 0, Math.max(0, d.kids.length - rows))) : 0
      d.from = off
      if (d.type === T.TABLE && cols.length) d.h += this.size_of(d, K.SMALL_SIZE) + gap
      let index = 0
      for (const k of d.kids) {
        const c = N[k]
        if (overlay(c.type)) { this.measure(k, width); continue }
        if (d.type === T.SCROLL && (index < off || index >= off + rows)) { index += 1; continue }
        index += 1
        this.measure(k, room)
        if (d.type === T.TABLE && c.type === T.ROW) {
          c.w = 0
          for (let i = 0; i < c.kids.length; i += 1) c.w += cols[i] + (i > 0 ? gap : 0)
        }
        d.w = Math.max(d.w, c.w), d.h += c.h + (shown > 0 ? gap : 0)
        shown += 1
      }
      d.shown = shown
      d.w += inner * 2, d.h += inner * 2
      if (d.type === T.TABLE) this.table_cols.set(n, cols)
    }

    place(n, x, y) {
      const N = this.nodes, d = N[n]
      d.x = x, d.y = y, d.placed = true
      const t = this.th(d)
      const pad = this.px(t[K.PAD]), gap = this.px(t[K.GAP])
      const inner = this.framed_node(d) ? pad : 0
      if (d.type === T.ROW) {
        let at = x
        const cols = this.table_cols.get(d.parent)
        for (let i = 0; i < d.kids.length; i += 1) {
          this.place(d.kids[i], at, y)
          at += (cols !== undefined && i < cols.length ? cols[i] : N[d.kids[i]].w) + gap
        }
        return
      }
      if (d.type === T.INVENTORY) {
        const cols = d.count > 0 ? d.count : 4, cell = this.px(64)
        let at = y + inner, k = 0
        for (const c of d.kids) {
          if (N[c].type === T.SLOT || overlay(N[c].type)) continue
          this.place(c, x + inner, at)
          at += N[c].h + gap
        }
        for (const c of d.kids) {
          if (N[c].type !== T.SLOT) continue
          this.place(c, x + inner + (k % cols) * (cell + gap), at + Math.trunc(k / cols) * (cell + gap))
          k += 1
        }
        return
      }
      let at = y + inner, index = 0
      if (d.type === T.TABLE && this.table_cols.has(n) && this.table_cols.get(n).length) at += this.size_of(d, K.SMALL_SIZE) + gap
      const rows = d.type === T.SCROLL ? (d.count > 0 ? d.count : 4) : 1 << 30
      for (const k of d.kids) {
        const c = N[k]
        if (overlay(c.type) || d.type === T.CHAT) continue
        if (d.type === T.SCROLL && (index < d.from || index >= d.from + rows)) { index += 1; continue }
        index += 1
        if (stretches(c.type) && d.type !== T.HUD && (d.type !== T.SCREEN || inner > 0)) c.w = d.w - inner * 2
        this.place(k, x + inner, at)
        at += c.h + gap
      }
    }

    place_screen(s, width, height, num, den) {
      this.num = num, this.den = den
      const N = this.nodes
      const margin = this.px(16)
      this.measure(s.root, Math.min(width - margin * 2, this.px(640)))
      const r = N[s.root]
      const ax = s.anchor % 3, ay = Math.trunc(s.anchor / 3)
      const x = ax === 0 ? margin : ax === 1 ? Math.trunc((width - r.w) / 2) : width - margin - r.w
      const y = ay === 0 ? margin : ay === 1 ? Math.trunc((height - r.h) / 2) : height - margin - r.h
      this.place(s.root, x, y)
      let alerts = margin
      for (let i = s.root; i < N.length; i += 1) {
        if (this.root_of(i) !== s.root) continue
        const o = N[i]
        if (!overlay(o.type) || this.shut.has(o.id) || this.shut_above(i)) continue
        if (o.type === T.POPUP) {
          this.measure(i, Math.min(width - margin * 2, this.px(560)))
          this.place(i, Math.trunc((width - o.w) / 2), Math.trunc((height - o.h) / 2))
        } else if (o.type === T.DIALOG) {
          this.measure(i, Math.min(width - margin * 2, this.px(900)))
          o.w = Math.min(width - margin * 2, this.px(900))
          this.place(i, Math.trunc((width - o.w) / 2), height - margin - o.h)
        } else if (o.type === T.ALERT) {
          const seen = this.since.get(o.id + '\n' + o.text)
          if (o.text === '' || (seen !== undefined && this.ticks - seen > 240)) continue
          this.measure(i, Math.min(width - margin * 2, this.px(700)))
          this.place(i, Math.trunc((width - o.w) / 2), alerts)
          alerts += o.h + this.px(6)
        } else if (o.type === T.SUBTITLE) {
          if (o.text === '') continue
          this.measure(i, Math.min(width - margin * 2, this.px(900)))
          let bottom = height - margin
          for (const m of N) if (m.type === T.DIALOG && m.placed) bottom = Math.min(bottom, m.y - this.px(8))
          this.place(i, Math.trunc((width - o.w) / 2), bottom - o.h)
        }
      }
      for (let i = s.root; i < N.length; i += 1) {
        const o = N[i]
        if (o.type !== T.TOOLTIP || this.root_of(i) !== s.root || o.parent < 0) continue
        const sib = N[o.parent].kids
        const me = sib.indexOf(i)
        const owner = me === 0 ? N[o.parent] : N[sib[me - 1]]
        if (owner.id !== this.focus && owner.id !== this.hover) continue
        this.measure(i, this.px(360))
        o.w += this.px(12), o.h += this.px(8)
        this.place(i, Math.max(0, Math.min(width - o.w, owner.x)), Math.min(height - o.h, owner.y + owner.h + this.px(4)))
      }
    }

    paint_screen(img, clip, s, num, den) {
      this.num = num, this.den = den
      const N = this.nodes
      this.paint(img, clip, s.root)
      for (let i = s.root; i < N.length; i += 1) {
        const o = N[i]
        if (o.type === T.POPUP || o.type === T.DIALOG) {
          if (!o.placed || this.root_of(i) !== s.root) continue
          fill_rect(img, clip, clip.x0, clip.y0, clip.x1, clip.y1, 0, colour(this.th(o)[K.SHADE]))
          this.paint(img, clip, i)
        }
      }
      for (let i = s.root; i < N.length; i += 1) {
        const o = N[i]
        if ((o.type === T.ALERT || o.type === T.SUBTITLE || o.type === T.TOOLTIP) && o.placed && this.root_of(i) === s.root) this.paint(img, clip, i)
      }
    }

    text_lines(img, clip, d, x, y, w, ink, centre, limit = Infinity, lines = d.lines) {
      const t = this.th(d)
      const s = this.font_of(d), weight = weight_of(d)
      const outline = this.px(t[K.OUTLINE]), shadow = this.px(t[K.SHADOW])
      const dark = colour((t[K.SHADE] % 0x1000000) + 0xff000000)
      for (const line of lines) {
        if (limit === 0) break
        const n = codes_of(line).length
        const lx = centre ? x + Math.trunc((w - text_width(line, s)) / 2) : x
        if (shadow > 0) draw_line(img, clip, lx + shadow, y + shadow, line, s, weight, dark, limit)
        if (outline > 0) draw_line(img, clip, lx, y, line, s, weight + Math.trunc(outline * 768 / s), dark, limit)
        draw_line(img, clip, lx, y, line, s, weight, ink, limit)
        y += s
        limit = limit === Infinity ? limit : limit - Math.min(limit, n)
      }
    }

    paint(img, clip, n) {
      const N = this.nodes, d = N[n]
      if (!d.placed) return
      const t = this.th(d)
      const pad = this.px(t[K.PAD]), r = this.px(t[K.RADIUS]), border = Math.max(d.type === T.BUTTON ? 1 : 0, this.px(t[K.BORDER]))
      const focused = d.id !== '' && d.id === this.focus
      const ink = colour(t[K.INK]), dim = colour(t[K.DIM]), accent = colour(t[K.ACCENT])
      switch (d.type) {
        case T.TITLE: case T.TEXT: case T.CELL: case T.LINE: this.text_lines(img, clip, d, d.x, d.y, d.w, ink, d.type === T.TITLE && N[d.parent].type !== T.DIALOG); return
        case T.NOTE: this.text_lines(img, clip, d, d.x, d.y, d.w, dim, false); return
        case T.TOOLTIP:
          /*KIT:0*/frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, 1, colour(t[K.RAISED]), accent)
          this.text_lines(img, clip, d, d.x + this.px(6), d.y + this.px(4), d.w, ink, false)
          return
        case T.ALERT: case T.SUBTITLE: {
          const back = d.type === T.ALERT ? colour(t[K.SURFACE]) : colour(t[K.SHADE])
          /*KIT:A*/if (d.type === T.ALERT) frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, border, back, colour(t[K.ACCENT]))
          else fill_rect(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, back)
          this.text_lines(img, clip, d, d.x + pad, d.y + Math.trunc(pad / 2), d.w - pad * 2, ink, true)
          return
        }
        case T.BUTTON: {
          const fill = focused ? colour(t[K.RAISED]) : colour(t[K.SURFACE])
          /*KIT:0*/frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, focused ? Math.max(2, border) : border, fill, focused ? accent : colour(t[K.LINE_COLOUR]))
          this.text_lines(img, clip, d, d.x, d.y + Math.trunc(pad / 2), d.w, d.enabled ? ink : dim, true, Infinity, [d.label])
          return
        }
        case T.SLOT: {
          /*KIT:0*/frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, focused ? Math.max(2, border) : border, focused ? colour(t[K.RAISED]) : colour(t[K.SURFACE]), focused ? accent : colour(t[K.LINE_COLOUR]))
          const s = this.font_of(d)
          this.text_lines(img, clip, d, d.x, d.y + Math.trunc((d.h - d.lines.length * s) / 2), d.w, d.enabled ? ink : dim, true)
          return
        }
        case T.BAR: {
          /*KIT:0*/frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, border, colour(t[K.SURFACE]), colour(t[K.LINE_COLOUR]))
          let share = d.top > 0 ? d.amount / d.top : 0
          if (!(share > 0)) share = 0
          if (share > 1) share = 1
          const fill = Math.floor((d.w - border * 2) * share)
          const tone = share <= 0.25 ? colour(t[K.BAD]) : colour(t[K.GOOD])
          /*KIT:F*/fill_rect(img, clip, d.x + border, d.y + border, d.x + border + fill, d.y + d.h - border, Math.max(0, r - border), tone)
          const lift = Math.max(1, this.px(1))
          draw_line(img, clip, d.x + pad + lift, d.y + this.px(2) + lift, d.label, this.font_of(d), weight_of(d), colour((t[K.SHADE] % 0x1000000) + 0xff000000))
          this.text_lines(img, clip, d, d.x + pad, d.y + this.px(2), d.w, ink, false, Infinity, [d.label])
          return
        }
        default: break
      }
      /*KIT:P*/if (this.framed_node(d) && d.type !== T.ALERT) frame(img, clip, d.x, d.y, d.x + d.w, d.y + d.h, r, border, colour(t[K.SURFACE]), colour(d.type === T.DIALOG ? t[K.ACCENT] : t[K.LINE_COLOUR]))
      const inner = this.framed_node(d) ? pad : 0
      if (d.type === T.CHAT) {
        const s = this.font_of(d)
        for (let i = 0; i < d.lines.length; i += 1) draw_line(img, clip, d.x + inner, d.y + inner + i * s, d.lines[i], s, 30, ink)
        return
      }
      if (d.type === T.TABLE && this.table_cols.has(n) && this.table_cols.get(n).length) {
        for (const row of d.kids) {
          if (N[row].type !== T.ROW) continue
          for (const cell of N[row].kids) {
            const c = N[cell]
            if (c.type === T.CELL && c.placed) draw_line(img, clip, c.x, d.y + inner, c.label, this.size_of(d, K.SMALL_SIZE), 30, dim)
          }
          break
        }
      }
      /*KIT-EXTRA*/let inside = clip
      if (d.type === T.SCROLL) {
        inside = { x0: Math.max(clip.x0, d.x), y0: Math.max(clip.y0, d.y + border), x1: Math.min(clip.x1, d.x + d.w), y1: Math.min(clip.y1, d.y + d.h - border) }
        const total = d.kids.length, rows = d.count > 0 ? d.count : 4
        if (total > rows) {
          const track = d.h - inner * 2, knob = Math.max(this.px(8), Math.trunc(track * rows / total))
          const top = d.y + inner + Math.trunc((track - knob) * d.from / Math.max(1, total - rows))
          /*KIT:K*/fill_rect(img, clip, d.x + d.w - border - this.px(5), top, d.x + d.w - border - this.px(2), top + knob, this.px(2), accent)
        }
      }
      let left = d.type === T.DIALOG ? this.dialog_shown(n) : Infinity
      for (const k of d.kids) {
        const c = N[k]
        if (overlay(c.type)) continue
        if (d.type === T.DIALOG && c.type === T.TITLE) { this.text_lines(img, clip, c, c.x, c.y, c.w, accent, false); continue }
        if (d.type === T.DIALOG && c.type === T.TEXT) {
          this.text_lines(img, inside, c, c.x, c.y, c.w, ink, false, left)
          let n2 = 0
          for (const l of c.lines) n2 += codes_of(l).length
          left = left - Math.min(left, n2)
          continue
        }
        this.paint(img, inside, k)
      }
    }
  }

  return { Layer, T, IN, K, ON_SCREEN, ON_WORLD, ON_PANEL, input_of, key_of, image, text_width, wrap, number, quote, default_theme, colour, FONT/*KIT-EXPORT*/ }
})()
)UI"
