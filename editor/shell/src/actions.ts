// The one action table. Menus, tooltips, shortcuts and the palette all read it, so they can't disagree. [private]
import { effect } from 'weft'
import { askText, confirmDialog } from './Dialog'
import { dockHooks, openWindows } from './Dock'
import { flushLayouts, deleteWorkspace, openWorkspace, resetLayouts, saveWorkspace, workspaceName, workspaces } from './workspace'
import { redo, undo } from './core'
import { openPalette } from './Palette'
import { go, shownViews, views } from './nav'
import { openSettings } from './settings'
import { examples, findGames, loadExamples, loadStart, newProject, openExample } from './Start'
import { busy, startBuild, startPlay, stepOnce, stopPlay, toggleBig, togglePause } from './Play'
import { ipc, overlay, setOverlay, status } from './store'
import { shapeActions } from './views/scene/shapes'

export type Os = 'mac' | 'win' | 'lin'
export const os = () => document.documentElement.dataset.os as Os
type PerOs<T> = Record<Os, T>

export type Action = {
  id: string
  label: string | PerOs<string>
  /** First is the one shown. The rest also work. A bare key like `1` works only outside text fields. */
  keys?: PerOs<string[]>
  run: () => void
  /** Shows as a view in the palette rather than a command. */
  view?: boolean
}

const mod = (k: string): PerOs<string[]> => ({ mac: [`Cmd+${k}`], win: [`Ctrl+${k}`], lin: [`Ctrl+${k}`] })
const bare = (k: string): PerOs<string[]> => ({ mac: [k], win: [k], lin: [k] })

async function openProject() {
  const pick = await ipc.invoke('project-pick')
  if (!pick) return
  if (!pick.scene && !pick.molten && !(await confirmDialog('Open project', "This folder has no molten.json. Open it as a project anyway?", 'Open'))) return
  await flushLayouts()
  await ipc.invoke('project-open', pick.dir)
}

async function closeProject() {
  await flushLayouts()
  await ipc.invoke('project-close')
  loadStart()
}

async function saveProjectAs() {
  await flushLayouts()
  const r = await ipc.invoke('project-save-as')
  if (r?.error) status.value = r.error
}

async function saveNamed() {
  const name = await askText('Save workspace', 'Name', workspaceName)
  if (name) saveWorkspace(name).catch((e) => { status.value = e.message })
}

let keyed: Window | null = null // the window a shortcut came from

/** Text fields keep their own undo for what's being typed. A settled number field leaves it to the project. */
function typing() {
  for (const w of keyed ? [keyed] : openWindows()) {
    const el = w.document.activeElement as HTMLElement | null
    if ((keyed || w.document.hasFocus()) && el?.matches('input:not([type=checkbox]),textarea') && !(el.classList.contains('num') && !el.dataset.dirty)) return w.document
  }
  return null
}
const edit = (name: 'undo' | 'redo', run: () => void) => () => {
  const doc = typing()
  if (doc) doc.execCommand(name)
  else run()
}

export const actions: Action[] = [
  { id: 'file.new', label: 'New project…', keys: mod('N'), run: () => { newProject() } },
  { id: 'file.open', label: 'Open project…', keys: mod('O'), run: openProject },
  { id: 'file.close', label: 'Close project', run: closeProject },
  { id: 'file.games', label: 'Find KEEL\'s games folder…', run: () => { findGames() } },
  { id: 'file.saveAs', label: 'Save project as…', keys: mod('Shift+S'), run: saveProjectAs },
  { id: 'file.reveal', label: { mac: 'Reveal in Finder', win: 'Show in Explorer', lin: 'Open containing folder' }, run: () => ipc.send('project-reveal') },
  { id: 'settings', label: 'Settings…', keys: mod(','), run: openSettings },
  { id: 'edit.undo', label: 'Undo', keys: mod('Z'), run: edit('undo', undo) },
  { id: 'edit.redo', label: 'Redo', keys: { mac: ['Cmd+Shift+Z'], win: ['Ctrl+Y', 'Ctrl+Shift+Z'], lin: ['Ctrl+Shift+Z', 'Ctrl+Y'] }, run: edit('redo', redo) },
  { id: 'palette', label: 'Command palette', keys: mod('K'), run: openPalette },
  { id: 'scene.overlay', label: 'Toggle overlay', keys: mod('Shift+O'), run: () => setOverlay(!overlay.value) },
  { id: 'build.play', label: 'Play', keys: mod('P'), run: () => { busy() ? stopPlay() : startPlay() } },
  { id: 'build.pause', label: 'Pause', keys: mod('Shift+P'), run: togglePause },
  { id: 'build.step', label: 'Step one tick', keys: mod('Alt+P'), run: stepOnce },
  { id: 'build.build', label: 'Build and open', keys: mod('B'), run: () => { startBuild() } },
  { id: 'build.maximize', label: 'Maximize the game', run: () => toggleBig() },
  { id: 'build.tests', label: 'Run affected tests', run: () => go('tests') },
  { id: 'agents.open', label: 'Open agents', run: () => go('agents') },
  { id: 'window.save', label: 'Save workspace…', run: saveNamed },
  { id: 'window.reset', label: 'Reset to default', run: resetLayouts },
  { id: 'help.plan', label: 'Plan', run: () => go('plan') },
  ...shapeActions,
  ...views.map((v, i): Action => ({ id: `view.${v}`, label: v[0].toUpperCase() + v.slice(1), keys: bare(String(i + 1)), run: () => go(v), view: true })),
]

const byId = new Map(actions.map((a) => [a.id, a]))
export const action = (id: string) => byId.get(id)!
export const labelOf = (a: Action, on = os()) => (typeof a.label === 'string' ? a.label : a.label[on])
export const keysOf = (a: Action, on = os()) => a.keys?.[on] ?? []

/** Workspaces come and go with the project, so they join the table here. */
export const workspaceActions = (): Action[] => workspaces.value.flatMap((name) => [
  { id: `workspace.open:${name}`, label: `Workspace: ${name}`, run: () => { openWorkspace(name).catch((e) => { status.value = e.message }) } },
  { id: `workspace.delete:${name}`, label: `Delete workspace: ${name}`, run: () => { deleteWorkspace(name).catch((e) => { status.value = e.message }) } },
])
/** Each example Molten lists, to open from its own folder. */
export const exampleActions = (): Action[] => (examples.value ?? []).map((x) => ({ id: `file.example:${x.id}`, label: x.title, run: () => { openExample(x) } }))
export function runAction(id: string) {
  (byId.get(id) ?? workspaceActions().find((a) => a.id === id) ?? exampleActions().find((a) => a.id === id))?.run()
}

const symbols: Record<string, string> = { Cmd: '⌘', Shift: '⇧', Alt: '⌥', Ctrl: '⌃' }
/** Symbols on Mac, in Mac's order. Words elsewhere. */
export function showKey(key: string, on = os()) {
  if (on !== 'mac') return key
  const parts = key.split('+')
  const last = parts.pop()!
  return ['Ctrl', 'Alt', 'Shift', 'Cmd'].filter((m) => parts.includes(m)).map((m) => symbols[m]).join('') + last
}
export const shortcut = (id: string) => { const k = keysOf(action(id))[0]; return k ? showKey(k) : '' }
export function tip(id: string) {
  const a = action(id), k = shortcut(id)
  return k ? `${labelOf(a)} (${k})` : labelOf(a)
}

/** What a menu item sends to the main process. Bare keys stay out of menus, or typing a digit in a field would fire them. */
const item = (a: Action) => {
  const key = keysOf(a)[0]
  return { id: a.id, label: labelOf(a), ...(key?.includes('+') ? { accelerator: key } : {}) }
}
const line = { type: 'separator' }

const openExampleMenu = (it: (id: string) => any) => {
  const list = exampleActions().map(item)
  return { label: 'Open Example', submenu: [...(list.length ? list : [{ label: 'No examples found', enabled: false }]), line, it('file.games')] }
}

export function menuTemplate(on = os()) {
  const it = (id: string) => item(action(id))
  const mac = on === 'mac'
  return [
    ...(mac ? [{ label: 'KEEL', submenu: [{ role: 'about' }, line, it('settings'), line, { role: 'hide' }, { role: 'hideOthers' }, { role: 'unhide' }, line, { role: 'quit' }] }] : []),
    { label: 'File', submenu: [it('file.new'), it('file.open'), openExampleMenu(it), it('file.close'), line, it('file.saveAs'), it('file.reveal'), line, ...(on === 'win' ? [it('settings'), line] : []), { role: mac ? 'close' : 'quit' }] },
    { label: 'Edit', submenu: [it('edit.undo'), it('edit.redo'), line, { role: 'cut' }, { role: 'copy' }, { role: 'paste' }, { role: 'selectAll' }, ...(on === 'lin' ? [line, it('settings')] : [])] },
    { label: 'Scene', submenu: [it('scene.overlay'), line, { label: 'Add shape', submenu: shapeActions.map((a) => it(a.id)) }] },
    { label: 'Build', submenu: [it('build.play'), it('build.pause'), it('build.step'), it('build.build'), it('build.maximize'), it('build.tests')] },
    { label: 'Agents', submenu: [it('agents.open')] },
    { label: 'Window', submenu: [
      { role: 'minimize' }, { role: 'togglefullscreen' }, line,
      ...shownViews.value.map((v) => it(`view.${v}`)), line,
      it('window.save'), ...workspaceActions().map(item), it('window.reset'),
    ] },
    { label: 'Help', submenu: [it('palette'), it('help.plan')] },
  ]
}

function matches(e: KeyboardEvent, key: string) {
  const parts = key.split('+'), last = parts.pop()!
  if (e.key.toLowerCase() !== last.toLowerCase()) return false
  return e.metaKey === parts.includes('Cmd') && e.ctrlKey === parts.includes('Ctrl') && e.shiftKey === parts.includes('Shift') && e.altKey === parts.includes('Alt')
}

/**
 * Handles every shortcut in a window. Taking the key here means the menu's own accelerator doesn't also fire, and the
 * extra keys for an action, which a menu can't show, work too.
 */
export function bindKeys(win: Window) {
  win.addEventListener('keydown', (e) => {
    const text = (e.target as HTMLElement)?.matches?.('input,textarea')
    for (const a of actions) {
      const key = keysOf(a).find((k) => matches(e, k))
      if (!key || (text && !key.includes('+'))) continue
      e.preventDefault()
      keyed = win
      a.run()
      keyed = null
      return
    }
  })
}

export function startActions() {
  bindKeys(window)
  dockHooks.float = bindKeys
  ipc.on('command', (_e: unknown, id: string) => runAction(id))
  loadExamples() // for File › Open Example
  effect(() => { ipc.send('menu-set', menuTemplate()) })
}
