import { go } from '../../nav'
import { steps, trail } from './data'
import { step } from './state'

export function Why() {
  return (
    <div class="pb">
      <div class="sec"><span>Step {step.value + 1} · {steps[step.value].title}</span></div>
      <div class="cmp">
        <div><small>Expected credits</small><b class="ok">1,274</b></div>
        <div><small>Got</small><b class="no">1,390</b></div>
      </div>
      <p class="note">{steps[step.value].note}</p>
      <div class="sec"><span>Trail</span></div>
      <div>
        {trail.map(([a, b]) => (
          <div key={a} class="f"><span class="l mono">{a}</span><span class="v dim" style={{ 'font-family': 'var(--sans)', 'grid-column': '2/4' }}>{b}</span></div>
        ))}
      </div>
      <div class="sec" style={{ 'padding-top': '10px' }}><span>This test</span></div>
      <div class="f"><span class="l">Failed first</span><span class="v">yes</span><span class="st agent">proved</span></div>
      <div class="f"><span class="l">Written by</span><span class="v">Rae</span><span class="st edit">person</span></div>
      <div class="f"><span class="l">Replay</span><span class="v">saved</span><span class="st seed">0 flakes</span></div>
      <div style={{ display: 'flex', gap: '4px', padding: '8px', 'flex-wrap': 'wrap' }}>
        <button class="btn pri">Ask agent to fix</button>
        <button class="btn" onClick={() => go('scene')}>Open in Scene</button>
      </div>
    </div>
  )
}
