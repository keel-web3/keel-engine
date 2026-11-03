import { onMount } from 'weft'
import { Button } from '@weft/warp'
import { tracks } from '../../shared/fixture.mjs'
import { playhead, playing } from './store'
import { fit } from './canvas'

const gutter = 96, rowH = 26

export function Timeline() {
  let c: HTMLCanvasElement | undefined
  const paint = () => {
    const { g, w, h } = fit(c!)
    g.fillStyle = '#15171b'; g.fillRect(0, 0, w, h)
    const x = (t: number) => gutter + (t / 100) * (w - gutter - 8)
    g.font = '11px "Keel Text", system-ui'
    tracks.forEach((t: any, n: number) => {
      const y = n * rowH
      g.fillStyle = '#2a2e35'; g.fillRect(0, y + rowH - 1, w, 1)
      g.fillStyle = '#a0a6b1'; g.fillText(t.name, 8, y + 17)
      g.fillStyle = n === 0 ? '#8d9bff' : n === 3 ? '#3b404a' : '#4553e6'
      for (const [a, b] of t.spans) g.fillRect(x(a), y + 5, x(b) - x(a), rowH - 11)
    })
    g.fillStyle = '#ffd479'; g.fillRect(x(playhead.value), 0, 1.5, h)
  }
  const scrub = (e: PointerEvent) => {
    const r = c!.getBoundingClientRect()
    playhead.value = Math.max(0, Math.min(100, ((e.clientX - r.left - gutter) / (r.width - gutter - 8)) * 100))
    paint()
  }
  onMount(() => {
    let id = 0, last = performance.now()
    const tick = (t: number) => {
      if (playing.value) playhead.value = (playhead.value + (t - last) * 0.01) % 100
      last = t
      paint()
      id = requestAnimationFrame(tick)
    }
    id = requestAnimationFrame(tick)
    return () => cancelAnimationFrame(id)
  })
  return (
    <div class="fill col">
      <div class="ph">
        <Button emphasis="frame" size="sm" data-testid="play" onClick={() => { playing.value = !playing.value }}>{playing.value ? 'Pause' : 'Play'}</Button>
        <span class="mono dim">t {playhead.value.toFixed(1)}</span>
      </div>
      <canvas class="fill" ref={c} data-testid="Timeline" onPointerDown={scrub} />
    </div>
  )
}
