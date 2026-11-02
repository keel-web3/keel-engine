// Per-user settings, kept in Electron's userData. Project settings live in the project. [private]
import { showDialog } from './Dialog'
import { openWindows } from './Dock'
import { ipc } from './store'

const read = () => ipc.sendSync('settings-get') as { customCursors?: boolean }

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
  const yes = await showDialog({
    title: 'Settings',
    height: 150,
    body: () => <label class="dlg-check"><input type="checkbox" role="switch" ref={box} checked={on} data-testid="custom-cursors" onChange={(e: Event) => { on = (e.currentTarget as HTMLInputElement).checked }} />Custom cursors</label>,
  })
  if (!yes) return
  ipc.send('settings-set', { customCursors: on })
  applyCursors(on)
}
