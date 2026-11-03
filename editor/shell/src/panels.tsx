// Every panel in the shell. [private]
import type { Panel } from './Dock'
import { Empty, emptyOf, samples } from './samples'
import { ProjectCode, ProjectFlow } from './views/project'
import { sourceHead } from './views/targets/source'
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

// Panels that read the project itself in place of the mockup's.
const project: Record<string, Panel> = {
  Flow: { name: 'Flow', view: () => <ProjectFlow />, head: () => <span class="st live">from molten lsp</span> },
  Code: { name: 'Code', view: () => <ProjectCode />, head: sourceHead },
}

/** A panel still drawn from the mockup's data reads the project, or shows an empty state, unless samples are on. */
const real = (p: Panel): Panel => {
  if (samples) return p
  if (project[p.name]) return project[p.name]
  const e = emptyOf[p.name]
  return e ? { name: p.name, view: () => <Empty what={e.what} then={e.then} /> } : p
}

export const allPanels: Panel[] = [...scene, ...flow, ...recipe, ...targets, ...tests, ...agents, ...team, ...plan, ...work, ...data].map(real)
export const panelNames = () => allPanels.map((p) => p.name)
