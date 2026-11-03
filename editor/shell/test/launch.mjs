// Starts the shell on a throwaway copy of the fixture, with its own user data. [private]
import { _electron, expect } from '@playwright/test'
import { execFile } from 'node:child_process'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))
export const fixture = path.join(here, '..', '..', 'fixtures', 'orbit-run')
const keelExe = path.join(here, '..', '..', 'core', 'build', process.platform === 'win32' ? 'Release\\keel.exe' : 'keel')

export function newProject() {
  const dir = fs.mkdtempSync(path.join(os.tmpdir(), 'keel-shell-'))
  const project = path.join(dir, 'orbit-run'), data = path.join(dir, 'user-data')
  fs.cpSync(fixture, project, { recursive: true })
  return { project, data, dir }
}

export async function launch({ project, data }, env = {}, wait = true) {
  const app = await _electron.launch({ args: ['.', ...(process.env.KEEL_E0_NO_SANDBOX === '1' ? ['--no-sandbox'] : [])], env: { ...process.env, KEEL_E0_HIDE: '1', KEEL_E0_LIVE: '1', KEEL_DEVELOPER: '1', KEEL_SAMPLES: '1', KEEL_WATCH_ON_OPEN: '0', KEEL_USER_DATA: data, ...(project ? { KEEL_PROJECT: project } : {}), ...env } })
  const page = await app.firstWindow()
  if (wait) await expect(page.getByTestId('core-status')).toContainText('Core connected', { timeout: 15000 })
  return { app, page }
}

export const quit = async (app) => { await app.close() }

/** Runs the real `keel` CLI against a project. */
export const keel = (project, ...args) => new Promise((resolve, reject) => {
  execFile(keelExe, ['--project', project, '--json', ...args], (e, out, err) => {
    if (e) reject(new Error(err || e.message))
    else resolve(out ? JSON.parse(out) : null)
  })
})

export const core = (page, method, params = {}) => page.evaluate(([m, p]) => window.__keel.call(m, p), [method, params])
/** Core's digest, and the same hash worked out from the mirror the panels read. */
export const digests = (page) => page.evaluate(async () => {
  const { digest, head } = await window.__keel.call('state.digest')
  const sorted = (v) => {
    if (Array.isArray(v)) return `[${v.map(sorted).join(',')}]`
    if (v && typeof v === 'object') return `{${Object.keys(v).sort().map((k) => `${JSON.stringify(k)}:${sorted(v[k])}`).join(',')}}`
    return JSON.stringify(v)
  }
  const mirror = window.require('node:crypto').createHash('sha256').update(sorted(window.__keel.doc.value)).digest('hex')
  return { digest, head, mirror }
})
