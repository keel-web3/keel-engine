// The shell against a real Core: edits, undo, the gate test, restarts, saved layouts. [private]
import { expect, test } from '@playwright/test'
import fs from 'node:fs'
import path from 'node:path'
import { core, digests, fixture, keel, launch, newProject, quit } from './launch.mjs'

const undoKey = process.platform === 'darwin' ? 'Meta+z' : 'Control+z'
const redoKey = process.platform === 'darwin' ? 'Meta+Shift+z' : 'Control+Shift+z'

test.describe('live project', () => {
  let app, page, p, start
  const num = (k) => page.getByTestId(`num-${k}`)
  const typeNum = async (k, v) => { await num(k).fill(String(v)); await num(k).press('Enter') }

  test.beforeAll(async () => {
    p = newProject()
    ;({ app, page } = await launch(p))
    start = await digests(page)
  })
  test.afterAll(() => quit(app))

  test('tree and Inspector read Core', async () => {
    await expect(page.getByTestId('scene-tree').locator('.row')).toHaveCount(8)
    await expect(page.locator('[data-object=ship]')).toContainText('Player ship')
    await expect(page.getByTestId('inspector-name')).toHaveText('Player ship')
    await expect(num('engine_heat')).toHaveValue('0.60')
    await expect(num('speed_cap')).toHaveValue('600')
    await expect(page.locator('[data-field=altitude]')).toContainText('902 km')
    await page.locator('[data-object=pirates]').click()
    await expect(page.getByTestId('inspector-name')).toHaveText('Pirates')
    await expect(page.locator('[data-field=count]')).toContainText('3')
    await expect(num('engine_heat')).toHaveCount(0)
    await page.locator('[data-object=ship]').click()
    expect(start.mirror).toBe(start.digest)
  })

  test('a typed edit is an op, and undo and redo run through Core', async () => {
    await typeNum('speed_cap', 720)
    await expect(page.getByTestId('head')).toContainText('1')
    await expect(page.getByTestId('ops')).toContainText('1')
    expect(await core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(720)
    await page.keyboard.press(undoKey)
    await expect(num('speed_cap')).toHaveValue('600')
    await page.keyboard.press(redoKey)
    await expect(num('speed_cap')).toHaveValue('720')
    await page.keyboard.press(undoKey)
    await expect(num('speed_cap')).toHaveValue('600')
    await num('speed_cap').blur()
  })

  test('nonsense never reaches Core, and values stay in range', async () => {
    const ops = (await core(page, 'core.stats')).ops
    await num('thrust_floor').fill('hot')
    await num('thrust_floor').press('Enter')
    await expect(num('thrust_floor')).toHaveValue('0.25')
    expect((await core(page, 'core.stats')).ops).toBe(ops)
    await typeNum('thrust_floor', 9)
    await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/thrust_floor' })).toBe(1)
    await page.keyboard.press(undoKey)
    await expect(num('thrust_floor')).toHaveValue('0.25')
    await num('thrust_floor').blur()
  })

  test('undo in a field being typed in undoes the typing, not the project', async () => {
    await typeNum('speed_cap', 620)
    await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(620)
    await num('speed_cap').fill('999')
    await page.keyboard.press(undoKey)
    await expect(num('speed_cap')).not.toHaveValue('999')
    expect(await core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(620)
    await page.keyboard.press('Escape')
    await expect(num('speed_cap')).toHaveValue('620')
    await num('speed_cap').focus()
    await page.keyboard.press(undoKey)
    await expect(num('speed_cap')).toHaveValue('600')
    await num('speed_cap').blur()
  })

  test('a CLI edit shows live, and marks who made it', async () => {
    await keel(p.project, 'set', 'objects/ship/engine_heat', '0.8')
    await expect(num('engine_heat')).toHaveValue('0.80')
    await expect(page.getByTestId('by-objects/ship/engine_heat')).toHaveText('cli')
    await keel(p.project, 'undo')
    await expect(num('engine_heat')).toHaveValue('0.60')
  })

  test('a CLI edit waits while you type, then shows', async () => {
    await num('engine_heat').fill('0.3')
    await keel(p.project, 'set', 'objects/ship/engine_heat', '0.9')
    await expect.poll(() => page.evaluate(() => window.__keel.doc.value.objects.ship.engine_heat)).toBe(0.9)
    await expect(num('engine_heat')).toHaveValue('0.3')
    await page.keyboard.press('Escape')
    await expect(num('engine_heat')).toHaveValue('0.90')
    await keel(p.project, 'undo')
    await expect(num('engine_heat')).toHaveValue('0.60')
  })

  test('a slider drag is one group, so one undo takes it back', async () => {
    const before = await digests(page)
    const b = await page.getByTestId('rail-engine_heat').boundingBox()
    await page.mouse.move(b.x + b.width * 0.2, b.y + b.height / 2)
    await page.mouse.down()
    for (const f of [0.3, 0.4, 0.5, 0.7, 0.9]) await page.mouse.move(b.x + b.width * f, b.y + b.height / 2)
    await page.mouse.up()
    await expect.poll(async () => (await core(page, 'history.list', { limit: 6 })).ops.filter((o) => o.group).length).toBe(6)
    const ops = (await core(page, 'history.list', { limit: 6 })).ops
    expect(new Set(ops.map((o) => o.group)).size).toBe(1)
    await expect(num('engine_heat')).toHaveValue('0.90')
    await page.keyboard.press(undoKey)
    await expect(num('engine_heat')).toHaveValue('0.60')
    expect((await digests(page)).digest).toBe(before.digest)
  })

  // Real commits through the real field, and the real keyboard handler.
  const edits = (n) => page.evaluate(async (count) => {
    const fields = ['engine_heat', 'thrust_floor', 'speed_cap'].map((k) => document.querySelector(`[data-testid=num-${k}]`))
    for (let i = 0; i < count; i++) {
      const el = fields[i % 3], cap = i % 3 === 2
      el.value = String(cap ? 100 + (i % 800) : 0.001 + (i % 900) / 1000)
      el.dispatchEvent(new Event('input', { bubbles: true }))
      el.dispatchEvent(new KeyboardEvent('keydown', { key: 'Enter', bubbles: true }))
      await window.__keel.call('state.digest')
    }
  }, n)

  const atStart = async (head) => {
    const d = await digests(page)
    expect(d.digest).toBe(start.digest)
    expect(d.mirror).toBe(start.digest)
    expect(d.head).toBe(head)
    expect((await keel(p.project, 'state', 'digest')).digest).toBe(start.digest)
    await expect(num('engine_heat')).toHaveValue('0.60')
    await expect(num('thrust_floor')).toHaveValue('0.25')
    await expect(num('speed_cap')).toHaveValue('600')
  }

  test('GATE: 1,000 ops undone from the UI match the start', async () => {
    test.setTimeout(120000)
    const at = (await digests(page)).head, ops = (await core(page, 'core.stats')).ops
    await edits(1000)
    const made = await digests(page)
    expect((await core(page, 'core.stats')).ops - ops).toBe(1000)
    expect(made.digest).not.toBe(start.digest)
    expect(made.mirror).toBe(made.digest)
    expect((await keel(p.project, 'state', 'digest')).digest).toBe(made.digest)
    await page.getByTestId('num-engine_heat').blur()
    for (let i = 0; i < 50; i++) await page.keyboard.press(undoKey)
    await page.evaluate(async () => {
      const mac = document.documentElement.dataset.os === 'mac'
      for (let i = 0; i < 950; i++) {
        window.dispatchEvent(new KeyboardEvent('keydown', { key: 'z', metaKey: mac, ctrlKey: !mac, bubbles: true }))
        await window.__keel.call('state.digest')
      }
    })
    await expect(page.getByTestId('head')).toHaveText(new RegExp(`Head\\s*${at}$`))
    await atStart(at)
  })

  test('GATE: 1,000 ops undone through the keel CLI match the start', async () => {
    test.setTimeout(120000)
    const at = (await digests(page)).head, ops = (await core(page, 'core.stats')).ops
    await edits(1000)
    await page.getByTestId('num-engine_heat').blur()
    expect((await core(page, 'core.stats')).ops - ops).toBe(1000)
    let left = 1000
    await Promise.all(Array.from({ length: 6 }, async () => { while (left-- > 0) await keel(p.project, '--actor', 'you', 'undo') }))
    await expect(page.getByTestId('head')).toHaveText(new RegExp(`Head\\s*${at}$`))
    await atStart(at)
  })

  test('Core comes back after a crash and the UI keeps working', async () => {
    const pid = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('core-pid'))
    const was = await digests(page)
    process.kill(pid, 'SIGKILL')
    await expect(page.getByTestId('core-status')).not.toContainText('Core connected', { timeout: 5000 }).catch(() => {})
    await expect(page.getByTestId('core-status')).toContainText('Core connected', { timeout: 10000 })
    await expect.poll(async () => (await page.evaluate(() => window.require('electron').ipcRenderer.invoke('core-pid')))).not.toBe(pid)
    expect((await digests(page)).digest).toBe(was.digest)
    await typeNum('speed_cap', 640)
    await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(640)
    await page.keyboard.press(undoKey)
    await expect(num('speed_cap')).toHaveValue('600')
    await num('speed_cap').blur()
  })
})

test('with no Core binary the UI stays up and says so', async () => {
  const p = newProject()
  const { app, page } = await launch(p, { KEEL_CORE: path.join(p.dir, 'no-core') }, false)
  await expect(page.getByTestId('core-status')).toContainText("Core isn't built")
  await page.keyboard.press('2')
  await expect(page.locator('.tab[data-view=flow]')).toHaveAttribute('aria-selected', 'true')
  await quit(app)
})

test('Core stops on quit, and a saved edit is on disk', async () => {
  const p = newProject()
  const { app, page } = await launch(p)
  const pid = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('core-pid'))
  await page.getByTestId('num-speed_cap').fill('700')
  await page.getByTestId('num-speed_cap').press('Enter')
  await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(700)
  await quit(app)
  await expect.poll(() => { try { process.kill(pid, 0); return true } catch { return false } }).toBe(false)
  expect(JSON.parse(fs.readFileSync(path.join(p.project, 'scene.json'), 'utf8')).objects.ship.speed_cap).toBe(700)
})

test('a Core already running is used, and left running', async () => {
  const p = newProject()
  const { app, page } = await launch(p)
  const pid = await page.evaluate(() => window.require('electron').ipcRenderer.invoke('core-pid'))
  await app.evaluate(({ app: a }) => { a.isQuitting = true }) // leaves Core running, as a crash of this window would
  process.kill(await app.evaluate(() => process.pid), 'SIGKILL')
  const again = await launch(p)
  // On Windows the test runner takes Core down with the window, so a new one starts on the same project.
  if (process.platform === 'win32') { await quit(again.app); return }
  expect(await again.page.evaluate(() => window.require('electron').ipcRenderer.invoke('core-pid'))).toBe(pid)
  await quit(again.app)
  expect(() => process.kill(pid, 0)).not.toThrow()
  await keel(p.project, 'shutdown').catch(() => {})
})

test('with no project set, it opens a copy of the fixture and leaves the fixture alone', async () => {
  const p = newProject()
  const before = fs.readFileSync(path.join(fixture, 'scene.json'), 'utf8'), list = fs.readdirSync(fixture)
  const { app, page } = await launch({ data: p.data }, { KEEL_PROJECT: '' })
  const dir = path.join(p.data, 'projects', 'orbit-run')
  expect(fs.existsSync(path.join(dir, 'scene.json'))).toBe(true)
  await page.getByTestId('num-speed_cap').fill('710')
  await page.getByTestId('num-speed_cap').press('Enter')
  await expect.poll(() => core(page, 'state.get', { path: 'objects/ship/speed_cap' })).toBe(710)
  await quit(app)
  expect(fs.readFileSync(path.join(fixture, 'scene.json'), 'utf8')).toBe(before)
  expect(fs.readdirSync(fixture)).toEqual(list)
})

test('File > Open switches project, remembers it, and restores its layouts', async () => {
  const p = newProject(), other = newProject()
  fs.writeFileSync(path.join(other.project, 'scene.json'), JSON.stringify({ objects: { moon: { name: 'Moon', glyph: 'ball' } } }))
  const { app, page } = await launch({ data: p.data, project: p.project })
  await app.evaluate(({ dialog }, dir) => { dialog.showOpenDialog = async () => ({ canceled: false, filePaths: [dir] }) }, other.project)
  await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'file.open'))
  await expect(page.locator('[data-object=moon]')).toContainText('Moon')
  await expect(page.getByTestId('core-status')).toContainText('Core connected')
  expect(JSON.parse(fs.readFileSync(path.join(p.data, 'settings.json'), 'utf8')).lastProject).toBe(other.project)
  await quit(app)
  const back = await launch({ data: p.data }, { KEEL_PROJECT: '' })
  await expect(back.page.getByTestId('project')).toContainText('orbit-run')
  await expect(back.page.locator('[data-object=moon]')).toContainText('Moon')
  await quit(back.app)
})

const dragTab = async (page, name, x, y) => {
  const b = await page.locator('.dtab', { hasText: new RegExp(`^${name}$`) }).boundingBox()
  await page.mouse.move(b.x + b.width / 2, b.y + b.height / 2)
  await page.mouse.down()
  await page.mouse.move(b.x + b.width / 2 + 12, b.y + b.height / 2 + 12)
  await page.mouse.move(x, y, { steps: 4 })
  await page.mouse.up()
  await page.waitForTimeout(250)
}
const saved = (project, name) => JSON.parse(fs.readFileSync(path.join(project, '.keel', 'layouts', `${name}.json`), 'utf8'))

test('layouts save per view, come back after a restart, and reset', async () => {
  const p = newProject()
  let { app, page } = await launch(p)
  await expect(page.locator('[data-slot=s-right] .tabstrip')).toBeVisible()
  const strip = await page.locator('[data-slot=s-right] .tabstrip').boundingBox()
  await dragTab(page, 'Replay', strip.x + strip.width - 30, strip.y + strip.height / 2)
  await expect(page.locator('[data-slot=s-right] .tabstrip')).toContainText('Replay')
  await page.keyboard.press('2')
  const split = await page.getByTestId('split-f-flow').boundingBox()
  await page.mouse.move(split.x, split.y + 100)
  await page.mouse.down()
  await page.mouse.move(split.x - 200, split.y + 100, { steps: 3 })
  await page.mouse.up()
  const width = (await page.locator('[data-panel=Code]').boundingBox()).width
  await page.keyboard.press('1')
  const made = app.waitForEvent('window')
  await page.locator('.dtab', { hasText: /^Data$/ }).dblclick()
  await expect((await made).locator('.dtab', { hasText: /^Data$/ })).toBeVisible()
  await expect.poll(() => { try { return saved(p.project, 'view-floats').floats.length } catch { return 0 } }).toBe(1)
  await expect.poll(() => { try { return JSON.stringify(saved(p.project, 'view-scene').root) } catch { return '' } }).toContain('"Inspector","Replay"')
  await quit(app)

  ;({ app, page } = await launch(p))
  await expect(page.locator('[data-slot=s-right] .tabstrip')).toContainText('Replay')
  await expect(page.locator('.dtab', { hasText: /^Replay$/ })).toHaveCount(1)
  await expect.poll(() => app.windows().length).toBe(2)
  await expect(app.windows().find((w) => w !== page).locator('.dtab', { hasText: /^Data$/ })).toBeVisible()
  await page.keyboard.press('2')
  await expect.poll(async () => Math.abs((await page.locator('[data-panel=Code]').boundingBox()).width - width)).toBeLessThan(3)
  await page.keyboard.press('1')

  await page.evaluate(() => window.require('electron').ipcRenderer.emit('command', null, 'window.reset'))
  await expect(page.locator('[data-slot=s-replay] .tabstrip')).toContainText('Replay')
  await expect(page.locator('[data-slot=s-replay] .tabstrip')).toContainText('Data')
  await expect.poll(() => app.windows().length).toBe(1)
  await quit(app)
})

test('a damaged layout file costs nothing: known panels stay, lost ones come home', async () => {
  const p = newProject()
  fs.mkdirSync(path.join(p.project, '.keel', 'layouts'), { recursive: true })
  fs.writeFileSync(path.join(p.project, '.keel', 'layouts', 'view-scene.json'), JSON.stringify({ version: 1, view: 'scene', root: { kind: 'pane', id: 'x', tabs: ['Scene', 'Nope', 'Scene'], active: 'Nope' } }))
  const { app, page } = await launch(p)
  await expect(page.locator('.dtab', { hasText: /^Scene$/ })).toHaveCount(1)
  for (const t of ['Viewport', 'Inspector', 'Replay', 'Data']) await expect(page.locator('.dtab', { hasText: new RegExp(`^${t}$`) })).toHaveCount(1)
  await quit(app)
})

test('named workspaces save, open and list in the menu', async () => {
  const p = newProject()
  const { app, page } = await launch(p)
  const run = (id) => page.evaluate((i) => window.require('electron').ipcRenderer.emit('command', null, i), id)
  await page.keyboard.press('2')
  const strip = await page.locator('[data-slot=f-flow] .tabstrip').boundingBox()
  await dragTab(page, 'Code', strip.x + 200, strip.y + strip.height / 2)
  await run('window.save')
  await page.getByTestId('dialog-input').fill('bad/name')
  await page.getByTestId('dialog-ok').click()
  await expect(page.getByTestId('dialog-input')).toHaveAttribute('aria-invalid', 'true')
  await page.getByTestId('dialog-input').fill('review')
  await page.getByTestId('dialog-ok').click()
  await expect.poll(() => fs.existsSync(path.join(p.project, '.keel', 'layouts', 'review.json'))).toBe(true)
  await expect.poll(() => app.evaluate(({ Menu }) => !!Menu.getApplicationMenu().getMenuItemById('workspace.open:review'))).toBe(true)
  await run('window.reset')
  await expect(page.locator('[data-slot=f-flow] .tabstrip')).not.toContainText('Code')
  await page.keyboard.press('1')
  await run('workspace.open:review')
  await expect(page.locator('.tab[data-view=flow]')).toHaveAttribute('aria-selected', 'true')
  await expect(page.locator('[data-slot=f-flow] .tabstrip')).toContainText('Code')
  await quit(app)
})
