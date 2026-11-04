// The UI kit recipe from TS (packages/ui/src/kit.ts), for kit.mjs to set beside molten's (ui_kit.hpp).
// Usage: node kit_twin.mjs '[{"family":"scifi","seed":7,"version":1,"theme":{...}}, ...]'   Prints one kit JSON a line.
import { register } from 'node:module'
import { dirname, join } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const root = join(dirname(fileURLToPath(import.meta.url)), '../../..')
register(pathToFileURL(join(root, 'packages/recipes/tools/engine-resolve-hook.mjs')).href, import.meta.url)
const { generateKit } = await import(pathToFileURL(join(root, 'packages/ui/src/kit.ts')).href)
for (const c of JSON.parse(process.argv[2])) console.log(generateKit(c).json)
