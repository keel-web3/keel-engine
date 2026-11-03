// The mockup's sample panels. A real project never sees them: only KEEL_SAMPLES=1 (the tests and design work) turns
// them on. Without it, a panel that has nothing of the project's to show says so. [private]
import { nodeRequire } from './store'

export const samples = (nodeRequire('node:process') as NodeJS.Process).env.KEEL_SAMPLES === '1'

/** What a panel shows when the project has nothing for it yet. */
export function Empty({ what, then }: { what: string; then?: string }) {
  return (
    <div class="empty-panel" data-testid="empty-panel">
      <p>{what}</p>
      {then && <p class="dim3">{then}</p>}
    </div>
  )
}

/** The panels that still show the mockup's data, and what each says for a real project instead. */
export const emptyOf: Record<string, { what: string; then?: string }> = {
  'Flow': { what: 'Your game\'s rules will show here as a flow.', then: 'This view doesn\'t read projects yet. The code is in Targets › Source.' },
  'Code': { what: 'Your game\'s code will show here.', then: 'For now, Targets › Source shows each file of the game.' },
  'Parts': { what: 'No recipes yet.', then: 'A recipe\'s parts will show here once the game has one.' },
  'Model': { what: 'No model yet.', then: 'Pick a recipe to see what it builds.' },
  'This object': { what: 'Nothing picked.' },
  'Test ladder': { what: 'No tests yet.', then: 'Tests the game writes will show here.' },
  'Run': { what: 'No test run yet.' },
  'Why it failed': { what: 'Nothing has failed.' },
  'What survives': { what: 'Nothing to compare yet.', then: 'What each machine keeps of the game will show here once it has target sections.' },
  // Developer mode's mockup views.
  'Agents': { what: 'No agents are working on this project.' },
  'Work': { what: 'No agent work yet.' },
  'Allowed': { what: 'No agent permissions set.' },
  'Shared view': { what: 'No one else is in this project.' },
  'Checkpoints': { what: 'No checkpoints yet.' },
  'Memory': { what: 'Nothing remembered yet.' },
  'Bridge': { what: 'No bridge connected.' },
  'Plan': { what: 'No plan yet.' },
}
