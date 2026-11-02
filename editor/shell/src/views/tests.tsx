import type { Panel } from '../Dock'

export const panels: Panel[] = [
  { name: 'Test ladder', view: () => <div class="pb" /> },
  { name: 'Run', view: () => <div class="pb" /> },
  { name: 'Why it failed', view: () => <div class="pb" /> },
]
