// The renderer's link to Core, through the main process. Panels update only from Core's events. [private]
import { derived, state } from 'weft'
import { ipc, status } from './store'

type Op = { id: number; actor: string; head: number; path: string; before?: unknown; after?: unknown; group: number | null }
type CoreEvent = { method: string; params: any }
type CoreView = { up: boolean; project: string; name: string; title: string; molten: boolean; head: number; error: string }

export class CoreError extends Error {
  constructor(public code: string, message: string) { super(message) }
}

export const core = state<CoreView>({ up: false, project: '', name: '', title: '', molten: false, head: 0, error: '' })
/** The main process has said which project is open, if any. */
export const coreKnown = state(false)
/** The whole state document, as last announced. */
export const doc = state<any>({})
/** `doc.objects`, kept apart so a reader of one object re-runs only when that object changes. */
export const objects = state<Record<string, any>>({})
export const head = state(0)
export const opCount = state(0)
/** Who last changed a path this session. */
export const lastBy = state<Record<string, string>>({})
export const coreLabel = derived(() => (core.value.up ? 'Core connected' : core.value.error ? core.value.error : coreKnown.value && !core.value.project ? 'No project open' : 'Core starting'))

export async function call(method: string, params: Record<string, unknown> = {}) {
  const r = await ipc.invoke('core', method, params)
  if (r.error) throw new CoreError(r.error.code, r.error.message)
  return r.result
}

const listeners = new Set<(e: CoreEvent) => void>()
export function onCoreEvent(fn: (e: CoreEvent) => void) {
  listeners.add(fn)
  return () => { listeners.delete(fn) }
}
const ready = new Set<(fresh: boolean) => void>()
/** Runs each time Core connects. `fresh` is true for a project this window hasn't loaded yet. */
export function onCoreReady(fn: (fresh: boolean) => void) {
  ready.add(fn)
}

/** A new document sharing everything but the path to the change. An absent `after` means the key was deleted. */
function patch(node: any, keys: string[], op: Op): any {
  const out = { ...node }, k = keys[0]
  if (keys.length > 1) out[k] = patch(out[k] ?? {}, keys.slice(1), op)
  else if ('after' in op) out[k] = op.after
  else delete out[k]
  return out
}

function publish(next: any) {
  doc.value = next
  objects.value = next?.objects ?? {}
}

let seen = 0, loaded = ''

function apply(e: CoreEvent) {
  seen++
  if (e.method === 'op.applied') {
    const op: Op = e.params.op
    publish(patch(doc.value, op.path.split('/'), op))
    head.value = op.head
    opCount.value++
    lastBy.set((m) => { m[op.path] = op.actor })
  } else if (e.method === 'history.moved') head.value = e.params.head
  for (const fn of listeners) fn(e)
}

/** Loads until nothing arrived during the load, so an event can't land on a copy about to be replaced. */
async function sync() {
  for (;;) {
    const was = seen
    const [all, digest, stats] = [await call('state.get'), await call('state.digest'), await call('core.stats')]
    if (seen !== was) continue
    publish(all)
    head.value = digest.head
    opCount.value = stats.ops
    return
  }
}

async function changed(_e: unknown, v: CoreView) {
  core.value = v
  coreKnown.value = true
  if (!v.up) return
  const fresh = v.project !== loaded
  try { await sync() } catch { return } // it went down again, and the next connect syncs
  if (fresh) { loaded = v.project; lastBy.value = {} }
  for (const fn of ready) fn(fresh)
}

export function connect() {
  ipc.on('core-event', (_e: unknown, m: CoreEvent) => apply(m))
  ipc.on('core-state', changed)
  ipc.invoke('core-state').then((v: CoreView) => changed(null, v))
}

function report(e: unknown) {
  status.value = e instanceof Error ? e.message : String(e)
}

async function step(kind: 'undo' | 'redo') {
  try {
    const r = await call(`history.${kind}`, { actor: 'you' })
    if (r.conflicts?.length) status.value = `Can't ${kind}: someone else changed it since`
  } catch (e) { report(e) }
}
export const undo = () => step('undo')
export const redo = () => step('redo')

export const edit = (path: string, value: unknown) => call('op.set', { path, value }).catch(report)

/** One drag: every step shares a group, so a single undo takes all of it back. Steps stay in order. */
export function group(label: string) {
  const id: Promise<number> = call('op.group.begin', { label }).then((r) => r.group)
  id.catch(report)
  return {
    set: (path: string, value: unknown) => { id.then((g) => call('op.set', { path, value, group: g })).catch(report) },
    end: () => { id.then((g) => call('op.group.end', { group: g })).catch(report) },
  }
}
