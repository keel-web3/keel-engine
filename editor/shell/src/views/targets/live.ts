// The targets this computer's Molten knows, and each one's art, from the main process. [private]
import { state } from 'weft'
import { revealPanel } from '../../Dock'
import { ipc } from '../../store'
import type { Side } from './draw'

export type Need = { name: string; bytes: number; role: string }
export type Machine = {
  id: string; label: string; cls: string; section: string | null; sections: string[] | null; sectionNote: string | null; ready: boolean; why: string; on: boolean; locked: boolean; elsewhere: boolean; noBlock: boolean
  need: Need[]; emulator: { name: string; exe: string; fetch?: { name: string; bytes: number }; why?: string } | null; viewport?: boolean; viewportWhy?: string | null; proven: string[]; tester: string | null
  testerFiles: { file: string; have: boolean }[]; testerFolder: string | null; era: string | null; example: string | null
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
  entry = l?.file ?? null
  listError.value = l?.error ?? ''
  machines.value = l?.targets ?? []
}
/** The game file the targets are read for. Another game, or another project's, makes every target's answers stale. */
let entry: string | null | undefined
export function forgetGame() {
  arts.value = {}
  layers.value = {}
  fits.value = {}
}
ipc.on('play-list', (_e: unknown, l: { targets?: Machine[]; file?: string | null }) => {
  if (!l?.targets) return
  machines.value = l.targets
  const again = entry !== undefined && (l.file ?? null) !== entry
  entry = l.file ?? null
  if (!again) return
  forgetGame()
  if (picked.value) { loadLayers(picked.value); loadArt(picked.value) } // what's showing, read for the new game
})

/** Each target's art, made once a session (Molten makes it in a fraction of a second). */
export const arts = state<Record<string, Art | 'loading'>>({})
export async function loadArt(id: string, again = false) {
  if (!again && arts.value[id]) return
  arts.value = { ...arts.value, [id]: 'loading' }
  const a = await ipc.invoke('art-get', id)
  arts.value = { ...arts.value, [id]: a }
}

/** A section as the game wrote it: `target gbc`, or a shared `where` one. */
const sectionName = (x: string) => (x.startsWith('where ') ? `a shared \`${x}\` section` : `\`target ${x}\``)
/** Whether the open game reaches a machine. It's the game's own answer, kept apart from what KEEL has proven of the
 *  machine: a machine KEEL builds for still gets nothing of a game with no section for its cut. Null with no game. */
export function gameReach(m: Machine): { ok: boolean; short: string; long: string } | null {
  if (m.sections === null) return null
  if (!m.section) return { ok: true, short: 'This game: goes as written', long: 'This game goes to it as written. Machines this big need no section of their own.' }
  if (m.noBlock) return {
    ok: false,
    short: `This game: not cut for ${m.era} machines yet`,
    long: `This game isn't cut for ${m.era} machines yet, so nothing of it reaches ${m.label}. Add a \`target ${m.section}\` section, or \`target ${m.id}\` for ${m.label} alone.`,
  }
  return { ok: true, short: 'This game: cut for it', long: `This game is cut for it by ${m.sections.map(sectionName).join(' and ')}.` }
}
/** What KEEL can do for the machine, whatever game is open: its builder, its tools, and the proof from KEEL's own tests. */
export function machineStand(m: Machine): { builds: string; proof: string | null } {
  const builds = m.locked ? 'Needs its private pack to build'
    : m.why === 'No builder yet' ? 'KEEL has no builder for it yet'
    : m.need.length ? `KEEL builds for it once ${m.need.map((x) => x.name).join(' and ')} ${m.need.length > 1 ? 'are' : 'is'} installed`
    : m.elsewhere ? 'KEEL builds for it on the PC'
    : m.ready || m.noBlock ? 'KEEL builds for it on this computer'
    : m.why
  return { builds, proof: m.proven[0] ?? null }
}

/** The 8 and 16-bit and early 3D classes are the ones art rules are written for so far. */
export const hasPictures = (cls: string) => cls === 'tiles-8' || cls === 'early-3d' || cls === 'fixed-gpu' || cls === 'early-shaders'
export const classLabel: Record<string, string> = {
  'tiles-8': '8-bit tiles', 'tiles-16': '16-bit tiles', 'early-3d': 'Early 3D', 'fixed-gpu': 'Fixed GPU', 'early-shaders': 'Early shaders', 'modern-gpu': 'Modern GPU', browser: 'Browser',
}

// Target setup: what the machine forces, the game's sections for its class and for it alone, and what the build uses.
export type Field = { name: string; value: string; line: number; col: number }
export type Fix = { path: string; kind: string; value?: string; line: number; endLine: number; fields: Field[] }
export type Piece = { kind: string; name: string; line: number }
export type Section = { name: string; class?: string; classes: string[]; machine?: string; module: string; file: string; shared: boolean; line: number; fixes: Fix[]; pieces: Piece[]; layer: 'class' | 'machine' }
export type Final = Fix & { from: string; layer: 'class' | 'machine'; file: string; shared: boolean; over: { from: string; fields: Field[]; line: number; file: string } | null }
export type Cls = { id: string; label: string; section?: string; numbers: string; art: string; generate: string }
export type Profile = { file: string; budgets: Record<string, number>; art: Art['art'] | null; generate: string; forms: string[]; route: string; judgedOn: string[]; maxBytes: number | null; toolchain: { name: string; version?: string; host?: string } | null }
export type Game = { entry: string; name: string; applied: Section[]; final: Final[]; fresh: boolean; others: string[]; error?: string }
export type Layers = { target: Machine; forced: { cls: Cls | null; profile: Profile | null }; game: Game | null; error?: string }
export type Limit = { name: string; used: number | null; budget: number; room?: number; how: string; note?: string }
export type Fit = { target: string; unit: string; limits: Limit[]; kept: unknown[]; lowered: unknown[]; dropped: unknown[]; error?: string }

export const layers = state<Record<string, Layers | 'loading'>>({})
export async function loadLayers(id: string, again = false) {
  if (!again && layers.value[id]) return
  layers.value = { ...layers.value, [id]: 'loading' }
  const l = await ipc.invoke('setup-layers', id)
  layers.value = { ...layers.value, [id]: l }
}
/** Budgets as a build measured them. Checking builds with the target's toolchain, so it runs only when asked. */
export const fits = state<Record<string, Fit | 'loading'>>({})
export async function checkFit(id: string, token?: string) {
  const key = token ? `${id}@${token}` : id
  fits.value = { ...fits.value, [key]: 'loading' }
  const f = await ipc.invoke('setup-fit', id, token)
  fits.value = { ...fits.value, [key]: f }
}

/** The source view: a file of the game and the line to show. */
export const source = state<{ file: string; line: number; at: number } | null>(null)
/** Opens a file at a line in the Source panel, or in another that shows source, such as Code. */
export function showSource(file: string, line: number, panel = 'Source') {
  source.value = { file, line, at: Date.now() }
  revealPanel(panel)
}
