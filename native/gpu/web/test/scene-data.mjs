#!/usr/bin/env node
// The test scene's data, made by @keel-engine/bake from source (look meshes and their look table), as gfx_smoke.cpp makes its scene:
// a slab, a boxy car, a post with a lamp. Node runs the TypeScript itself (type stripping), with @keel-engine/* resolved to packages/.
//   node --experimental-strip-types native/gpu/web/test/scene-data.mjs OUT.json
import { register } from 'node:module'
import { writeFileSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath, pathToFileURL } from 'node:url'

const packages = join(dirname(fileURLToPath(import.meta.url)), '../../../../packages')
const hook = `
import { readFileSync } from 'node:fs'
import { pathToFileURL } from 'node:url'
const root = ${JSON.stringify(packages)}
export async function resolve(spec, context, next) {
  const m = /^@keel-engine\\/([\\w-]+)(\\/.*)?$/.exec(spec)
  if (!m) return next(spec, context)
  const pkg = JSON.parse(readFileSync(root + '/' + m[1] + '/package.json', 'utf8'))
  const sub = m[2] ? '.' + m[2] : '.'
  const target = typeof pkg.exports === 'string' ? pkg.exports : pkg.exports[sub]
  const file = typeof target === 'string' ? target : target.import ?? target.default
  return { url: pathToFileURL(root + '/' + m[1] + '/' + file).href, shortCircuit: true }
}`
register('data:text/javascript,' + encodeURIComponent(hook), pathToFileURL('./'))

const { lookMesh, meshMatrix } = await import(pathToFileURL(join(packages, 'bake/src/mesh.ts')).href)
const { createLookTable } = await import(pathToFileURL(join(packages, 'bake/src/looks.ts')).href)

const none = { kind: 'none', freq: 1, angle: 0, width: 4, shift: 0, ink: null }
const role = (hue, chroma, light, finish = 'matte') => ({ look: { hue, chroma, light, span: 0.5, finish, pattern: none }, ink: null })
const table = createLookTable()
const look = table.add([role(95, 0.08, 0.5), role(20, 0.17, 0.55), role(250, 0.05, 0.3, 'metal'), role(85, 0.15, 0.85, 'glow')])

const ground = { boxes: [{ c: [0, -0.5, 0], h: [9, 0.5, 9], mat: 0 }] }
const thing = {
  boxes: [{ c: [0, 0.6, 0], h: [1, 0.35, 2], mat: 1 }, { c: [0, 1.15, -0.2], h: [0.8, 0.25, 1], mat: 2 }, { c: [2.6, 1.2, 1], h: [0.1, 1.2, 0.1], mat: 2 }],
  capsules: [
    { a: [0.9, 0.35, 1.4], b: [-0.9, 0.35, 1.4], r: 0.28, mat: 2 },
    { a: [0.9, 0.35, -1.4], b: [-0.9, 0.35, -1.4], r: 0.28, mat: 2 },
    { a: [2.6, 2.5, 1], b: [2.6, 2.6, 1], r: 0.28, mat: 3 },
  ],
}
const b64 = (a) => Buffer.from(a.buffer, a.byteOffset, a.byteLength).toString('base64')
const mesh = (m) => ({
  positions: b64(Float32Array.from(m.positions)), normals: b64(Float32Array.from(m.normals)), attrs: b64(Float32Array.from(m.attrs)),
  bodies: b64(Float32Array.from(m.bodies)), indices: b64(Uint32Array.from(m.indices)), facade: m.facade ? b64(Float32Array.from(m.facade)) : null,
})
const rgba = (t) => ({ width: t.width, height: t.height, rgba: b64(t.rgba) })
const words = (t) => ({ width: t.width, height: t.height, data: b64(t.data) })
const out = {
  look,
  meshes: { ground: mesh(lookMesh(ground, { shaderLod: false })), thing: mesh(lookMesh(thing, { shaderLod: false })) },
  looks: { palette: rgba(table.palette()), paints: words(table.paintTexture()), looks: words(table.texture()), places: words(table.placeTexture()), decals: rgba(table.decalTexture()) },
  place: Array.from(meshMatrix({ yaw: 0.5 })),
}
writeFileSync(process.argv[2], JSON.stringify(out))
console.log(`scene: look ${look}, ${JSON.stringify(out).length} bytes`)
