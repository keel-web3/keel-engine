// Every panel in the shell. [private]
import type { Panel } from './Dock'
import { panels as agents } from './views/agents'
import { panels as data } from './views/data'
import { panels as flow } from './views/flow'
import { panels as plan } from './views/plan'
import { panels as recipe } from './views/recipe'
import { panels as scene } from './views/scene'
import { panels as targets } from './views/targets'
import { panels as team } from './views/team'
import { panels as tests } from './views/tests'
import { panels as work } from './views/work'

export const allPanels: Panel[] = [...scene, ...flow, ...recipe, ...targets, ...tests, ...agents, ...team, ...plan, ...work, ...data]
export const panelNames = () => allPanels.map((p) => p.name)
