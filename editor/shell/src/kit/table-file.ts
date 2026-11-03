// Reads keel-table@1 files with positioned reads, only the rows asked for. [private]
// No imports and only erasable syntax, so Node can run it directly in tests. The file layout is in docs/editor/PROTOCOL.md.

export type ColType = 'i32' | 'i64' | 'f32' | 'f64' | 'utf8'
export type Column = { name: string; type: ColType; offset: number; dataOffset: number }
/** The part of node:fs this needs. */
export type Files = {
  openSync(path: string, flags: string): number
  readSync(fd: number, buffer: Uint8Array, offset: number, length: number, position: number): number
  closeSync(fd: number): void
}
export type Cells = ArrayLike<number | bigint> | string[]

/** What a table view needs from any table: the shape, and cells by column for a range of rows. */
export interface TableSource {
  rows: number
  columns: Column[]
  /** One array per column, `count` cells each (fewer at the end of the table). */
  read(from: number, count: number): Cells[]
  close(): void
}

const WIDTH = { i32: 4, i64: 8, f32: 4, f64: 8 } as const
const decoder = new TextDecoder()

export function openTableFile(fs: Files, file: string): TableSource {
  const fd = fs.openSync(file, 'r')
  const damaged = () => new Error(`${file}: table file is damaged`)
  const readAt = (pos: number, bytes: number) => {
    const buf = new Uint8Array(bytes)
    let done = 0
    while (done < bytes) {
      const n = fs.readSync(fd, buf, done, bytes - done, pos + done)
      if (n <= 0) throw damaged()
      done += n
    }
    return buf
  }
  let head: any
  try {
    // The header is one line, padded to 64 bytes. Read until its newline.
    let text = '', pos = 0
    for (;;) {
      const buf = new Uint8Array(4096)
      const n = fs.readSync(fd, buf, 0, buf.length, pos)
      if (n <= 0) throw damaged()
      text += decoder.decode(buf.subarray(0, n))
      pos += n
      const nl = text.indexOf('\n')
      if (nl >= 0) { text = text.slice(0, nl); break }
      if (pos > 1 << 20) throw damaged()
    }
    try { head = JSON.parse(text) } catch { throw damaged() }
    if (head.format !== 'keel-table@1' || !Array.isArray(head.columns)) throw damaged()
  } catch (e) {
    fs.closeSync(fd)
    throw e
  }
  const rows: number = head.rows
  const columns: Column[] = head.columns.map((c: any) => ({ name: c.name, type: c.type, offset: c.offset, dataOffset: c.data_offset ?? c.offset }))

  function column(c: Column, from: number, n: number): Cells {
    if (c.type === 'utf8') {
      const offs = new Int32Array(readAt(c.offset + from * 4, (n + 1) * 4).buffer)
      const chars = offs[n] > offs[0] ? readAt(c.dataOffset + offs[0], offs[n] - offs[0]) : new Uint8Array(0)
      const out: string[] = new Array(n)
      for (let i = 0; i < n; i++) out[i] = decoder.decode(chars.subarray(offs[i] - offs[0], offs[i + 1] - offs[0]))
      return out
    }
    const w = WIDTH[c.type]
    const buf = readAt(c.offset + from * w, n * w).buffer
    return c.type === 'i32' ? new Int32Array(buf) : c.type === 'i64' ? new BigInt64Array(buf) : c.type === 'f32' ? new Float32Array(buf) : new Float64Array(buf)
  }

  return {
    rows,
    columns,
    read(from, count) {
      const n = Math.max(0, Math.min(count, rows - from))
      return columns.map((c) => (n ? column(c, from, n) : []))
    },
    close: () => fs.closeSync(fd),
  }
}

/** The same shape from rows already in memory, for a table the project doesn't have yet. */
export function tableFromRows(names: string[], types: ColType[], data: (number | string)[][]): TableSource {
  const columns: Column[] = names.map((name, i) => ({ name, type: types[i], offset: 0, dataOffset: 0 }))
  return {
    rows: data.length,
    columns,
    read: (from, count) => columns.map((c, k) => {
      const part = data.slice(from, from + count).map((r) => r[k])
      return c.type === 'utf8' ? (part as string[]) : c.type === 'i64' ? BigInt64Array.from(part as any, BigInt) : c.type === 'i32' ? Int32Array.from(part as number[]) : c.type === 'f32' ? Float32Array.from(part as number[]) : Float64Array.from(part as number[])
    }),
    close() {},
  }
}
