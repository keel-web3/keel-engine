// The UI kit recipe's C++ (M18): pins packages/ui's kit masks into compiler/src/ui_kit.hpp, between its <art> marks, and
// writes compiler/src/ui_kit.inc, that file as text for molten_ui.hpp to carry. The masks are drawn by packages/ui's float
// rasteriser (kit.ts KIT_ART: iconMask in its families, the cursors' pointer and crosshair), so they're resolved here once
// into whole bits. `node compiler/tools/ui_kit.mjs --check` fails if either file is stale.
import { createHash } from 'node:crypto'
import { readFileSync, writeFileSync } from 'node:fs'
import { register } from 'node:module'
import { dirname, join } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const root = join(here, '../..')
register(pathToFileURL(join(root, 'packages/recipes/tools/engine-resolve-hook.mjs')).href, import.meta.url)
const { KIT_ART, KIT_ICONS } = await import(pathToFileURL(join(root, 'packages/ui/src/kit.ts')).href)

const hpp = join(here, '../src/ui_kit.hpp')
const inc = join(here, '../src/ui_kit.inc')
const rows = (m, n) => {
  const digits = (n + 3) >> 2
  let out = ''
  for (let y = 0; y < n; y += 1) {
    for (let d = 0; d < digits; d += 1) {
      let v = 0
      for (let b = 0; b < 4; b += 1) {
        const x = d * 4 + b
        v = v * 2 + (x < n && m[y * n + x] ? 1 : 0)
      }
      out += v.toString(16)
    }
  }
  return out
}
const icons = KIT_ART.icons.map((m) => rows(m, KIT_ART.sizes.icon)).join('')
const pointers = KIT_ART.pointers.map((m) => rows(m, KIT_ART.sizes.pointer)).join('')
const targets = KIT_ART.targets.map((m) => rows(m, KIT_ART.sizes.target)).join('')
const digest = createHash('sha256').update(`${icons}|${pointers}|${targets}`).digest('hex')
const split = (s) => s.match(/.{1,96}/g).map((l) => `    "${l}"`).join('\n')
const art = `// <art> written by compiler/tools/ui_kit.mjs; do not edit
inline const char* const kIconNames[] = {${KIT_ICONS.map((n) => `"${n}"`).join(', ')}};
inline const char* const kIconFamilies[] = {"plain", "crystalline", "arcane"};
inline constexpr int kIcons = ${KIT_ICONS.length}, kIconSize = ${KIT_ART.sizes.icon}, kIconVariants = 4, kPointerSize = ${KIT_ART.sizes.pointer}, kPointerVariants = ${KIT_ART.pointers.length}, kTargetSize = ${KIT_ART.sizes.target}, kTargetVariants = ${KIT_ART.targets.length};
inline const char kIconArt[] =
${split(icons)};
inline const char kPointerArt[] =
${split(pointers)};
inline const char kTargetArt[] =
${split(targets)};
#define MOL_KIT_ART_DIGEST "${digest}"
// </art>`

const was = readFileSync(hpp, 'utf8')
const from = was.indexOf('// <art>'), to = was.indexOf('// </art>')
if (from < 0 || to < 0) throw new Error(`${hpp} has no <art> marks`)
const now = was.slice(0, from) + art + was.slice(to + '// </art>'.length)
const text = `R"KIT(${now})KIT"\n`
if (process.argv.includes('--check')) {
  let stale = []
  if (now !== was) stale.push('ui_kit.hpp')
  let old = ''
  try { old = readFileSync(inc, 'utf8') } catch {}
  if (old !== text) stale.push('ui_kit.inc')
  if (stale.length) {
    console.error(`stale: ${stale.join(', ')}: node compiler/tools/ui_kit.mjs`)
    process.exit(1)
  }
  console.log(`ui_kit.hpp and ui_kit.inc are current (art sha256 ${digest})`)
} else {
  writeFileSync(hpp, now)
  writeFileSync(inc, text)
  console.log(`wrote ui_kit.hpp's art and ui_kit.inc (art sha256 ${digest})`)
}
