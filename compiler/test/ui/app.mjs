// The UI layer in the real desktop play app, on the editor link: examples/ui's station built with
// `molten build --target steam-mac --play`. Not in run.mjs: it needs that build (SDL, a GPU and a window).
//   node compiler/test/ui/app.mjs EXE    (EXE: the build's KEEL.app/Contents/MacOS/KEEL)
import { dirname, join } from 'node:path'
import { tmpdir } from 'node:os'
import { fileURLToPath, pathToFileURL } from 'node:url'

const here = dirname(fileURLToPath(import.meta.url))
const exe = process.argv[2]
const { open } = await import(pathToFileURL(join(here, '../../../native/platform/desktop/tools/editor_link.mjs')).href)
const app = await open(exe, { frames: join(tmpdir(), `ui-app-${process.pid}.frames`), args: ['--record'] })
let passed = 0, failed = 0
const check = (name, ok, why = '') => { if (ok) passed += 1; else failed += 1, console.log(`FAIL ${name} ${String(why).slice(0, 500)}`) }
const obj = (l) => JSON.parse(l.slice(l.indexOf('{')))
const say = (line, re) => app.ask(line, re, 20000)
const next = async () => app.until(app.frame().frame + 1)

try {
  // Past the replay (120 ticks), so the pad is the player's.
  for (let i = 0; i < 2000 && app.frame().tick < 130; i += 1) await next()
  const o = obj(await say('objects', /^objects /))
  const ui = o.objects.filter((x) => x.what === 'ui')
  check('objects lists the UI layer\'s elements, each ui:ID on the ui layer, and counts them', ui.length > 3 && ui.every((x) => x.id.startsWith('ui:') && x.layer === 'ui') && o.count === o.objects.length, JSON.stringify(ui.map((x) => x.id)))
  const hud = ui.find((x) => x.id === 'ui:Hud')
  const bar = ui.find((x) => x.type === 'bar')
  check('the Hud and its bar are laid out on the screen', hud && bar && bar.rect[2] > 0, JSON.stringify([hud, bar]))

  // `? X Y` over the bar names it: the layer is over the game's picture.
  const [bx, by, bw, bh] = bar.rect
  const at = obj(await say(`? ${bx + (bw >> 1)} ${by + (bh >> 1)}`, /^at /))
  check('? X Y over the bar says its ui id', at.id === bar.id && at.layer === 'ui', JSON.stringify(at))
  const far = obj(await say('? 1270 700', /^at /))
  check('? X Y off the layer says what the game draws there, not the UI', far.layer !== 'ui', JSON.stringify(far))

  // The layer drawn, then not: only its pixels change.
  const [hx, hy, hw, hh] = hud.rect
  await next()
  const on = app.frame()
  const off = obj(await say('ui off', /^ui |^Refused/))
  check('ui off', off.on === false, JSON.stringify(off))
  await next(), await next()
  const offFrame = app.frame()
  let inside = 0, outside = 0
  for (let y = 0; y < on.height; y += 4) {
    for (let x = 0; x < on.width; x += 4) {
      if (on.px(x, y) === offFrame.px(x, y)) continue
      if (x >= hx && y >= hy && x < hx + hw && y < hy + hh) inside += 1
      else outside += 1
    }
  }
  check('ui off takes the HUD\'s pixels away', inside > 50, `inside ${inside}`)
  const shown = obj(await say('ui on', /^ui |^Refused/))
  check('ui on', shown.on === true, JSON.stringify(shown))
  const said = obj(await say('ui', /^ui |^Refused/))
  check('ui alone says which', said.on === true, JSON.stringify(said))

  // sel ui:ID outlines the element's rect in the editor's orange.
  const sel = obj(await say(`sel ${bar.id}`, /^sel |^Refused/))
  check('sel ui:ID outlines it', sel.outlined > 0 && sel.object?.id === bar.id, JSON.stringify(sel))
  await next()
  const ringed = app.frame()
  check('the outline is orange, just outside the rect', ringed.px(bx - 1, by + (bh >> 1)) === 0xff9a1f || ringed.px(bx - 2, by + (bh >> 1)) === 0xff9a1f, ringed.px(bx - 1, by + (bh >> 1)).toString(16))
  check('sel of an element not there is refused', (await say('sel ui:Nope.x', /^sel |^Refused/)).startsWith('Refused sel ui:Nope.x'))
  check('sel alone clears it', (await say('sel', /^sel /)) === 'sel null')

  // The pad goes to the UI layer first, Backspace its back. An open dialog is modal and takes it (Talk's `on back` hushes);
  // with none, the Hud's screen-level `on back` pauses the game, and Pause shows.
  const game = (list) => list.objects.find((x) => x.id === 'game')?.values ?? {}
  const back = async () => {
    app.send('k 1 Backspace')
    await next(), await next(), await next()
    app.send('k 0 Backspace')
    await next(), await next(), await next()
    return obj(await say('objects', /^objects /))
  }
  let now = obj(await say('objects', /^objects /))
  if (now.objects.some((x) => x.id === 'ui:Talk')) {
    now = await back()
    check('back with Talk open goes to the dialog: it hushes, the game not paused', game(now).talk?.value === 0 && game(now).paused?.value === false && !now.objects.some((x) => x.id === 'ui:Talk'), JSON.stringify(game(now)))
  }
  now = await back()
  check('back with no dialog is the Hud\'s: the game pauses and Pause shows', game(now).paused?.value === true && now.objects.some((x) => x.id === 'ui:Pause'), JSON.stringify(now.objects.filter((x) => x.what === 'ui').map((x) => x.id)))
} catch (e) {
  failed += 1
  console.log(`FAIL ${e.message}`)
} finally {
  await app.close()
}
console.log(`${passed} passed, ${failed} failed`)
process.exit(failed ? 1 : 0)
