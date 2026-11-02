import { derived, onMount } from 'weft'
import { Button } from '@weft/warp'
import type { Panel } from '../Dock'
import { image } from '../nav'
import { CODE, LIVE, NODES, WIRES, codeBox, hitLine, pick, pos, sel, size } from './flow/data'
import './flow/flow.css'

const KW = /\b(kind|tier|art|var|let|always|rule|key)\b/

function Graph() {
  let gin: HTMLDivElement | undefined
  const measure = () => {
    const next: Record<string, [number, number]> = {}
    let ok = false
    for (const el of Array.from(gin!.querySelectorAll<HTMLElement>('.node'))) {
      if (el.offsetWidth) ok = true
      next[el.dataset.id!] = [el.offsetWidth || 172, el.offsetHeight || 60]
    }
    if (ok) size.value = next
  }
  onMount(() => {
    measure()
    const ro = new ResizeObserver(measure)
    ro.observe(gin!)
    for (const el of Array.from(gin!.querySelectorAll('.node'))) ro.observe(el)
    return () => ro.disconnect()
  })
  const wires = derived(() => WIRES.map(([a, b]) => {
    const A = pos.value[a], B = pos.value[b], sa = size.value[a] ?? [172, 60], sb = size.value[b] ?? [172, 60]
    const x1 = A[0] + sa[0], y1 = A[1] + sa[1] / 2, x2 = B[0], y2 = B[1] + sb[1] / 2
    const c = Math.max(40, Math.abs(x2 - x1) / 2)
    return { key: a + b, on: LIVE(a, b), d: `M${x1} ${y1}C${x1 + c} ${y1} ${x2 - c} ${y2} ${x2} ${y2}` }
  }))
  return (
    <div class="graph pb fl-graph">
      <div class="gin" ref={gin}>
        <svg aria-hidden="true">{wires.value.map((w) => <path key={w.key} class={w.on ? 'on' : ''} d={w.d} />)}</svg>
        {NODES.map((n) => {
          let d: number[] | null = null
          return (
            <div class="node" key={n.id} data-id={n.id} tabIndex={0} aria-selected={sel.value === n.id}
              style={{ left: pos.value[n.id][0] + 'px', top: pos.value[n.id][1] + 'px' }}
              onPointerDown={(e: PointerEvent) => { d = [e.clientX, e.clientY, pos.value[n.id][0], pos.value[n.id][1]]; (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId); pick(n.id) }}
              onPointerMove={(e: PointerEvent) => { if (d) pos.value = { ...pos.value, [n.id]: [d[2] + e.clientX - d[0], d[3] + e.clientY - d[1]] } }}
              onPointerUp={() => { d = null }}
              onPointerCancel={() => { d = null }}
              onFocus={() => pick(n.id)}>
              <div class="nh"><span>{n.kind}</span><span class="sp" />{n.tier ? <span class={n.tier === 'core' ? 'tierc' : 'tierf'}>{n.tier}</span> : null}</div>
              <div class="nb"><b>{n.title}</b><span>{n.value}</span>{n.image ? <img src={image('ship.jpg')} alt="" /> : null}</div>
            </div>
          )
        })}
      </div>
    </div>
  )
}

function Code() {
  let box: HTMLDivElement | undefined
  onMount(() => { codeBox.el = box })
  return (
    <div class="fl-fill">
      <div class="pb fl-code">
        <div class="code" ref={box}>
          {CODE.map(([c, t], i) => (
            <div key={i} class={hitLine(sel.value, i) ? 'cl hit' : 'cl'} data-l={i}>
              <s>{i + 1}</s>
              <span class={c}>{t === '' ? ' ' : c ? t : t.split(KW).map((s, j) => (j % 2 ? <span key={j} class="k">{s}</span> : s))}</span>
            </div>
          ))}
        </div>
      </div>
      <form class="prompt" onSubmit={(e: Event) => e.preventDefault()}>
        <input aria-label="Ask about this rule" placeholder="Ask about Ship.fly" />
        <Button emphasis="frame" size="sm" type="button">Ask</Button>
      </form>
    </div>
  )
}

export const panels: Panel[] = [
  { name: 'Flow', view: () => <Graph />, head: () => <><span class="fl-dim">Ship › rules</span><span class="fl-dim3">drag nodes · click one to find its code</span></> },
  { name: 'Code', view: () => <Code />, head: () => <><span class="mono fl-dim">ship.mol</span><span class="st seed">same source</span></> },
]
