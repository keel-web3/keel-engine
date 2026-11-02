// Scripted gate runs for the Electron arm: 3, 5, 6 (dropdown), 7 and 8. [private]
import { createRequire } from 'node:module'
import { writeFileSync } from 'node:fs'
import { fileURLToPath } from 'node:url'
const require = createRequire(new URL('../electron/package.json', import.meta.url))
const { _electron } = require('@playwright/test')

const out = process.argv[2]
const app = await _electron.launch({ args: ['.'], cwd: fileURLToPath(new URL('../electron/', import.meta.url)), env: { ...process.env, KEEL_E0_NOFOCUS: '1' } })
const page = await app.firstWindow()
await page.waitForSelector('.status:has-text("Viewport")')
const ipc = (name, arg) => page.evaluate(([n, a]) => window.require('electron').ipcRenderer.invoke(n, a), [name, arg])
const summary = (v) => {
  const s = [...v].sort((a, b) => a - b)
  const at = (q) => s[Math.min(s.length - 1, Math.floor(s.length * q))] ?? 0
  return { count: s.length, p50: at(0.5), p95: at(0.95), p99: at(0.99), max: s.at(-1) ?? 0 }
}
// rAF deltas while `step` runs each frame, and the JS time spent in it
const drive = (ms, step) => page.evaluate(([ms, step]) => new Promise((done) => {
  const fn = new Function('n', step), times = []
  let last = performance.now(), n = 0
  const start = last
  const tick = (t) => {
    times.push(t - last); last = t
    fn(n++)
    if (t - start < ms) requestAnimationFrame(tick); else done(times.slice(1))
  }
  requestAnimationFrame(tick)
}), [ms, step])

const r = {}
await page.waitForTimeout(1500)
await ipc('frame-intervals')
await page.getByTestId('play').click()
await drive(10000, "const e = document.querySelector('.vlist'); e.scrollTop += 44")
await page.getByTestId('play').click()
r.gate3_present_ms = summary(await ipc('frame-intervals'))
r.gate3_viewport = await ipc('vp', { cmd: 'stats.get' })

await page.evaluate(() => { document.querySelector('.vlist').scrollTop = 0 })
r.gate7_scroll_ms = summary(await drive(4000, "const e = document.querySelector('.vlist'); e.scrollTop += 180"))

await page.getByRole('tab', { name: 'Graph' }).click()
await page.waitForTimeout(200)
r.gate8_graph_ms = summary(await drive(4000, 'window.__graph.pan(-4, -1); if (n % 30 === 0) window.__graph.zoom(n % 60 ? 1.2 : 1 / 1.2)'))

await page.getByTestId('view-mode').click()
await page.waitForTimeout(600)
const popup = app.windows().find((w) => w.url().includes('popup.html'))
if (popup) {
  await popup.getByText('Wire').click()
  await page.waitForTimeout(200)
}
r.gate6_dropdown_over_viewport = popup ? (await page.getByTestId('view-mode').innerText()).startsWith('wire') : false

r.gate6_rect_roundtrip_ms = summary(await page.evaluate(async () => {
  const ipc = window.require('electron').ipcRenderer, times = []
  const b = document.querySelector('.vp').getBoundingClientRect()
  for (let i = 0; i < 300; i++) {
    const t = performance.now()
    await ipc.invoke('vp-rect-sync', { x: b.left, y: b.top, w: b.width - (i % 40), h: b.height })
    times.push(performance.now() - t)
    await new Promise(requestAnimationFrame)
  }
  ipc.send('vp-rect', { x: b.left, y: b.top, w: b.width, h: b.height })
  return times
}))

await page.getByRole('tab', { name: 'Timeline' }).click()
const y = page.getByLabel('X', { exact: true })
await y.fill('0.42'); await y.blur()
process.kill(await ipc('vp-pid'), 'SIGKILL')
await page.waitForSelector('.status:has-text("back in")', { timeout: 5000 }).catch(() => {})
await page.waitForTimeout(500)
r.gate5_reconnect_ms = await page.evaluate(() => window.__lastReconnect)
r.gate5_edit_kept = Math.abs((await ipc('vp', { cmd: 'scene.get' })).objects.find((o) => o.id === 'hull').x - 0.42) < 1e-3
r.gate5_shell_alive = true
writeFileSync(out, JSON.stringify(r, null, 1))
await app.close()
