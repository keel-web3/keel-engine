// Data tables (M21): `from`, `molten table`, the object editor's edit ops and a derived kind's tunables. run.mjs calls
// this with its check(); each part says what it proves.
import { spawnSync } from 'node:child_process'
import { copyFileSync, cpSync, existsSync, mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { compare } from './compare.mjs'

export default async function tables({ bin, scratch, check, compiler, here }) {
  const root = join(scratch, 'tables')
  rmSync(root, { recursive: true, force: true })
  mkdirSync(root, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '' }
  const run = (...a) => spawnSync(bin, a, { encoding: 'utf8', cwd: compiler, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }
  const dir = join(here, 'tables')

  // --- Stage 1: `from` is written out before anything is checked, so a derived kind builds as the hand copy does. ---
  {
    const from = join(dir, 'from/game.mol'), hand = join(dir, 'hand/game.mol')
    check('from: the game and its hand copy check clean, shared and on the GBC', [from, hand].every((f) => run('check', f, '--json').status === 0 && run('check', f, '--target', 'gbc', '--json').status === 0), run('check', from, '--json').stdout.slice(0, 400))
    check('from: fmt keeps `from` and the override lines as written', run('fmt', from, '--check').status === 0)
    const outline = run('outline', 'Medic', from).stdout
    check('from: outline shows the kind written out: inherited, overridden and replaced members', outline.startsWith('kind Medic from Marine\n') && outline.includes('var hp: u8 = 30 * 2') && outline.includes('var speed: f64 = UNIT_SPEED * (1.5 + UNIT_SPEED)') && outline.includes('let worth = f64(hp) * 2.0'), outline)
    const results = compare(bin, join(dir, 'from'), join(dir, 'hand'), join(root, 'identity'))
    for (const r of results) {
      check(`from: ${r.build} builds both copies`, r.built, r.why)
      check(`from: ${r.build} is the hand copy's bytes, but for where each line was written`, r.built && r.differ.length === 0 && r.files > 0, JSON.stringify(r))
    }
    check('from: the GBC cut\'s C is the hand copy\'s, byte for byte', results.find((r) => r.build === 'gbc --c-only')?.provenance.length === 0)
    const rec = join(dir, 'recipe.mol')
    const parts = (name) => json(run('parts', name, rec, '--seed', '3', '--json'))?.parts?.map((p) => [p.path, p.digest, p.parent, p.tags.join()].join(':')).join(' ')
    check('from: a recipe from another makes the hand copy\'s parts', run('check', rec, '--json').status === 0 && parts('big_box') && parts('big_box') === parts('hand_box') && parts('big_box') !== parts('box'), [parts('big_box'), parts('hand_box')].join(' | '))
    const mm = join(dir, 'mm/game.mol')
    check('from: a base in a used module, its names read where it was written, and a state from a state', run('check', mm, '--json').status === 0 && run('outline', 'Marine', mm).stdout.includes('var hp: u8 = BASE_HP + BONUS') && run('outline', 'replay', mm).stdout.includes('var turns: u32 = 5'), run('check', mm, '--json').stdout.slice(0, 300))
  }

}
