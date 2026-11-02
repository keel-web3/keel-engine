import type { Panel } from '../Dock'
import './plan/plan.css'
import { LAYERS, SPRINTS } from './plan/data'

function Plan() {
  return (
    <div class="pb" style={{ background: 'var(--page)' }}>
      <div class="pw">
        <div style={{ display: 'grid', gap: '10px' }}>
          <span class="mocknote">THE RECOMMENDATION</span>
          <h1>Native where it counts. Electron for the panels, in Weft and Warp.</h1>
          <p>The engine, viewport, compiler and scene data run as <b>native C++</b>. Electron only draws the panels around them. The panels should look like a tool, not a website, so they stay docked and dense.</p>
        </div>
        <div>
          <h2>What runs where</h2>
          <div class="stack">
            {LAYERS.map(([a, b, c]) => <div class="lyr" key={a}><b>{a}</b><span>{b}</span><em class="ac">{c}</em></div>)}
          </div>
        </div>
        <div style={{ display: 'grid', gap: '8px' }}>
          <h2>Will Electron be judged?</h2>
          <p>By some engine people, yes. Most people judge slow apps. So speed targets are hard gates in every sprint, and the first week tests Weft against Qt on feel. <b>Colours and spacing are plain data</b> and panels are thin, so the shell can be swapped later without touching the engine.</p>
          <p><b>The bigger risk is Weft.</b> It's version 0.0.0, and Warp has no docking, tree, big table or node graph yet. In the evals, React, Solid and Weft all passed every hidden test, so it isn't cheaper for agents yet. If Weft misses the first test, React can sit on Warp's core and keep the same look.</p>
        </div>
        <div>
          <h2>Sprints</h2>
          <div class="scroll">
            <table class="tbl">
              <thead><tr><th></th><th>Sprint</th><th>Gate</th></tr></thead>
              <tbody>{SPRINTS.map((s) => <tr key={s[0]}><td>{s[0]}</td><td>{s[1]}</td><td>{s[2]}</td></tr>)}</tbody>
            </table>
          </div>
        </div>
      </div>
    </div>
  )
}

export const panels: Panel[] = [{ name: 'Plan', view: () => <Plan /> }]
