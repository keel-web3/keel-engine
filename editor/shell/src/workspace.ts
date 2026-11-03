// Saves layouts through Core: one per view, automatically, plus named workspaces. [private]
import { state } from 'weft'
import { call, onCoreEvent, onCoreReady } from './core'
import { applyWorkspace, dockHooks, layoutState, loadLayouts, resetLayouts, type SavedFloat } from './Dock'
import { views, view } from './nav'
import { status } from './store'

const AUTO = 'view-'
const FLOATS = 'view-floats'
const WAIT = 250
const VERSION = 1

export const workspaces = state<string[]>([])
let live = false, timer: ReturnType<typeof setTimeout> | undefined
const stored = new Map<string, string>() // what Core holds, so only real changes get written

const docs = () => {
  const { trees, floats } = layoutState()
  const out = new Map<string, unknown>(views.map((v) => [AUTO + v, { version: VERSION, view: v, root: trees[v] }]))
  out.set(FLOATS, { version: VERSION, floats })
  return out
}

/** Writes whatever changed. Safe to call any time: a write that fails is tried again next time. */
export async function flushLayouts() {
  clearTimeout(timer)
  if (!live) return
  for (const [name, layout] of docs()) {
    const text = JSON.stringify(layout)
    if (stored.get(name) === text) continue
    try {
      await call('layout.save', { name, layout })
      stored.set(name, text)
    } catch { return }
  }
}

async function names() {
  const all: string[] = (await call('layout.list')).names
  const named = all.filter((n) => !n.startsWith(AUTO))
  if (named.join('\n') !== workspaces.value.join('\n')) workspaces.value = named
  return all
}

/** Restores this project's layouts. A project with none keeps the starting ones. */
async function restore() {
  live = false
  stored.clear()
  const all = await names()
  const trees: Record<string, unknown> = {}
  let floats: SavedFloat[] = []
  for (const name of all.filter((n) => n.startsWith(AUTO))) {
    const saved = (await call('layout.get', { name })).layout
    stored.set(name, JSON.stringify(saved))
    if (name === FLOATS) floats = Array.isArray(saved?.floats) ? saved.floats : []
    else if (saved?.root) trees[saved.view] = saved.root
  }
  loadLayouts(trees, floats)
  live = true
}

export async function saveWorkspace(name: string) {
  const { trees, floats } = layoutState()
  await call('layout.save', { name, layout: { version: VERSION, view: view.value, root: trees[view.value], floats } })
  status.value = `Saved workspace ${name}`
}

export async function openWorkspace(name: string) {
  const w = (await call('layout.get', { name })).layout
  applyWorkspace(w)
  status.value = `Workspace ${name}`
}

export async function deleteWorkspace(name: string) {
  await call('layout.delete', { name })
}

export { resetLayouts }

/** Layout names Core accepts, without the ones the autosave uses. */
export const workspaceName = (n: string) => /^[A-Za-z0-9_ -]+$/.test(n) && !/ $/.test(n) && !n.startsWith(AUTO)

export function startWorkspaces() {
  dockHooks.changed = () => {
    if (!live) return
    clearTimeout(timer)
    timer = setTimeout(flushLayouts, WAIT)
  }
  onCoreReady((fresh) => { (fresh ? restore() : flushLayouts()).catch(() => {}) })
  // Saved layouts only ever change the list here. Nothing outside moves a panel someone is using.
  onCoreEvent((e) => { if (e.method === 'layout.changed' && !e.params.name.startsWith(AUTO)) names().catch(() => {}) })
}
