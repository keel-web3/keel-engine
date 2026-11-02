import type { Panel } from '../Dock'
import { Ladder, ladderHead } from './tests/ladder'
import { Run, runHead } from './tests/run'
import { Why } from './tests/why'

export const panels: Panel[] = [
  { name: 'Test ladder', view: () => <Ladder />, head: ladderHead },
  { name: 'Run', view: () => <Run />, head: runHead },
  { name: 'Why it failed', view: () => <Why /> },
]
