import type { Panel } from '../Dock'
import { MachineArt, artHead } from './targets/art'
import { Compare, compareHead } from './targets/compare'
import { Grid } from './targets/grid'
import { Pipelines, pipelinesHead } from './targets/pipelines'
import { Setup, setupHead } from './targets/setup'
import { Source, sourceHead } from './targets/source'
import { Support, supportHead } from './targets/support'
import { Survives, survivesHead } from './targets/survives'

export const panels: Panel[] = [
  { name: 'Targets', view: () => <Grid /> },
  { name: 'Setup', view: () => <Setup />, head: setupHead },
  { name: 'Pipelines', view: () => <Pipelines />, head: pipelinesHead },
  { name: 'Support', view: () => <Support />, head: supportHead },
  { name: 'Compare', view: () => <Compare />, head: compareHead },
  { name: 'Machine art', view: () => <MachineArt />, head: artHead },
  { name: 'Source', view: () => <Source />, head: sourceHead },
  { name: 'What survives', view: () => <Survives />, head: survivesHead },
]
