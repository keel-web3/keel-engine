// The E3 tear gate: a recorded run of resize, dock and full screen. Runs only when handed a recorder. [private]
import { expect, test } from '@playwright/test'
import { spawn } from 'node:child_process'
import { launch, newProject, quit } from './launch.mjs'

const recorder = process.env.KEEL_GATE_TEAR, sweeper = process.env.KEEL_GATE_CURSOR
test.setTimeout(90000)

test('resize, dock and full screen', async () => {
  test.skip(!recorder, 'needs a recorder and a screen')
  const p = newProject()
  const { app, page } = await launch(p, { KEEL_E0_HIDE: '0', KEEL_VP_PROBE: '1', KEEL_E0_NOFOCUS: '1' })
  await page.waitForTimeout(3000)
  const main = (fn, arg) => app.evaluate(({ BrowserWindow }, [src, a]) => { const w = BrowserWindow.getAllWindows().find((x) => x.getTitle().includes('KEEL')); return eval(src)(w, a) }, [fn.toString(), arg])
  const pid = await app.evaluate(() => process.pid)
  const tool = spawn(recorder, [String(pid), ...JSON.parse(process.env.KEEL_GATE_TEAR_ARGS)], { stdio: ['ignore', 'pipe', 'inherit'] })
  let out = ''
  await new Promise((go) => tool.stdout.on('data', (d) => { out += d; if (out.includes('recording')) go() }))
  for (let i = 0; i < 60; i++) { await main((w, [a, b]) => w.setContentSize(a, b), [1100 + i * 6, 760 + i * 3]); await page.waitForTimeout(16) }
  const v = await page.getByTestId('Viewport').boundingBox()
  await page.mouse.move(v.x - 1, v.y + v.height / 2)
  await page.mouse.down()
  for (let i = 0; i < 40; i++) { await page.mouse.move(v.x - 1 + Math.sin(i / 6) * 90, v.y + v.height / 2); await page.waitForTimeout(16) }
  await page.mouse.up()
  await main((w) => w.setFullScreen(true))
  await page.waitForTimeout(2200)
  await main((w) => w.setFullScreen(false))
  await page.waitForTimeout(2200)
  const code = await new Promise((go) => tool.on('close', go))
  const result = JSON.parse(out.slice(out.indexOf('{')))
  console.log('tear', JSON.stringify(result))
  await quit(app)
  expect(code).toBe(0)
  expect(result.read).toBeGreaterThan(30)
  expect(result.torn).toBe(0)
})

test('the cursor crossing into the viewport', async () => {
  test.skip(!sweeper, 'needs the real pointer')
  const p = newProject()
  const { app, page } = await launch(p, { KEEL_E0_HIDE: '0', KEEL_E0_NOFOCUS: '1' })
  await page.waitForTimeout(3000)
  const v = await page.getByTestId('Viewport').boundingBox()
  const at = await app.evaluate(({ BrowserWindow, screen }, b) => {
    const w = BrowserWindow.getAllWindows().find((x) => x.getTitle().includes('KEEL'))
    w.setAlwaysOnTop(true)
    const c = w.getContentBounds()
    return { x: (c.x + b.x) * screen.getPrimaryDisplay().scaleFactor, y: (c.y + b.y + b.height / 2) * screen.getPrimaryDisplay().scaleFactor }
  }, v)
  const tool = spawn(sweeper, [String(Math.round(at.x - 60)), String(Math.round(at.x + 60)), String(Math.round(at.y))], { stdio: ['ignore', 'pipe', 'inherit'] })
  let out = ''
  tool.stdout.on('data', (d) => { out += d })
  await new Promise((go) => tool.on('close', go))
  console.log('cursor', out.trim())
  await quit(app)
  const r = JSON.parse(out)
  expect(r.cursors.filter((c) => c.arrow && c.samples < 20)).toEqual([])
})
