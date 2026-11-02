// Holds a cartridge's replay to the same cut's native run: each checkpoint in battery RAM, field by field,
// against the C++ snapshot of that frame. Usage: node replay_compare.mjs CUT_DIR ROM.sav REPLAY MOLTEN
import { readFileSync, writeFileSync } from 'node:fs'
import { execFileSync } from 'node:child_process'
import { join } from 'node:path'

const [dir, sav, replay, molten] = process.argv.slice(2)
const cut = JSON.parse(readFileSync(join(dir, 'cut.json'), 'utf8'))
const data = readFileSync(sav)
const u16 = (at) => data[at] | (data[at + 1] << 8)
if (data.toString('latin1', 0, 4) !== 'MOLT') {
  console.error('the ROM never finished its replay: no report in battery RAM')
  process.exit(1)
}
const report = { frames: u16(4), checkpointBytes: u16(6), checkpoints: u16(8), mostLines: u16(10), overruns: u16(12), overflow: data[14], worstFrame: u16(16), mostStepLines: u16(18), tris: u16(20), nearDraws: u16(22), farDraws: u16(24), sheetDraws: u16(26) }

const read = (at, size, type) => {
  if (type === 'bytes' || type.startsWith('[')) return Array.from(data.subarray(at, at + size))
  if (size === 1) {
    const v = data[at]
    if (type === 'i8') return v > 127 ? v - 256 : v
    return type === 'bool' ? v !== 0 : v
  }
  if (size === 2) {
    const v = u16(at)
    return type === 'i16' || type === 'q8' || type === 'q4' ? (v > 32767 ? v - 65536 : v) : v
  }
  if (size === 4) return type === 'i32' ? data.readInt32LE(at) : data.readUInt32LE(at)
  return Array.from(data.subarray(at, at + size))
}

// One checkpoint back into tables.
const ckpts = []
for (let c = 0; c < report.checkpoints; c += 1) {
  let at = 32 + c * report.checkpointBytes
  const tick = data.readUInt32LE(at)
  at += 4
  const tables = {}
  for (const t of cut.tables) {
    let count = 1
    if (!t.state) {
      count = data[at]
      at += 1
    }
    const width = t.columns.reduce((a, x) => a + x.size, 0)
    const rows = []
    for (let r = 0; r < count; r += 1) {
      const row = {}
      let f = at + r * width
      for (const col of t.columns) {
        row[col.name] = read(f, col.size, col.type)
        f += col.size
      }
      rows.push(row)
    }
    at += width * t.keep
    tables[t.name] = rows
  }
  ckpts.push({ frame: (c + 1) * cut.stride, tick, tables })
}

const natives = ckpts.map((c) => JSON.parse(execFileSync(molten, ['snapshot', '--replay', replay, '--frame', String(c.frame), '--json'], { encoding: 'utf8', maxBuffer: 1 << 28 })))
const enums = {}
let compared = 0
let bad = 0
for (let i = 0; i < ckpts.length; i += 1) {
  const c = ckpts[i]
  const n = natives[i]
  const note = (what) => {
    bad += 1
    if (bad < 12) console.error(`frame ${c.frame}: ${what}`)
  }
  if (n.tick !== c.tick) note(`tick ${c.tick}, native ${n.tick}`)
  for (const t of cut.tables) {
    const rows = c.tables[t.name]
    const theirs = n.tables.find((x) => x.name === t.name)
    if (theirs === undefined) {
      note(`native has no table ${t.name}`)
      continue
    }
    if (rows.length !== theirs.count) note(`${t.name}: ${rows.length} rows, native ${theirs.count}`)
    for (let r = 0; r < Math.min(rows.length, theirs.count); r += 1) {
      for (const col of t.columns) {
        if (col.type === 'sheet') continue
        if (col.name === 'empty' && t.columns.length === 1) continue  // C has no empty struct, so a table of no fields keeps a byte.
        const mine = rows[r][col.name]
        const native = theirs.columns[col.name]?.[r]
        compared += 1
        // An enum is a name there and a number here, so each number must always be the same name.
        if (typeof native === 'string') {
          const key = `${t.name}.${col.name}.${mine}`
          enums[key] ??= native
          if (enums[key] !== native) note(`${t.name}[${r}].${col.name}: ${mine} was ${enums[key]}, native ${native}`)
          continue
        }
        if (JSON.stringify(mine) !== JSON.stringify(native)) note(`${t.name}[${r}].${col.name}: ${JSON.stringify(mine)}, native ${JSON.stringify(native)}`)
      }
    }
  }
}
// A machine with a scanline register reports lines. One without reports idle counts, against an empty frame's.
const budget = cut.lines ?? 154
const costAt = cut.costAt ?? cut.costsAt ?? 12 * 8192
const idleFull = cut.idle ? u16(20) : 0
// Only an early 3D cut reports tris at offset 20, and its budget is early3d_gate.sh's. A tiles cut has its own lines budget, and
// there offset 20 is something else (the empty frame's idle count on 8-bit, 0xFFFF on GBA), so it mustn't skip the budget.
if (cut.lines !== undefined) report.tris = 0
const lines = (cost) => (cut.idle ? Math.ceil(budget * Math.max(0, 1 - (cost * 4) / idleFull)) : cost)
if (cut.idle) report.mostLines = Math.ceil(budget * Math.max(0, 1 - report.mostLines / idleFull))
const heavy = []
for (let f = 0; !report.tris && f < report.frames; f += 1) {
  const cost = lines(data[costAt + f])
  if (cost > (cut.idle ? budget : Math.min(budget, 255))) heavy.push([f, cost])
}
const result = { ...report, budget, ...(u16(24) === 65535 ? {} : { framesPerTick: data[22] + 1, elapsed: u16(24) }), ...(cut.idle ? { idleFull } : {}), compared, different: bad, heavy }
writeFileSync(join(dir, 'report.json'), JSON.stringify(result, null, 2) + '\n')
console.log(JSON.stringify(result))
const inside = report.tris > 0 || (report.overruns === 0 && report.mostLines <= budget)
if (!inside) console.error(`over budget: ${report.mostLines} of ${budget} lines, ${report.overruns} overruns`)
process.exit(bad === 0 && report.overflow === 0 && inside ? 0 : 1)
