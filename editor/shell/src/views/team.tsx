import type { Panel } from '../Dock'

export const panels: Panel[] = [
  { name: 'Shared view', view: () => <div class="pb" /> },
  { name: 'Checkpoints', view: () => <div class="pb" /> },
  { name: 'Memory', view: () => <div class="pb" /> },
  { name: 'Bridge', view: () => <div class="pb" /> },
]
