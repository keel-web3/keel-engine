import { state } from 'weft'
import { image } from '../../nav'
import { frameFile, frames, targets } from './data'

const frame = state(1) // index into frames; the mockup opens on 340
const chosen = state('')

export function Grid() {
  return (
    <>
      <div class="scrub">
        <b style={{ 'font-weight': '500' }}>Lockstep</b>
        <div class="fseg">
          {frames.map((f, i) => <button key={f} class={frame.value === i ? 'on' : ''} onClick={() => { frame.value = i }}>{f}</button>)}
        </div>
        <span class="dim">Same replay, 600 frames. 4,953 fields compared, 0 different.</span>
      </div>
      <div class="tgrid">
        {targets.map((t) => (
          <button key={t.name} class="tc" aria-selected={chosen.value === t.name} onClick={() => { chosen.value = t.name }}>
            <div class="im"><img class="px" src={image(frameFile(t, frames[frame.value]))} alt={`${t.name} frame`} /></div>
            <div class="m">
              <span class="nm">{t.name}<span class="mono dim3">{t.emu}</span></span>
              <span class="dim">{t.line}</span>
              <div class="bud"><i class={t.tone} style={{ width: `${t.fill * 100}%` }} /></div>
              <span class={t.tone === 'w' ? 'pass' : `pass ${t.tone}`}>{t.verdict}</span>
            </div>
          </button>
        ))}
      </div>
    </>
  )
}
