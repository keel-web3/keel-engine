// Writer for keel-table@1 files, the same layout Core writes (docs/editor/PROTOCOL.md, Fast data). [private]
// Columns are written in place, so a 100M-row column never has to sit in memory whole.
import fs from 'node:fs'

const ALIGN = 64
const WIDTH = { i32: 4, i64: 8, f32: 4, f64: 8 }
const ARRAY = { i32: Int32Array, i64: BigInt64Array, f32: Float32Array, f64: Float64Array }
const roundUp = (n) => Math.ceil(n / ALIGN) * ALIGN

/**
 * columns: { name, type: 'i32'|'i64'|'f32'|'f64', fill(from, count) -> typed array of that type }
 *        | { name, type: 'utf8', str(i) -> string }
 * Returns the header that was written.
 */
export function writeTable(file, rows, columns, chunk = 1 << 22) {
  const plan = columns.map((c) => {
    if (c.type !== 'utf8') return { ...c, bytes: rows * WIDTH[c.type], chars: null }
    const offs = new Int32Array(rows + 1)
    const parts = []
    let total = 0
    for (let i = 0; i < rows; i++) {
      const b = Buffer.from(c.str(i), 'utf8')
      parts.push(b)
      total += b.length
      if (total > 0x7fffffff) throw new Error(`column ${c.name} is over 2 GB`)
      offs[i + 1] = total
    }
    return { ...c, offs, bytes: offs.byteLength, chars: Buffer.concat(parts, total) }
  })
  // The header's length depends on the offsets and the offsets on its length, so grow until they agree.
  let base = ALIGN, head
  for (;;) {
    let pos = base
    const cols = plan.map((c) => {
      const offset = pos
      pos = roundUp(pos + c.bytes)
      const data_offset = c.type === 'utf8' ? pos : offset
      if (c.type === 'utf8') pos = roundUp(pos + c.chars.length)
      c.at = offset
      c.dataAt = data_offset
      c.end = pos
      return { name: c.name, type: c.type, offset, data_offset }
    })
    head = JSON.stringify({ format: 'keel-table@1', rows, columns: cols })
    if (head.length + 1 <= base) break
    base = roundUp(head.length + 1)
  }
  const size = plan.length ? plan[plan.length - 1].end : base
  const tmp = `${file}.tmp`
  const fd = fs.openSync(tmp, 'w')
  try {
    fs.ftruncateSync(fd, size)
    fs.writeSync(fd, head.padEnd(base - 1, ' ') + '\n', 0)
    for (const c of plan) {
      if (c.type === 'utf8') {
        fs.writeSync(fd, new Uint8Array(c.offs.buffer, c.offs.byteOffset, c.offs.byteLength), 0, c.offs.byteLength, c.at)
        let at = c.dataAt
        for (let o = 0; o < c.chars.length; o += 1 << 24) at += fs.writeSync(fd, c.chars, o, Math.min(1 << 24, c.chars.length - o), at)
        continue
      }
      const w = WIDTH[c.type]
      for (let from = 0; from < rows; from += chunk) {
        const n = Math.min(chunk, rows - from)
        const a = c.fill(from, n)
        if (!(a instanceof ARRAY[c.type]) || a.length !== n) throw new Error(`column ${c.name} filled the wrong type or count`)
        const bytes = new Uint8Array(a.buffer, a.byteOffset, a.byteLength)
        let done = 0
        while (done < bytes.length) done += fs.writeSync(fd, bytes, done, bytes.length - done, c.at + from * w + done)
      }
    }
  } finally {
    fs.closeSync(fd)
  }
  fs.renameSync(tmp, file)
  return { head, size }
}
