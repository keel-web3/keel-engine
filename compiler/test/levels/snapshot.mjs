// `molten snapshot --level L` (sprint/check-fixes): the game started on L gives what a build of it whose `level` line
// names L gives, frame for frame. run.mjs calls this with its check(). The game is examples/skirmish.
import { spawnSync } from 'node:child_process'
import { cpSync, mkdirSync, readFileSync, renameSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

export default async function levelSnapshot({ bin, scratch, check, compiler }) {
  const dir = join(scratch, 'level-snapshot')
  const game = join(dir, 'game')
  const named = join(dir, 'named')
  mkdirSync(dir, { recursive: true })
  cpSync(join(compiler, 'examples/skirmish'), game, { recursive: true })
  const env = { ...process.env, MOLTEN_PATH: '', KEEL_CATALOG: '' }
  const run = (cwd, ...a) => spawnSync(bin, a, { encoding: 'utf8', cwd, env })
  const json = (r) => { try { return JSON.parse(r.stdout) } catch { return null } }

  // other.level.json is skirmish's level with a unit moved, a tower gone and a unit added, chunks and all.
  cpSync(join(game, 'skirmish.level.json'), join(game, 'other.level.json'))
  cpSync(join(game, 'skirmish.chunks'), join(game, 'other.chunks'), { recursive: true })
  const ops = [
    { op: 'move', kind: 'Unit', key: 1, at: [12, 9.5] },
    { op: 'delete', kind: 'Tower', key: 10 },
    { op: 'place', kind: 'Unit', key: 3, owner: 2, at: [40, 30], fields: { hp_max: 20 } },
  ]
  const edited = ops.map((op) => json(run(game, 'level', 'edit', 'other.level.json', JSON.stringify(op), '--entry', 'skirmish.mol', '--json'))?.ok === true)
  check('level snapshot: the other level is skirmish\'s, edited', edited.every(Boolean), JSON.stringify(edited))

  // The same game in its own folder, its `level` line naming other.level.json.
  cpSync(game, named, { recursive: true })
  const entry = readFileSync(join(named, 'skirmish.mol'), 'utf8')
  writeFileSync(join(named, 'skirmish.mol'), entry.replace('level "skirmish.level.json"', 'level "other.level.json"'))

  for (const frame of ['0', '30']) {
    const started = json(run(game, 'snapshot', 'skirmish.mol', '--frame', frame, '--level', 'other.level.json', '--json'))
    const built = json(run(named, 'snapshot', 'skirmish.mol', '--frame', frame, '--json'))
    const plain = json(run(game, 'snapshot', 'skirmish.mol', '--frame', frame, '--json'))
    check(`level snapshot: --level gives frame ${frame} of a build whose level line names it`, started?.digest && JSON.stringify(started) === JSON.stringify(built), JSON.stringify([started?.digest, built?.digest]))
    check(`level snapshot: and not the game's own level at frame ${frame}`, plain?.digest && plain.digest !== started?.digest, JSON.stringify([plain?.digest, started?.digest]))
  }
  // A level path is the command line's, from where molten runs.
  const fromAbove = json(run(dir, 'snapshot', 'game/skirmish.mol', '--frame', '30', '--level', 'game/other.level.json', '--json'))
  const built = json(run(named, 'snapshot', 'skirmish.mol', '--frame', '30', '--json'))
  check('level snapshot: --level is a path from where molten runs', fromAbove?.digest && fromAbove.digest === built?.digest, JSON.stringify([fromAbove?.digest, built?.digest]))

  const missing = json(run(game, 'snapshot', 'skirmish.mol', '--level', 'nowhere.level.json', '--json'))
  check('level snapshot: a level that isn\'t there is MOL0801', missing?.diagnostics?.[0]?.code === 'MOL0801', JSON.stringify(missing))
  const broken = join(game, 'broken.level.json')
  writeFileSync(broken, '{"schema": "molten-level@1", "size": [64, 64], "things": [{"kind": "Nothing", "key": 1, "at": [1, 1]}]}\n')
  const bad = json(run(game, 'snapshot', 'skirmish.mol', '--level', 'broken.level.json', '--json'))
  check('level snapshot: the level is checked against the game, as a build would', bad?.ok === false && bad.diagnostics?.some((d) => d.code === 'MOL0802'), JSON.stringify(bad).slice(0, 600))

  const plainGame = join(dir, 'plain')
  mkdirSync(plainGame, { recursive: true })
  writeFileSync(join(plainGame, 'tick.mol'), 'module tick\n\nkind Clock {\n  key id: u32\n  var t: i32 = 0\n  rule count {\n    t = min(1000, t + 1)\n  }\n}\n')
  renameSync(join(game, 'other.level.json'), join(plainGame, 'other.level.json'))
  const none = run(plainGame, 'snapshot', 'tick.mol', '--level', 'other.level.json', '--json')
  check('level snapshot: a game with no `level` line refuses --level', none.status !== 0 && json(none)?.diagnostics?.[0]?.message?.includes('no `level` line'), none.stdout.slice(0, 400))
}
