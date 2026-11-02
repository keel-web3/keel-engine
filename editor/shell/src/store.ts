// The viewport's stand-in scene and the shell's own view state. Project state lives in Core, through core.ts. [private]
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

const wire = (o: Obj) => ({ cmd: 'scene.set', id: o.id, x: o.x, y: o.y, w: o.w, h: o.h, rot: o.rot, color: o.color, visible: o.visible })
export function setOverlay(on: boolean) {
  overlay.value = on
  ipc.send('vp-send', { cmd: 'overlay.set', on })
}

/** A new viewport starts empty: replay everything the shell holds. */
export function replay() {
  for (const o of objects.value) ipc.send('vp-send', wire(o))
  ipc.send('vp-send', { cmd: 'overlay.set', on: overlay.value })
}
