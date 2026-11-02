import type { Panel } from '../Dock'
import { Viewport } from '../Viewport'

export const panels: Panel[] = [
  { name: 'Viewport', view: () => <Viewport /> },
  { name: 'Scene', view: () => <div class="pb" /> },
  { name: 'Inspector', view: () => <div class="pb" /> },
  { name: 'Replay', view: () => <div class="pb" /> },
]
