// Drawing a target's art as `molten art` hands it over: pictures from hex, and a ship mesh drawn the way its machine
// drew it. The PS1 doesn't filter or correct its textures and has no depth buffer; the N64 filters, corrects and fogs.
// [private]

export type Picture = { name: string; width: number; height: number; rgba: string; views?: number; tiles?: number }
export type Mesh = { name: string; tris: number; p: number[]; rgb: number[]; page?: number; uv?: number[]; shade?: number[] }
export type Side = { sprites: Picture[]; backdrop?: Picture; pages?: Picture[]; meshes?: Mesh[]; full?: number; spriteTiles?: number; textureBytes?: number }

const decoded = new WeakMap<Picture, Uint8ClampedArray>()
/** A picture's RGBA bytes. */
export function pixels(p: Picture) {
  let px = decoded.get(p)
  if (!px) {
    px = new Uint8ClampedArray(p.width * p.height * 4)
    const hex = (c: number) => (c <= 57 ? c - 48 : c - 87) // '0'-'9', 'a'-'f'
    for (let i = 0; i < px.length; i += 1) px[i] = (hex(p.rgba.charCodeAt(i * 2)) << 4) | hex(p.rgba.charCodeAt(i * 2 + 1))
    decoded.set(p, px)
  }
  return px
}

/** Paints a picture onto a canvas at a whole scale, so each machine pixel stays square. */
export function paint(c: HTMLCanvasElement, p: Picture, scale: number) {
  c.width = p.width
  c.height = p.height
  c.style.width = `${p.width * scale}px`
  c.style.height = `${p.height * scale}px`
  c.getContext('2d')!.putImageData(new ImageData(new Uint8ClampedArray(pixels(p)), p.width, p.height), 0, 0)
}

export type Look = 'flat' | 'ps1' | 'n64'
const bayer = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5]
const space = [6, 6, 30]

/** One frame of a mesh, turned `angle` about its up axis, into a small buffer the size of the machine's own picture. */
export function drawMesh(out: ImageData, mesh: Mesh, page: Picture | null, full: number, look: Look, angle: number) {
  const { width: w, height: h, data } = out
  for (let i = 0; i < w * h; i += 1) data.set([space[0], space[1], space[2], 255], i * 4)
  const depth = new Float32Array(w * h).fill(Infinity)
  let reach = 1
  for (let i = 0; i < mesh.p.length; i += 1) reach = Math.max(reach, Math.abs(mesh.p[i]))
  const ca = Math.cos(angle), sa = Math.sin(angle), tilt = 0.8, ct = Math.cos(tilt), st = Math.sin(tilt)
  const f = h * 2.3, d = 3.2
  // Screen x, y, depth, then u, v and r, g, b at each corner.
  const corner = (t: number, k: number) => {
    const x0 = mesh.p[t * 9 + k * 3] / reach, y0 = mesh.p[t * 9 + k * 3 + 1] / reach, z0 = mesh.p[t * 9 + k * 3 + 2] / reach
    const x = x0 * ca + z0 * sa, z1 = -x0 * sa + z0 * ca
    const y = y0 * ct - z1 * st, z = y0 * st + z1 * ct + d
    const tex = look !== 'flat' && page && mesh.uv
    const lit = tex ? mesh.shade!.slice(t * 9 + k * 3, t * 9 + k * 3 + 3).map((v) => v / full) : mesh.rgb.slice(t * 3, t * 3 + 3).map((v) => v / 255)
    return { sx: w / 2 + (x * f) / z, sy: h / 2 - (y * f) / z, z, u: tex ? mesh.uv![t * 6 + k * 2] : 0, v: tex ? mesh.uv![t * 6 + k * 2 + 1] : 0, c: lit }
  }
  const order = [...Array(mesh.tris).keys()]
  const tris = order.map((t) => [corner(t, 0), corner(t, 1), corner(t, 2)])
  // The PS1 sorted whole triangles back to front, with no depth buffer.
  if (look === 'ps1') order.sort((a, b) => (tris[b][0].z + tris[b][1].z + tris[b][2].z) - (tris[a][0].z + tris[a][1].z + tris[a][2].z))
  const tex = page && look !== 'flat' ? pixels(page) : null, ps = page?.width ?? 1
  const texel = (u: number, v: number, at: number[]) => {
    if (look === 'n64') {
      // Bilinear, as the N64's filter softened every texture.
      const x = Math.min(Math.max(u - 0.5, 0), ps - 1), y = Math.min(Math.max(v - 0.5, 0), ps - 1)
      const x0 = Math.floor(x), y0 = Math.floor(y), x1 = Math.min(x0 + 1, ps - 1), y1 = Math.min(y0 + 1, ps - 1), fx = x - x0, fy = y - y0
      for (let k = 0; k < 3; k += 1) {
        const a = tex![(y0 * ps + x0) * 4 + k], b = tex![(y0 * ps + x1) * 4 + k], c = tex![(y1 * ps + x0) * 4 + k], e = tex![(y1 * ps + x1) * 4 + k]
        at[k] = (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + e * fx) * fy
      }
    } else {
      const i = (Math.min(Math.max(Math.floor(v), 0), ps - 1) * ps + Math.min(Math.max(Math.floor(u), 0), ps - 1)) * 4
      at[0] = tex![i]; at[1] = tex![i + 1]; at[2] = tex![i + 2]
    }
  }
  const rgb = [0, 0, 0]
  for (const t of order) {
    const [a, b, c] = tris[t]
    const area = (b.sx - a.sx) * (c.sy - a.sy) - (b.sy - a.sy) * (c.sx - a.sx)
    if (area === 0 || a.z < 0.2 || b.z < 0.2 || c.z < 0.2) continue
    const x0 = Math.max(0, Math.floor(Math.min(a.sx, b.sx, c.sx))), x1 = Math.min(w - 1, Math.ceil(Math.max(a.sx, b.sx, c.sx)))
    const y0 = Math.max(0, Math.floor(Math.min(a.sy, b.sy, c.sy))), y1 = Math.min(h - 1, Math.ceil(Math.max(a.sy, b.sy, c.sy)))
    for (let y = y0; y <= y1; y += 1) {
      for (let x = x0; x <= x1; x += 1) {
        const px = x + 0.5, py = y + 0.5
        let wa = ((b.sx - px) * (c.sy - py) - (b.sy - py) * (c.sx - px)) / area
        let wb = ((c.sx - px) * (a.sy - py) - (c.sy - py) * (a.sx - px)) / area
        let wc = 1 - wa - wb
        if (wa < 0 || wb < 0 || wc < 0) continue
        const z = wa * a.z + wb * b.z + wc * c.z
        const at = y * w + x
        if (look !== 'ps1') {
          if (z >= depth[at]) continue
          depth[at] = z
        }
        // Gouraud colour is screen-space on both; the N64 corrects texture places for depth, the PS1 doesn't.
        const ga = wa, gb = wb, gc = wc
        if (look === 'n64') {
          const ia = wa / a.z, ib = wb / b.z, ic = wc / c.z, s = ia + ib + ic
          wa = ia / s; wb = ib / s; wc = ic / s
        }
        for (let k = 0; k < 3; k += 1) rgb[k] = ga * a.c[k] + gb * b.c[k] + gc * c.c[k]
        if (tex) {
          const tx = [0, 0, 0]
          texel(wa * a.u + wb * b.u + wc * c.u, wa * a.v + wb * b.v + wc * c.v, tx)
          for (let k = 0; k < 3; k += 1) rgb[k] *= tx[k]
        } else {
          for (let k = 0; k < 3; k += 1) rgb[k] *= 255
        }
        if (look === 'ps1') {
          // The GPU's dither on the way down to 15-bit colour.
          const dz = (bayer[(y & 3) * 4 + (x & 3)] - 7.5) * 0.5
          for (let k = 0; k < 3; k += 1) rgb[k] = (Math.min(255, Math.max(0, Math.floor((rgb[k] + dz) / 8))) * 255) / 31
        } else if (look === 'n64') {
          // Fog in the blender, kept gentle as the profile's art does.
          const fog = Math.min(Math.max((z - d - 0.3) / 1.6, 0), 0.35)
          for (let k = 0; k < 3; k += 1) rgb[k] = rgb[k] * (1 - fog) + space[k] * fog
        }
        data[at * 4] = rgb[0]; data[at * 4 + 1] = rgb[1]; data[at * 4 + 2] = rgb[2]
      }
    }
  }
}
