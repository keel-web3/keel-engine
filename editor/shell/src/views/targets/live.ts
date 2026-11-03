// The targets this computer's Molten knows, and each one's art, from the main process. [private]
import { state } from 'weft'
import { ipc } from '../../store'
import type { Side } from './draw'

export type Need = { name: string; bytes: number; role: string }
export type Machine = {
  id: string; label: string; cls: string; section: string | null; sections: string[] | null; sectionNote: string | null; ready: boolean; why: string; on: boolean; locked: boolean; elsewhere: boolean; noBlock: boolean
  need: Need[]; emulator: { name: string; exe: string } | null; proven: string[]; tester: string | null
  testerFiles: { file: string; have: boolean }[]; testerFolder: string | null
}
export type Art = {
  target: string; label: string; class: string; rules: boolean; sections?: string[]; sectionNote?: string; shown?: boolean; entry: string; example: boolean; reason?: string
  art?: { style?: string; colour?: string; why?: string; sprite?: Record<string, number | string>; backdrop?: Record<string, number>; texture?: Record<string, number> }
  before?: Side; after?: Side; error?: string
}

export const machines = state<Machine[]>([])
export const listError = state('')
/** The target the Machine art panel shows. */
export const picked = state((() => { try { return localStorage.getItem('keel.targets.picked') ?? 'gbc' } catch { return 'gbc' } })())
export function pick(id: string) {
  picked.value = id
  try { localStorage.setItem('keel.targets.picked', id) } catch {}
}

export async function loadMachines() {
  const l = await ipc.invoke('play-targets')
  listError.value = l?.error ?? ''
  machines.value = l?.targets ?? []
}
ipc.on('play-list', (_e: unknown, l: { targets?: Machine[] }) => { if (l?.targets) machines.value = l.targets })

/** Each target's art, made once a session (Molten makes it in a fraction of a second). */
export const arts = state<Record<string, Art | 'loading'>>({})
export async function loadArt(id: string, again = false) {
  if (!again && arts.value[id]) return
  arts.value = { ...arts.value, [id]: 'loading' }
  const a = await ipc.invoke('art-get', id)
  arts.value = { ...arts.value, [id]: a }
}

/** The 8 and 16-bit and early 3D classes are the ones art rules are written for so far. */
export const hasPictures = (cls: string) => cls === 'tiles-8' || cls === 'early-3d' || cls === 'fixed-gpu' || cls === 'early-shaders'
export const classLabel: Record<string, string> = {
  'tiles-8': '8-bit tiles', 'tiles-16': '16-bit tiles', 'early-3d': 'Early 3D', 'fixed-gpu': 'Fixed GPU', 'early-shaders': 'Early shaders', 'modern-gpu': 'Modern GPU', browser: 'Browser',
}
