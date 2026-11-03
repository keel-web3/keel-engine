// Per-user settings, kept in Electron's userData. Project settings live in the project. [private]
import { showDialog } from './Dialog'
import { openWindows } from './Dock'
import { developer, go, shownViews, view } from './nav'
import { ipc } from './store'

const read = () => ipc.sendSync('settings-get') as { customCursors?: boolean; developer?: boolean }
developer.value = read().developer === true

/** Off shows the system's cursors everywhere, in every window and over the native picture. */
export function applyCursors(on = read().customCursors !== false) {
  for (const w of openWindows()) {
    if (on) delete w.document.documentElement.dataset.cursors
    else w.document.documentElement.dataset.cursors = 'system'
  }
}

export async function openSettings() {
  let box: HTMLInputElement | undefined
  let on = read().customCursors !== false
  let dev = developer.value
  const yes = await showDialog({
    title: 'Settings',
    height: 190,
    body: () => (
      <>
        <label class="dlg-check"><input type="checkbox" role="switch" ref={box} checked={on} data-testid="custom-cursors" onChange={(e: Event) => { on = (e.currentTarget as HTMLInputElement).checked }} />Custom cursors</label>
        <label class="dlg-check" title="Shows the views for working on KEEL itself: agents, team, plan and work"><input type="checkbox" role="switch" checked={dev} data-testid="developer-mode" onChange={(e: Event) => { dev = (e.currentTarget as HTMLInputElement).checked }} />Developer mode</label>
      </>
    ),
  })
  if (!yes) return
  ipc.send('settings-set', { customCursors: on, developer: dev })
  applyCursors(on)
  developer.value = dev
  if (!shownViews.value.includes(view.value)) go('scene')
}
