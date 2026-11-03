import { onCleanup } from 'weft'
import { image } from '../../nav'
import { steps, tests } from './data'
import { row, runs, step } from './state'

export const runHead = () => (
  <>
    <b style={{ 'font-weight': '500' }}>{tests[row.value].name}</b>
    <span class="dim">scenario · 4 steps</span>
    <span class="dim3">click a step</span>
  </>
)

export function Run() {
  let timer = 0
  onCleanup(() => clearInterval(timer))
  const run = () => {
    clearInterval(timer)
    let n = 0
    timer = window.setInterval(() => {
      n += 2
      runs.value = `${Math.min(n, 14)} of 14 run, 1 failed`
      if (n >= 14) clearInterval(timer)
    }, 70)
  }
  return (
    <>
      <div class="scrub">
        <button class="btn pri" onClick={run}>Run affected</button>
        <span class="dim">{runs.value}</span>
        <span class="sp" style={{ flex: '1' }} />
        <span class="mono dim3">sample figures</span>
      </div>
      <div class="strip">
        {steps.map((s, i) => (
          <button key={s.title} class={i === 3 ? 'fs bad' : 'fs'} aria-selected={step.value === i} onClick={() => { step.value = i }}>
            <img src={image(s.img)} alt="" />
            <span class={i === 3 ? 'no' : ''}>{i + 1}. {s.title}</span>
            <small>{s.tick}</small>
          </button>
        ))}
      </div>
      <div class="pb">
        <table class="rt">
          <thead><tr><th></th><th>Test</th><th>Kind</th><th>Time</th><th>Targets</th><th>By</th></tr></thead>
          <tbody>
            {tests.map((t, i) => (
              <tr key={t.name} aria-selected={row.value === i} onClick={() => { row.value = i }}>
                <td class={t.ok ? 'ok' : 'no'}>{t.ok ? '✓' : '×'}</td>
                <td class="mono">{t.name}</td>
                <td class="dim">{t.kind}</td>
                <td class="mono dim">{t.time}</td>
                <td><span class="pip">{[...t.pips].map((x, j) => <i key={j} class={x === 'x' ? 'x' : x === 'n' ? 'n' : ''} />)}</span></td>
                <td class="dim">{t.by}</td>
              </tr>
            ))}
          </tbody>
        </table>
      </div>
    </>
  )
}
