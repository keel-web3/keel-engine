import { ladder } from './data'
import { rung } from './state'

export const ladderHead = () => <span class="dim3">cheap to costly</span>

export function Ladder() {
  return (
    <>
      <div class="pb">
        {ladder.map((l, i) => (
          <button key={l.name} class="tt" aria-selected={rung.value === i} onClick={() => { rung.value = i }}>
            <span>{l.name}<small>{l.note}</small></span>
            <span class="mono dim3">{l.time}</span>
            <span class={l.ok ? 'mono ok' : 'mono no'}>{l.ok ? '✓' : '×'}</span>
          </button>
        ))}
      </div>
      <div class="prompt"><input aria-label="Describe a test" placeholder="Describe a test" /><button class="btn" type="button">Make</button></div>
    </>
  )
}
