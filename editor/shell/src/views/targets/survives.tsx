import { derived, state } from 'weft'
import { columns, label, rows } from './data'

const pick = state({ r: 1, c: 0 }) // the mockup opens on Ship.fly, NES

export const survivesHead = () => <span class="st seed">sample rules</span>

export function Survives() {
  const cell = (r: number) => rows[r] as { piece: string; marks: string; why: string }
  const title = derived(() => `${cell(pick.value.r).piece} on ${columns[pick.value.c]}: ${label[cell(pick.value.r).marks[pick.value.c]]}`)
  const why = derived(() => cell(pick.value.r).why)
  return (
    <div class="pb">
      <table class="mx">
        <thead><tr><th>Piece</th>{columns.map((t) => <th key={t}>{t}</th>)}</tr></thead>
        <tbody>
          {rows.map((row, i) =>
            'tier' in row ? (
              <tr key={i} class="tierh"><td colspan="6">{row.tier}</td></tr>
            ) : (
              <tr key={i}>
                <td>{row.piece}</td>
                {[...row.marks].map((m, j) => (
                  <td key={j}>
                    <button class={m} aria-selected={pick.value.r === i && pick.value.c === j} onClick={() => { pick.value = { r: i, c: j } }}>{label[m]}</button>
                  </td>
                ))}
              </tr>
            ),
          )}
        </tbody>
      </table>
      <div class="sec" style={{ 'padding-top': '12px' }}><span>{title.value}</span></div>
      <p class="note">{why.value}</p>
      <div style={{ padding: '0 8px 10px', display: 'flex', gap: '4px' }}>
        <button class="btn">Ask target agent</button>
        <button class="btn ghost">Change by hand</button>
      </div>
    </div>
  )
}
