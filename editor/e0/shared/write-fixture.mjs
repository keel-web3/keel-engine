import { writeFileSync } from 'node:fs'
import { materials, objects, tracks } from './fixture.mjs'

writeFileSync(new URL('./fixture.json', import.meta.url), JSON.stringify({ objects, materials, tracks }, null, 1) + '\n')
