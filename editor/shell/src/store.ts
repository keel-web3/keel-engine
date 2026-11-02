// The shell's state. Every change is a command, so panels, tests and agents take the same road. [private]
import { derived, state } from 'weft'
import { objects as seed } from '../../e0/shared/fixture.mjs'

export const nodeRequire = (window as any).require
export const ipc = nodeRequire('electron').ipcRenderer

export type Obj = (typeof seed)[number]
export const objects = state<Obj[]>(seed.map((o) => ({ ...o })))
export const selected = state<string>('hull')
export const current = derived(() => objects.value.find((o) => o.id === selected.value)!)
export const overlay = state(false)
export const viewMode = state('lit')
export const playing = state(false)
export const playhead = state(12)
export const status = state('Starting viewport')

type Edit = { id: string; field: keyof Obj; from: unknown; to: unknown }
const done: Edit[] = []
const undone: Edit[] = []
export const history = state({ undo: 0, redo: 0 })
const tally = () => { history.value = { undo: done.length, redo: undone.length } }

const wire = (o: Obj) => ({ cmd: 'scene.set', id: o.id, x: o.x, y: o.y, w: o.w, h: o.h, rot: o.rot, color: o.color, visible: o.visible })
const apply = (id: string, field: keyof Obj, value: unknown) => {
  const next = objects.value.map((o) => (o.id === id ? { ...o, [field]: value } : o))
  objects.value = next
  ipc.send('vp-send', wire(next.find((o) => o.id === id)!))
}

export function opSet(id: string, field: keyof Obj, value: unknown) {
  const from = objects.value.find((o) => o.id === id)![field]
  if (from === value) return
  done.push({ id, field, from, to: value })
  undone.length = 0
  apply(id, field, value)
  tally()
}
export function undo() {
  const e = done.pop()
  if (!e) return
  undone.push(e)
  apply(e.id, e.field, e.from)
  tally()
}
export function redo() {
  const e = undone.pop()
  if (!e) return
  done.push(e)
  apply(e.id, e.field, e.to)
  tally()
}
export function setOverlay(on: boolean) {
  overlay.value = on
  ipc.send('vp-send', { cmd: 'overlay.set', on })
}

/** A new viewport starts empty: replay everything the shell holds. */
export function replay() {
  for (const o of objects.value) ipc.send('vp-send', wire(o))
  ipc.send('vp-send', { cmd: 'overlay.set', on: overlay.value })
}

const commands: Record<string, () => void> = { undo, redo, overlay: () => setOverlay(!overlay.value), settings: () => {} }
ipc.on('command', (_e: unknown, name: string) => commands[name]?.())
