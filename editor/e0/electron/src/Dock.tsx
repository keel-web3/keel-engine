import { effect, onMount, state } from 'weft'

/** Tabs per slot, and sizes in px. A tab dragged onto another strip moves there. Saved layouts come in E2. */
export const slots = state<Record<string, string[]>>({ left: ['Scene'], bottom: ['Timeline', 'Graph'], right: ['Inspector'] })
export const active = state<Record<string, string>>({ left: 'Scene', bottom: 'Timeline', right: 'Inspector' })
export const sizes = state({ left: 260, right: 300, bottom: 200 })

let dragging = ''
function drop(to: string) {
  if (!dragging) return
  const next: Record<string, string[]> = {}
  for (const k of Object.keys(slots.value)) next[k] = slots.value[k].filter((t) => t !== dragging)
  next[to] = [...next[to], dragging]
  slots.value = next
  const a: Record<string, string> = { ...active.value, [to]: dragging }
  for (const k of Object.keys(next)) if (!next[k].includes(a[k])) a[k] = next[k][0] ?? ''
  active.value = a
  dragging = ''
}

/** Each panel exists once and moves between panes, so it keeps its state when its tab moves. */
export function Pane({ slot }: { slot: string }) {
  let body: HTMLDivElement | undefined
  onMount(() => {
    effect(() => {
      const tabs = slots.get(slot)!
      const open = active.get(slot)
      for (const t of tabs) {
        const el = document.querySelector<HTMLElement>(`[data-panel="${t}"]`)!
        if (el.parentElement !== body) body!.append(el)
        el.hidden = t !== open
      }
    })
  })
  return (
    <div class="pane" data-slot={slot}>
      <div class="ph tabstrip" role="tablist" onDragOver={(e: DragEvent) => e.preventDefault()} onDrop={() => drop(slot)}>
        {slots.get(slot)!.map((t) => (
          <button key={t} class="dtab" role="tab" draggable="true" aria-selected={active.get(slot) === t} onDragStart={() => { dragging = t }} onClick={() => { active.value = { ...active.value, [slot]: t } }}>{t}</button>
        ))}
      </div>
      <div class="fill col" ref={body} />
    </div>
  )
}

export function Splitter({ axis, size, sign }: { axis: 'x' | 'y'; size: 'left' | 'right' | 'bottom'; sign: 1 | -1 }) {
  const down = (e: PointerEvent) => {
    const el = e.currentTarget as HTMLElement
    el.setPointerCapture(e.pointerId)
    const start = axis === 'x' ? e.clientX : e.clientY, from = sizes.value[size]
    const move = (m: PointerEvent) => {
      const at = axis === 'x' ? m.clientX : m.clientY
      sizes.value = { ...sizes.value, [size]: Math.max(120, Math.min(640, from + (at - start) * sign)) }
    }
    const up = () => { el.removeEventListener('pointermove', move); el.removeEventListener('pointerup', up) }
    el.addEventListener('pointermove', move)
    el.addEventListener('pointerup', up)
  }
  return <div class={`split split-${axis}`} data-testid={`split-${size}`} onPointerDown={down} />
}
