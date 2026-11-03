// The Data panel: a project's rows table, read straight from its file. [private]
import { onMount, untrack } from 'weft'
import type { Panel } from '../Dock'
import { nodeRequire } from '../store'
import { sampleTable } from '../kit/sample'
import { openTableFile, type TableSource } from '../kit/table-file'
import { VirtualTable } from '../kit/VirtualTable'
import { core } from '../core'
import { Empty, samples } from '../samples'

const env = (nodeRequire('node:process') as NodeJS.Process).env

// The window state of a profiling run: only when the shell is started with KEEL_PERF=1.
if (env.KEEL_PERF === '1') import('../kit/probe').then((p) => p.install())

/** The open project's table if it has one, else a small generated sample with samples on, else nothing. */
function open(project: string): { source: TableSource; sample: boolean; name: string } | null {
  const name = env.KEEL_TABLE || 'rows'
  if (project) {
    const path = nodeRequire('node:path')
    const file = path.join(project, '.keel', 'local', 'tables', `${name}.table`)
    try {
      if (nodeRequire('node:fs').existsSync(file)) return { source: openTableFile(nodeRequire('node:fs'), file), sample: false, name }
    } catch (e) {
      console.warn(`Data: can't read ${file}`, e) // falls back to the sample below
    }
  }
  return samples ? { source: sampleTable(), sample: true, name } : null
}

/** One project's table. It opens again when another project opens. */
function Data() {
  return <>{[core.value.project || env.KEEL_PROJECT || ''].map((project) => <TableOf key={project} project={project} />)}</>
}

function TableOf(props: { project: string }) {
  const found = open(untrack(() => props.project)) // keyed by project, so a new one gets a new table
  if (!found) return <Empty what="No data yet." then="The game's tables show here once it writes some." />
  const { source, sample, name } = found
  onMount(() => () => source.close())
  return (
    <div class="fill col">
      <div class="vt-bar">
        <b>{name}</b>
        <span>{source.rows.toLocaleString('en-US')} rows</span>
        <span class="sp" />
        {sample ? <span class="vt-tag">sample</span> : null}
      </div>
      <VirtualTable source={source} />
    </div>
  )
}

export const panels: Panel[] = [
  { name: 'Data', view: () => <Data /> },
]
