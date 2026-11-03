// A small table to show when the open project has none. [private]
import { tableFromRows, type TableSource } from './table-file'

const KINDS = ['hull', 'engine', 'wing', 'dock', 'turret', 'cargo', 'beacon', 'shield']

/** Same columns as ref-1m's rows table, so a project's table and the sample look alike. */
export function sampleTable(rows = 400): TableSource {
  const data: (number | string)[][] = []
  for (let i = 0; i < rows; i++) {
    const kind = KINDS[(i * 5 + (i >> 3)) % 8]
    data.push([i, i * 3 + (i % 4), ((i * 37) % 2000) - 1000 + 0.25, ((i * 91) % 2000) - 1000 + 0.5, (i * 7919) % 1e6 + 0.125, kind, `${kind}-${i.toString(36).padStart(5, '0')}`])
  }
  return tableFromRows(['id', 'tick', 'x', 'y', 'value', 'kind', 'name'], ['i32', 'i32', 'f32', 'f32', 'f64', 'utf8', 'utf8'], data)
}
