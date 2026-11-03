// Shapes in the scene: the catalog to place from, and a placed shape's own controls. A shape is an object whose `shape` is
// packages/shapes' node, so it saves, undoes and syncs like any edit, the viewport meshes it with keel_shapes, and an agent
// places one with the same op.set (docs/editor/PROTOCOL.md). A toolbox, not a style: nothing is placed unless asked. [private]
import { derived, effect, onMount, untrack } from 'weft'
import { SHAPES, boundsOf, shape as shapeDef, shapeParams } from '../../../../../packages/shapes/src/index.ts'
import type { Node } from '../../../../../packages/shapes/src/index.ts'
import { call, edit, group, objects } from '../../core'
import { status } from '../../store'
import { picked, pickedObject } from './model'
import './shapes.css'

type Starter = { id: string; label: string; node: () => Node }
const COMBINE: Starter[] = [
  { id: 'union', label: 'Union', node: () => ({ op: 'union', parts: [{ shape: 'box' }, { shape: 'sphere', at: [0, 0.6, 0] }] }) },
  { id: 'smooth', label: 'Smooth union', node: () => ({ op: 'smooth', k: 0.3, parts: [{ shape: 'sphere', at: [-0.35, 0, 0] }, { shape: 'sphere', at: [0.35, 0, 0] }] }) },
  { id: 'cut', label: 'Cut', node: () => ({ op: 'cut', parts: [{ shape: 'rounded-box', params: { round: 0.15 } }, { shape: 'sphere', params: { radius: 0.62 } }] }) },
  { id: 'intersect', label: 'Intersect', node: () => ({ op: 'intersect', parts: [{ shape: 'box' }, { shape: 'sphere', params: { radius: 0.66 } }] }) },
]
/** Everything the panel and the palette can place: each catalog shape at its defaults, and the four ways to combine. */
export const starters: Starter[] = [...SHAPES.map((s): Starter => ({ id: s.id, label: s.label, node: () => ({ shape: s.id }) })), ...COMBINE]
const FAMILIES: [string, string][] = [['round', 'Round'], ['box', 'Box'], ['prism', 'Prism'], ['ring', 'Ring'], ['special', 'Special']]

const report = (e: unknown) => { status.value = e instanceof Error ? e.message : String(e) }

/** Places a shape standing on the floor, in a row beside the shapes already placed, as one edit. Returns its id. */
export async function addShape(id: string): Promise<string> {
  const s = starters.find((x) => x.id === id)
  if (!s) throw new Error(`No shape ${id}; the shapes are ${starters.map((x) => x.id).join(', ')}`)
  const node = s.node(), all = objects.value
  let n = 1
  while (all[`${id}-${n}`]) n++
  const oid = `${id}-${n}`, count = Object.values(all).filter((o: any) => o?.shape).length
  const pos = [((count % 5) - 2) * 1.5, -boundsOf(node).min[1], 3 + Math.floor(count / 5) * 1.5]
  await call('op.set', { path: `objects/${oid}`, value: { name: `${s.label} ${n}`, kind: 'shape', shape: node, pos, yaw: 0, scale: 1 }, label: `Add ${s.label}` })
  picked.value = oid
  return oid
}

/** The palette's way in: "Add shape: Sphere" and the rest. */
export const shapeActions = starters.map((s) => ({ id: `shape.add:${s.id}`, label: `Add shape: ${s.label}`, run: () => { addShape(s.id).catch(report) } }))

export function ShapesPanel() {
  const add = (id: string) => () => { addShape(id).catch(report) }
  return (
    <div class="pb shapes" data-testid="shapes">
      {FAMILIES.map(([f, name]) => (
        <div key={f}>
          <div class="sec"><span>{name}</span></div>
          <div class="shape-grid">{SHAPES.filter((s) => s.family === f).map((s) => <button key={s.id} type="button" data-testid={`add-${s.id}`} title={`Add a ${s.label.toLowerCase()}`} onClick={add(s.id)}>{s.label}</button>)}</div>
        </div>
      ))}
      <div class="sec"><span>Combine</span></div>
      <div class="shape-grid">{COMBINE.map((s) => <button key={s.id} type="button" data-testid={`add-${s.id}`} onClick={add(s.id)}>{s.label}</button>)}</div>
      <p class="dim shape-note">Plain parts for where a plain shape is right. Pick one to change it in the Inspector.</p>
    </div>
  )
}

// ---------------------------------------------------------------- the picked shape's controls

type Writer = { set: (path: string, value: unknown) => void } | undefined
/** Every change is the whole node at objects/<id>/shape: one path, so an undo puts back exactly what was there. */
function write(id: string, change: (n: any) => void, g?: Writer) {
  const now = objects.get(id)?.shape
  if (!now) return
  const next = structuredClone(now)
  change(next)
  if (g) g.set(`objects/${id}/shape`, next)
  else edit(`objects/${id}/shape`, next)
}

type Row = { key: string; label: string; min: number; max: number; step: number; digits: number; read: () => number; set: (v: number, g?: Writer) => void }

/** A typed number and a rail to drag, like the Tuning rows. A drag is one group, so one undo takes it all back. */
function NumberRow(props: { row: Row }) {
  const f = untrack(() => props.row)
  const value = derived(() => f.read())
  const clamp = (v: number) => Math.min(f.max, Math.max(f.min, v))
  const snap = (v: number) => Number((Math.round(clamp(v) / f.step) * f.step).toFixed(Math.max(f.digits, 2)))
  const show = (v: number) => (Number.isFinite(v) ? v.toFixed(f.digits) : '')
  let input: HTMLInputElement | undefined, rail: HTMLElement | undefined
  onMount(() => { effect(() => { const v = value.value; if (!input!.dataset.dirty) input!.value = show(v) }) })
  const commit = () => {
    if (!input!.dataset.dirty) return
    delete input!.dataset.dirty
    const v = Number(input!.value.trim())
    if (!Number.isFinite(v)) { input!.value = show(value.value); return }
    const next = f.step === 1 ? Math.round(clamp(v)) : clamp(v)
    input!.value = show(next)
    if (next !== value.value) f.set(next)
  }
  const down = (e: PointerEvent) => {
    if (e.button !== 0) return
    e.preventDefault()
    rail!.setPointerCapture(e.pointerId)
    const g = group(`Drag ${f.label}`)
    let last = value.value
    const step = (m: PointerEvent) => {
      const r = rail!.getBoundingClientRect(), v = snap(f.min + ((m.clientX - r.left) / r.width) * (f.max - f.min))
      if (v === last) return
      last = v
      f.set(v, g)
    }
    const up = () => { rail!.removeEventListener('pointermove', step); rail!.removeEventListener('pointerup', up); rail!.removeEventListener('pointercancel', up); g.end() }
    rail!.addEventListener('pointermove', step)
    rail!.addEventListener('pointerup', up)
    rail!.addEventListener('pointercancel', up)
    step(e)
  }
  const percent = derived(() => ((value.value - f.min) / (f.max - f.min)) * 100)
  return (
    <div class="f tune" data-field={f.key}>
      <span class="l">{f.label}</span>
      <span class="v">
        <span class="rail" ref={rail} role="slider" tabindex="0" aria-label={f.label} aria-valuemin={f.min} aria-valuemax={f.max} aria-valuenow={value.value} data-testid={`shape-rail-${f.key}`} onPointerDown={down}><i style={`width:${percent.value}%`}></i></span>
        <input class="num" ref={input} inputmode="decimal" aria-label={f.label} data-testid={`shape-num-${f.key}`} onFocus={() => input!.select()} onInput={() => { input!.dataset.dirty = '1' }} onKeyDown={(e: KeyboardEvent) => { if (e.key === 'Enter') { e.preventDefault(); commit() } }} onBlur={commit} />
      </span>
    </div>
  )
}

/** A shape's own parameters, bounded as the catalog bounds them, then its low-poly look. */
function rowsOf(id: string, node: any): Row[] {
  if (node.op) {
    if (node.op !== 'smooth') return []
    return [{ key: 'k', label: 'Fillet', min: 0, max: 1, step: 0.01, digits: 2, read: () => Number(objects.get(id)?.shape?.k ?? 0.1), set: (v, g) => write(id, (n) => { n.k = v }, g) }]
  }
  const def = shapeDef(node.shape)
  const now = () => shapeParams(node.shape, objects.get(id)?.shape?.params ?? {})
  const rows: Row[] = def.params.map((p) => ({
    key: p.key, label: p.label, min: p.min, max: Math.min(p.max, p.unit === 'count' ? p.max : 10), step: p.step ?? 0.01, digits: p.step ? 0 : 2,
    read: () => now()[p.key]!, set: (v, g) => write(id, (n) => { n.params = { ...(n.params ?? {}), [p.key]: v } }, g),
  }))
  if (node.facets) rows.push({ key: 'sides', label: 'Sides', min: 3, max: 32, step: 1, digits: 0, read: () => Number(objects.get(id)?.shape?.facets?.sides ?? 8), set: (v, g) => write(id, (n) => { n.facets = { ...n.facets, sides: v } }, g) })
  return rows
}

/** Where it stands is the viewport's move handle; its turn and size are here, on the object itself, not the node. */
function placeRows(id: string): Row[] {
  const put = (key: string) => (v: number, g?: Writer) => { if (g) g.set(`objects/${id}/${key}`, v); else edit(`objects/${id}/${key}`, v) }
  return [
    { key: 'yaw', label: 'Turn', min: -Math.PI, max: Math.PI, step: 0.01, digits: 2, read: () => Number(objects.get(id)?.yaw ?? 0), set: put('yaw') },
    { key: 'scale', label: 'Scale', min: 0.05, max: 10, step: 0.01, digits: 2, read: () => Number(objects.get(id)?.scale ?? 1), set: put('scale') },
  ]
}

export function ShapeFields() {
  const shown = derived(() => {
    const node = pickedObject.value?.shape
    return { id: picked.value, node, kind: node ? (node.op ?? node.shape) : '', faceted: !!node?.facets, flat: node?.facets?.flat ?? true }
  })
  const lowPoly = () => write(shown.value.id, (n) => { if (n.facets) delete n.facets; else n.facets = { sides: 6, flat: true } })
  const flat = () => write(shown.value.id, (n) => { n.facets = { ...n.facets, flat: !(n.facets?.flat ?? true) } })
  return (
    <div hidden={!shown.value.node} data-testid="shape-fields">
      <div class="sec"><span>Shape · {shown.value.kind}</span></div>
      <div key={`${shown.value.id}/${shown.value.kind}/${shown.value.faceted}`}>{shown.value.node ? [...rowsOf(shown.value.id, shown.value.node), ...placeRows(shown.value.id)].map((r) => <NumberRow key={`${shown.value.id}/${r.key}`} row={r} />) : null}</div>
      <div class="f shape-toggles" hidden={!!shown.value.node?.op}>
        <label><input type="checkbox" data-testid="shape-lowpoly" checked={shown.value.faceted} onChange={lowPoly} /> Low-poly</label>
        <label hidden={!shown.value.faceted}><input type="checkbox" data-testid="shape-flat" checked={shown.value.flat} onChange={flat} /> Flat faces</label>
      </div>
    </div>
  )
}
