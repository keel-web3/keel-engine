// Starts the shell in Electron for the perf script and the table test. [private]
// main.cjs loads dist/ next to itself and the viewport, Core and fixtures from ../, so a build in another folder (vite --outDir) gets a
// small app folder of its own: main.cjs with those paths made absolute, and a link to that build.
import crypto from 'node:crypto'
import fs from 'node:fs'
import os from 'node:os'
import { createRequire } from 'node:module'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))
export const shellDir = path.join(here, '..', 'shell')
const need = createRequire(path.join(shellDir, 'package.json'))

/** A hash of every file in a build, so a result names exactly what it measured. */
export function buildHash(dist) {
  const h = crypto.createHash('sha256')
  const walk = (d) => {
    for (const f of fs.readdirSync(d).sort()) {
      const p = path.join(d, f)
      if (fs.statSync(p).isDirectory()) walk(p)
      else h.update(path.relative(dist, p) + '\0').update(fs.readFileSync(p))
    }
  }
  walk(dist)
  return h.digest('hex')
}

export function appFor(dist) {
  dist = path.resolve(dist)
  if (!fs.existsSync(path.join(dist, 'index.html'))) throw new Error(`no build at ${dist}: run  npx vite build  in editor/shell (or --outDir somewhere)`)
  const app = path.join(here, '.app', crypto.createHash('sha256').update(dist).digest('hex').slice(0, 10))
  fs.mkdirSync(app, { recursive: true })
  // Every path main.cjs builds upward from its own folder (e0, core, fixtures) should point at the real shell folder.
  const main = fs.readFileSync(path.join(shellDir, 'main.cjs'), 'utf8')
  const up = "path.join(__dirname, '..'"
  if (!main.includes(up)) throw new Error('main.cjs no longer builds paths the way launch.mjs expects')
  fs.writeFileSync(path.join(app, 'main.cjs'), main.replaceAll(up, `path.join(${JSON.stringify(shellDir)}, '..'`))
  // The pages and every module main.cjs requires beside itself.
  for (const f of fs.readdirSync(shellDir).filter((f) => (f.endsWith('.cjs') && f !== 'main.cjs') || f === 'popup.html' || f === 'overlay.html')) fs.copyFileSync(path.join(shellDir, f), path.join(app, f))
  fs.writeFileSync(path.join(app, 'package.json'), JSON.stringify({ name: 'keel-editor-shell-perf', main: 'main.cjs' }))
  const link = path.join(app, 'dist')
  fs.rmSync(link, { force: true, recursive: true })
  fs.symlinkSync(dist, link, 'dir')
  return app
}

/** Each launch gets its own profile folder, so two shells can run at once and each starts cold. */
export async function launch({ dist, env = {} }) {
  const { _electron } = need('@playwright/test')
  const electronPath = need('electron')
  const profile = fs.mkdtempSync(path.join(os.tmpdir(), 'keel-perf-profile-'))
  const args = [`--user-data-dir=${profile}`, appFor(dist)]
  if (process.env.KEEL_E0_NO_SANDBOX === '1') args.push('--no-sandbox')
  const app = await _electron.launch({ executablePath: electronPath, args, env: { KEEL_USER_DATA: profile, ...process.env, ...env } })
  const close = app.close.bind(app)
  app.close = async () => { try { await close() } finally { fs.rmSync(profile, { recursive: true, force: true }) } }
  return app
}

export const electronVersion = () => need('electron/package.json').version
