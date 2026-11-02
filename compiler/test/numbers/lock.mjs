// N11's lock: each line of MOLTEN.md's Numbers section, and what holds it. A rule here has its .mol and .vec, and at
// least one plant that mutants.mjs has to catch; a code has its fixture. test/run.mjs checks this file stays true.
import { existsSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))

// [the line, as the doc says it; vector rules; codes with fixtures]
export const lines = [
  ['`int in a..b`: a whole number in a..b, both ends, and a write that might not fit is an error', ['ranges', 'range_ops'], ['MOL0320']],
  ['`wraps` counts round, modulo the range', ['range_step'], []],
  ['`saturates` stops at each end', ['range_step'], []],
  ['`real in a..b step 1/2^n`: fixed point, a product rounds down to its step', ['range_step', 'fixed_cast'], ['MOL0326']],
  ['`exact`: nothing rounds, including products', ['range_step'], ['MOL0320']],
  ['`u8` ... `i64`: arithmetic wraps at that width', ['width_maths', 'shift_count'], []],
  ['`f32`, `num`, `f64` are IEEE', ['f32_of_wide', 'neg_zero', 'big_hex'], []],
  ['`q8`, `q4`: fixed point held in 16 bits, a `real` of that shape', ['fixed_cast'], []],
  ['bare `int` or `real` with no range is an error', [], ['MOL0207']],
  ['every expression\'s range is worked out, and a sum in between gets the room it needs', ['ranges', 'range_ops', 'range_step'], ['MOL0320']],
  ['a conversion with no word has to be exact', ['cast_whole', 'cast_wrap'], ['MOL0319']],
  ['`wrap`, `clamp`, `trunc`, `floor`, `ceil`, `round`, `near` on a conversion', ['cast_wrap', 'cast_clamp', 'cast_whole', 'cast_near'], ['MOL0319']],
  ['`known` wraps in a shipped build and is checked in step, replay and test', ['cast_known'], ['MOL0618']],
  ['reals and fixed point convert by value', ['fixed_cast'], []],
  ['`bits` is between types of one size, on C++, WASM and TS', ['maths_int'], ['MOL0319']],
  ['`/` is real; `div` is toward zero and `rem` what\'s left; `wrap` is floored', ['maths_int', 'wrap_count'], []],
  ['`div`, `rem` and `wrap` by a count that can be 0 is MOL0324', ['maths_int', 'wrap_count'], ['MOL0324']],
  ['`clamp`, `clz` and `rotl` are built in', ['maths_int', 'range_ops'], ['MOL0301']],
  ['a shift count must be proved less than the width', ['shift_count'], ['MOL0323']],
  ['`^` and bit operators are refused on fixed point', [], ['MOL0325']],
  ['a narrow sum can\'t quietly widen', ['width_maths'], ['MOL0321']],
  ['sums of literals are worked out, and one that doesn\'t fit is MOL0322', ['literal_min'], ['MOL0322']],
  ['literals hold their value or say why not', ['big_hex', 'literal_min'], ['MOL0327']],
  ['a leading zero isn\'t a number', [], ['MOL0328']],
  ['storage can\'t change a result: the smallest that holds a range, MOL0516 past the machine', ['range_step', 'range_game'], ['MOL0516']],
  ['dmath gives the same bits on every target with doubles', ['maths_d'], []],
  ['melt keeps the source language\'s rules', ['melted_cpp', 'melted_ts'], []],
]

// Rules whose plants live elsewhere: melt's own, and the game whose one digest is the check.
const plantedElsewhere = { melted_cpp: 'test/melt/plants.mjs', melted_ts: 'test/melt/plants.mjs', range_game: 'one digest on every backend' }

export async function problems() {
  const plants = (await import(join(here, 'plants.mjs'))).default
  const out = []
  for (const [line, rules, codes] of lines) {
    if (rules.length === 0 && codes.length === 0) out.push(`${line}: nothing holds it`)
    for (const rule of rules) {
      if (rule === 'range_game') {
        if (!existsSync(join(here, 'range_game.mol'))) out.push(`${line}: no range_game.mol`)
        continue
      }
      const ranged = rule === 'ranges' && existsSync(join(here, 'ranges.txt'))  // 200 hand ranges, swept by ranges.mjs.
      if (!ranged && (!existsSync(join(here, `${rule}.mol`)) || !existsSync(join(here, `${rule}.vec`)))) out.push(`${line}: no ${rule}.mol and .vec`)
      if (!plantedElsewhere[rule] && !plants.some((p) => p[0] === rule)) out.push(`${line}: no plant for ${rule}`)
    }
    for (const code of codes) {
      if (!existsSync(join(here, `../fixtures/${code}.fail.mol`)) && !existsSync(join(here, `../fixtures/${code}.fail`))) out.push(`${line}: no fixture for ${code}`)
    }
  }
  return out
}

if (process.argv[1] === fileURLToPath(import.meta.url)) {
  const found = await problems()
  for (const p of found) console.log(`FAIL  ${p}`)
  console.log(`${lines.length} lines, ${found.length} not held`)
  process.exit(found.length === 0 ? 0 : 1)
}
