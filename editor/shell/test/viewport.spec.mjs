// The real viewport: Molten's geometry through keel_gpu, picked by clicking. [private]
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import os from 'node:os'
import path from 'node:path'
import { core, launch, newProject, quit } from './launch.mjs'

let app, page, p
const vp = (msg) => page.evaluate((m) => window.require('electron').ipcRenderer.invoke('vp', m), msg)
const ready = () => expect.poll(async () => (await vp({ cmd: 'stats.get' })).objects, { timeout: 30000 }).toBe(4) // a new build's first start waits on the system's check of it

test.beforeAll(async () => {
  p = newProject()
  ;({ app, page } = await launch(p))
  await ready()
})
test.afterAll(() => quit(app))

test('a click on the ship gives its real path', async () => {
  await expect.poll(async () => (await vp({ cmd: 'stats.get' })).frame).toBeGreaterThan(3)
  const shot = path.join(os.tmpdir(), `keel-vp-${process.pid}.png`)
  await vp({ cmd: 'capture.frame', path: shot })
  await expect.poll(() => fs.existsSync(shot) && fs.statSync(shot).size).toBeGreaterThan(1000)
  fs.copyFileSync(shot, process.env.KEEL_VP_SHOT || shot)
  const hit = await vp({ cmd: 'pick', x: 0.5, y: 0.5 })
  expect(hit.hit).toBe(true)
  expect(hit.id).toBe('ship')
  expect(hit.path).toMatch(/^ship\(role: fighter, seed: 7\)\.[a-z]/)
  const miss = await vp({ cmd: 'pick', x: 0.02, y: 0.02 })
  expect(miss.hit).toBe(false)
})

test('every part the camera can see gives a real path', async () => {
  const rows = JSON.parse(fs.readFileSync(path.join(p.project, 'baked', 'ship-role-fighter-seed-7-.json'), 'utf8')).parts.map((r) => r.path)
  const seen = new Set()
  for (let y = 0.2; y < 0.8; y += 0.03) for (let x = 0.2; x < 0.8; x += 0.03) {
    const r = await vp({ cmd: 'pick', x, y })
    if (!r.hit) continue
    const part = r.path.slice(r.path.indexOf(').') + 2)
    expect(rows).toContain(part)
    if (r.id === 'ship') seen.add(part)
  }
  console.log(`parts found ${[...seen].length} of ${rows.length}`)
  expect(seen.size).toBeGreaterThan(5)
})

test('a click selects in the shell, and every pick lands fast', async () => {
  await vp({ cmd: 'input.click', x: 0.5, y: 0.5 })
  await expect(page.locator('.vp .stat').last()).toContainText('ship(role: fighter, seed: 7)')
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).selected).toBe('ship')
  const times = []
  for (let i = 0; i < 40; i++) times.push((await vp({ cmd: 'pick', x: 0.3 + i * 0.01, y: 0.5 })).ms)
  times.sort((a, b) => a - b)
  console.log(`pick ms p50 ${times[20]} worst ${times[39]}`)
  expect(times[20]).toBeLessThan(40) // landing within two frames
})

test('dragging a handle moves the thing, as an edit that undoes', async () => {
  const pos = async () => (await vp({ cmd: 'scene.get' })).objects.find((o) => o.id === 'ship')
  const start = await pos()
  // The blue, red and green handles leave the middle; find one by trying the picture's own centre of the ship.
  const send = (kind, x, y) => vp({ cmd: 'input.send', kind, x, y })
  const c = await page.evaluate(async () => window.require('electron').ipcRenderer.invoke('vp', { cmd: 'handle.at', axis: 1 }))
  await send(1, c.x, c.y)
  await send(2, c.x, c.y - 0.05)
  await send(2, c.x, c.y - 0.1)
  await send(3, c.x, c.y - 0.1)
  await expect.poll(async () => (await pos()).y).toBeGreaterThan(start.y + 0.1)
  await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/pos' }).then((v) => v[1])).toBeGreaterThan(0.1)
  await page.keyboard.press(process.platform === 'darwin' ? 'Meta+z' : 'Control+z')
  await expect.poll(async () => (await pos()).y).toBeCloseTo(start.y)
})

test('a killed viewport comes back with the scene', async () => {
  const pid = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('vp-pid'))
  process.kill(pid, 'SIGKILL')
  await expect(page.locator('.bar, .status').first()).toContainText('back in', { timeout: 5000 })
  await ready()
  await expect.poll(async () => (await vp({ cmd: 'pick', x: 0.5, y: 0.5 })).hit).toBe(true)
})

test('a real mouse click reaches the viewport on the readback path', async () => {
  test.skip(process.platform !== 'linux', 'the other systems take the mouse in a native view')
  const r = await page.locator('.live-canvas').boundingBox()
  await page.mouse.click(r.x + r.width / 2, r.y + r.height / 2)
  await expect(page.getByTestId('Viewport')).toContainText('Picked in')
})

test('Lit, Wire and Parts draw different pictures, and picks still work in each', async () => {
  const shots = []
  for (const mode of ['lit', 'wire', 'parts']) {
    await vp({ cmd: 'view.mode', mode })
    const file = path.join(os.tmpdir(), `keel-view-${mode}-${process.pid}.png`)
    await vp({ cmd: 'capture.frame', path: file })
    await expect.poll(() => fs.existsSync(file) && fs.statSync(file).size > 1000).toBe(true)
    shots.push(fs.readFileSync(file).toString('base64'))
    fs.rmSync(file)
    await expect.poll(async () => (await vp({ cmd: 'pick', x: 0.5, y: 0.5 })).hit).toBe(true)
  }
  expect(new Set(shots).size).toBe(3)
  await vp({ cmd: 'input.click', x: 0.5, y: 0.5 })
  await expect.poll(async () => (await vp({ cmd: 'scene.get' })).selectedPart ?? -1).toBeGreaterThanOrEqual(0)
  await vp({ cmd: 'view.mode', mode: 'lit' })
})

test('resizing and docking keep the picture whole and moving', async () => {
  await page.keyboard.press('1')
  const size = (w, h) => app.evaluate(({ BrowserWindow }, [a, b]) => { const m = BrowserWindow.getAllWindows().find((x) => x.getTitle().includes('KEEL')); m.setContentSize(a, b) }, [w, h])
  const before = await vp({ cmd: 'stats.get' })
  for (let i = 0; i < 30; i++) { await size(1100 + i * 10, 760 + i * 5); await page.waitForTimeout(16) }
  const during = await vp({ cmd: 'stats.get' })
  console.log(`resize: ${during.frame - before.frame} frames, frame p99 ${during.p99} ms, ${during.width} x ${during.height}, work p50 ${during.work50} p99 ${during.work99}`)
  expect(during.frame - before.frame).toBeGreaterThan(5) // software drawing on Linux runs near 15 frames a second
  await expect.poll(async () => (await vp({ cmd: 'pick', x: 0.5, y: 0.5 })).hit).toBe(true)
})
