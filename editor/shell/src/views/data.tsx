// The Data panel: a project's rows table, read straight from its file. [private]
import { onMount } from 'weft'
import type { Panel } from '../Dock'
import { nodeRequire } from '../store'
import { sampleTable } from '../kit/sample'
import { openTableFile, type TableSource } from '../kit/table-file'
import { VirtualTable } from '../kit/VirtualTable'

const env = (nodeRequire('node:process') as NodeJS.Process).env

// The window state of a profiling run: only when the shell is started with KEEL_PERF=1.
if (env.KEEL_PERF === '1') import('../kit/probe').then((p) => p.install())

/** The open project's table if it has one, else a small generated sample. Core will say which project is open; until then KEEL_PROJECT does. */
function open(): { source: TableSource; sample: boolean; name: string } {
  const name = env.KEEL_TABLE || 'rows'
  const project = env.KEEL_PROJECT
  if (project) {
    const path = nodeRequire('node:path')
    const file = path.join(project, '.keel', 'local', 'tables', `${name}.table`)
    try {
      if (nodeRequire('node:fs').existsSync(file)) return { source: openTableFile(nodeRequire('node:fs'), file), sample: false, name }
    } catch (e) {
      console.warn(`Data: can't read ${file}`, e) // falls back to the sample below
    }
  }
  return { source: sampleTable(), sample: true, name }
}

function Data() {
  const { source, sample, name } = open()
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
