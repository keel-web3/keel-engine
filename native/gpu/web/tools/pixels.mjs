#!/usr/bin/env node
// Compares two pictures of the same size, as the Pixels levels are measured: how many pixels differ, by how much at worst, and how
// many differ by more than a few steps. PNGs only (8-bit RGB or RGBA, not interlaced), read with node's zlib, so it needs nothing.
//   node pixels.mjs A.png B.png [DIFF.png]     prints one JSON line
import { readFileSync, writeFileSync } from 'node:fs'
import { deflateSync, inflateSync } from 'node:zlib'

export function read_png(bytes) {
  let at = 8, width = 0, height = 0, depth = 0, colour = 0, interlace = 0
  const idat = []
  while (at < bytes.length) {
    const size = bytes.readUInt32BE(at), type = bytes.toString('latin1', at + 4, at + 8), data = bytes.subarray(at + 8, at + 8 + size)
    if (type === 'IHDR') width = data.readUInt32BE(0), height = data.readUInt32BE(4), depth = data[8], colour = data[9], interlace = data[12]
    if (type === 'IDAT') idat.push(data)
    at += 12 + size
  }
  if (depth !== 8 || (colour !== 2 && colour !== 6) || interlace !== 0) throw new Error(`unsupported PNG: depth ${depth}, colour ${colour}, interlace ${interlace}`)
  const channels = colour === 6 ? 4 : 3, stride = width * channels
  const raw = inflateSync(Buffer.concat(idat)), out = new Uint8Array(width * height * 4)
  let prev = new Uint8Array(stride), row = new Uint8Array(stride)
  for (let y = 0; y < height; y += 1) {
    const filter = raw[y * (stride + 1)], line = raw.subarray(y * (stride + 1) + 1, (y + 1) * (stride + 1))
    for (let i = 0; i < stride; i += 1) {
      const a = i >= channels ? row[i - channels] : 0, b = prev[i], c = i >= channels ? prev[i - channels] : 0
      let p = 0
      if (filter === 1) p = a
      else if (filter === 2) p = b
      else if (filter === 3) p = (a + b) >> 1
      else if (filter === 4) { const q = a + b - c, pa = Math.abs(q - a), pb = Math.abs(q - b), pc = Math.abs(q - c); p = pa <= pb && pa <= pc ? a : pb <= pc ? b : c }
      row[i] = (line[i] + p) & 255
    }
    for (let x = 0; x < width; x += 1) for (let k = 0; k < 4; k += 1) out[(y * width + x) * 4 + k] = k < channels ? row[x * channels + k] : 255
    ;[prev, row] = [row, prev]
  }
  return { width, height, rgba: out }
}

const crc_table = Array.from({ length: 256 }, (_, n) => { let c = n; for (let k = 0; k < 8; k += 1) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0 })
const crc = (buf) => { let c = 0xffffffff; for (const b of buf) c = crc_table[(c ^ b) & 255] ^ (c >>> 8); return (c ^ 0xffffffff) >>> 0 }
export function write_png(width, height, rgba) {
  const chunk = (type, data) => { const out = Buffer.alloc(12 + data.length); out.writeUInt32BE(data.length, 0); out.write(type, 4, 'latin1'); data.copy(out, 8); out.writeUInt32BE(crc(out.subarray(4, 8 + data.length)), 8 + data.length); return out }
  const head = Buffer.alloc(13); head.writeUInt32BE(width, 0); head.writeUInt32BE(height, 4); head[8] = 8; head[9] = 6
  const raw = Buffer.alloc(height * (width * 4 + 1))
  for (let y = 0; y < height; y += 1) Buffer.from(rgba.buffer, rgba.byteOffset + y * width * 4, width * 4).copy(raw, y * (width * 4 + 1) + 1)
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', head), chunk('IDAT', deflateSync(raw)), chunk('IEND', Buffer.alloc(0))])
}

export function compare(a, b) {
  if (a.width !== b.width || a.height !== b.height) throw new Error(`sizes differ: ${a.width}x${a.height} and ${b.width}x${b.height}`)
  let differ = 0, over2 = 0, over8 = 0, over32 = 0, worst = 0
  const diff = new Uint8Array(a.rgba.length)
  for (let i = 0; i < a.rgba.length; i += 4) {
    let d = 0
    for (let k = 0; k < 3; k += 1) d = Math.max(d, Math.abs(a.rgba[i + k] - b.rgba[i + k]))
    if (d > 0) differ += 1
    if (d > 2) over2 += 1
    if (d > 8) over8 += 1
    if (d > 32) over32 += 1
    worst = Math.max(worst, d)
    // Same pixels dimmed, different ones red by how far.
    const grey = (a.rgba[i] + a.rgba[i + 1] + a.rgba[i + 2]) / 12
    diff[i] = d ? Math.min(255, 96 + d * 4) : grey, diff[i + 1] = d ? 0 : grey, diff[i + 2] = d ? 0 : grey, diff[i + 3] = 255
  }
  return { pixels: a.width * a.height, differ, over2, over8, over32, worst, diff }
}

if (import.meta.url === `file://${process.argv[1]}`) {
  const [fa, fb, fd] = process.argv.slice(2)
  const a = read_png(readFileSync(fa)), b = read_png(readFileSync(fb))
  const r = compare(a, b)
  if (fd) writeFileSync(fd, write_png(a.width, a.height, r.diff))
  delete r.diff
  console.log(JSON.stringify({ a: fa.split('/').pop(), b: fb.split('/').pop(), ...r }))
}
