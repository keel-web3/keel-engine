import type { Panel } from '../Dock'
import { Grid } from './targets/grid'
import { Survives, survivesHead } from './targets/survives'

export const panels: Panel[] = [
  { name: 'Targets', view: () => <Grid /> },
  { name: 'What survives', view: () => <Survives />, head: survivesHead },
]
