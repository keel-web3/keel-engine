#!/usr/bin/env node
// Prepares everything the E0 shells need and leaves the Weft repo untouched. [private]
//   node editor/e0/setup.mjs [electron|qt|viewport]...
import { execFileSync, spawnSync } from 'node:child_process'
import { cpSync, existsSync, mkdirSync, rmSync } from 'node:fs'
import { dirname, join } from 'node:path'
import { fileURLToPath } from 'node:url'

const root = dirname(fileURLToPath(import.meta.url))
const WEFT_REPO_ALT = '/Users/ravonus/dev/weft'
export const WEFT_COMMIT = 'e6b9d9a1d862b5cdd906eeef8c93e89e145a09fd'
const run = (cmd, args, opts = {}) => {
  console.log(`> ${cmd} ${args.join(' ')}`)
  const r = spawnSync(cmd, args, { stdio: 'inherit', shell: process.platform === 'win32', ...opts })
  if (r.status !== 0) process.exit(r.status ?? 1)
}

function viewport() {
  const out = join(root, 'build/viewport')
  const gen = process.platform === 'win32' ? ['-A', 'x64'] : []
  run('cmake', ['-S', join(root, 'viewport'), '-B', out, '-DCMAKE_BUILD_TYPE=Release', ...gen])
  run('cmake', ['--build', out, '--config', 'Release', '-j', '6'])
}

function weft() {
  const dest = join(root, 'vendor/weft')
  if (existsSync(join(dest, WEFT_COMMIT))) return
  const repo = [process.env.WEFT_REPO, WEFT_REPO_ALT].find((p) => p && existsSync(join(p, '.git')))
  if (!repo) throw new Error('Set WEFT_REPO to a checkout of Weft')
  rmSync(dest, { recursive: true, force: true })
  mkdirSync(dest, { recursive: true })
  const tar = execFileSync('git', ['-C', repo, 'archive', '--format=tar', WEFT_COMMIT, 'packages/weft', 'packages/warp', 'packages/ui-core'], { maxBuffer: 1 << 30 })
  execFileSync('tar', ['-x', '-C', dest], { input: tar })
  // The compiler binary is git-ignored in Weft, so it comes from the checkout's own build.
  cpSync(join(repo, 'packages/weft/native'), join(dest, 'packages/weft/native'), { recursive: true })
  execFileSync('touch', [join(dest, WEFT_COMMIT)])
}

function electron() {
  weft()
  const dir = join(root, 'electron')
  run('npm', ['install', '--no-audit', '--no-fund', '--install-links=false'], { cwd: dir })
  // Weft's compiler binary is built for Mac only so far, so other systems use a dist/ built there.
  if (process.platform === 'darwin' || !existsSync(join(dir, 'dist/index.html'))) run('npx', ['vite', 'build'], { cwd: dir })
  if (process.platform === 'darwin') {
    const out = join(root, 'build/electron')
    mkdirSync(out, { recursive: true })
    const include = join(dirname(process.execPath), '../include/node')
    run('clang++', ['-std=c++17', '-fobjc-arc', '-O2', '-bundle', '-undefined', 'dynamic_lookup', `-I${include}`, join(dir, 'native/addon.mm'), join(root, 'shared/native/present_mac.mm'), '-framework', 'AppKit', '-framework', 'QuartzCore', '-framework', 'IOSurface', '-o', join(out, 'e0_present.node')])
  }
}

function qt() {
  const out = join(root, 'build/qt')
  const hint = process.env.QT_ROOT ? [`-DCMAKE_PREFIX_PATH=${process.env.QT_ROOT}`] : []
  run('cmake', ['-S', join(root, 'qt'), '-B', out, '-DCMAKE_BUILD_TYPE=Release', ...hint])
  run('cmake', ['--build', out, '--config', 'Release', '-j', '6'])
}

const steps = { viewport, electron, qt }
for (const name of process.argv.slice(2).length ? process.argv.slice(2) : ['viewport', 'electron', 'qt']) steps[name]()
