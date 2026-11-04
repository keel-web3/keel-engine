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

  // --- Stage 2: `molten table` (molten-table@1), each value with where it comes from. ---
  {
    const units = join(compiler, 'examples/units/units.mol')
    const t = json(run('table', units, '--json'))
    const kind = (d, name) => d?.kinds?.find((k) => k.name === name)
    const field = (d, k, name) => kind(d, k)?.fields?.find((f) => f.name === name)
    check('table: the example lists its kinds, each with its base, chain and what derives from it', t?.schema === 'molten-table@1' && JSON.stringify(t.kinds.map((k) => k.name)) === '["Barracks","Academy","Soldier","Marine","Firebat","Stim","Plating"]' && kind(t, 'Firebat').from === 'Soldier' && JSON.stringify(kind(t, 'Soldier').derived) === '["Marine","Firebat"]' && kind(t, 'Soldier').from === null, JSON.stringify(t)?.slice(0, 400))
    const hp = field(t, 'Firebat', 'hp')
    check('table: an override says how, line by line, over what it inherits, and works out the value', hp?.origin === 'override' && hp.in === 'Firebat' && JSON.stringify(hp.ops.map((o) => [o.how, o.text])) === '[["mul","hp *= 2"],["clamp","hp in 1..90"]]' && hp.base === 'UNIT_HP' && hp.text === 'clamp(UNIT_HP * 2, 1, 90)' && hp.value === 80 && hp.type === 'u8', JSON.stringify(hp))
    check('table: and the const it reads, with its tunable key and proven range', JSON.stringify(hp?.reads) === '[{"name":"UNIT_HP","key":"units.UNIT_HP","tunable":true,"range":{"low":0,"high":127,"from":"proven"}}]', JSON.stringify(hp?.reads))
    const cost = field(t, 'Marine', 'cost')
    check('table: an inherited value names the kind that wrote it', cost?.origin === 'base' && cost.in === 'Soldier' && cost.value === 50 && JSON.stringify(cost.range) === '{"low":0,"high":65535,"from":"type"}' && field(t, 'Marine', 'hp')?.value === 45, JSON.stringify(cost))
    check('table: a tech link is a field that refers to a kind', field(t, 'Firebat', 'needs')?.refers === 'Academy' && field(t, 'Stim', 'unit')?.refers === 'Marine' && field(t, 'Plating', 'upgrades')?.refers === 'Firebat' && field(t, 'Barracks', 'needs')?.refers === null, JSON.stringify(field(t, 'Firebat', 'needs')))
    check('table: the tree runs from each root', JSON.stringify(t?.tree?.map((r) => [r.kind, r.derived.map((d) => d.kind)])) === '[["Barracks",["Academy"]],["Soldier",["Marine","Firebat"]],["Stim",[]],["Plating",[]]]', JSON.stringify(t?.tree))
    const from = join(dir, 'from/game.mol')
    const m = json(run('table', from, 'Medic', '--json'))
    check('table: KIND gives that kind alone, its chain nearest first', m?.kinds?.length === 1 && JSON.stringify(m.kinds[0].chain) === '["Marine","Unit"]' && field(m, 'Medic', 'hp')?.value === 60 && JSON.stringify(field(m, 'Medic', 'hp').ops.map((o) => o.how)) === '["set","mul"]', JSON.stringify(m)?.slice(0, 400))
    const row = kind(m, 'Medic')?.rows?.[0]
    check('table: rows are the level\'s things of the kind, each value it sets with origin level', kind(m, 'Medic')?.rows?.length === 1 && row.key === 3 && JSON.stringify(row.at) === '[7,2]' && row.values.start_x?.value === 7 && row.values.start_x.origin === 'level' && row.values.start_x.set === 'at[0]', JSON.stringify(row))
    const nope = run('table', from, 'Nope', '--json')
    check('table: an unknown kind is MOL0605', nope.status === 1 && json(nope)?.diagnostics?.[0]?.code === 'MOL0605', nope.stdout.slice(0, 300))
    const text = run('table', from).stdout
    check('table: the text form shows each kind written out, and what it changes', text.startsWith('kind Unit\n') && text.includes('kind Marine from Unit\n') && text.includes('  var hp: u8 = UNIT_HP + 5  (changed here)'), text.slice(0, 400))
  }

}
