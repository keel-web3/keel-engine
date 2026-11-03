import type { Panel } from '../Dock'
import { MachineArt, artHead } from './targets/art'
import { Grid } from './targets/grid'
import { Survives, survivesHead } from './targets/survives'

export const panels: Panel[] = [
  { name: 'Targets', view: () => <Grid /> },
  { name: 'Machine art', view: () => <MachineArt />, head: artHead },
  { name: 'What survives', view: () => <Survives />, head: survivesHead },
]
