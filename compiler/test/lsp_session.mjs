// A scripted language-server session: open, diagnostics, quick fix, definition, references, rename, hover,
// outline, completion, format, shutdown. node lsp_session.mjs MOLTEN_BIN SCRATCH_DIR MESSY EXPECTED
// Prints one line per check and exits 1 if any failed.
import { spawn } from 'node:child_process'
import { mkdirSync, readFileSync, rmSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'
import { pathToFileURL } from 'node:url'

const [bin, scratch, messyPath, expectedPath] = process.argv.slice(2)
const dir = join(scratch, 'lsp')
rmSync(dir, { recursive: true, force: true })
mkdirSync(dir, { recursive: true })
const lib = `module demo.lib

// The top speed.
const maxSpeed: i32 = 40

fn speed_of(a: i32) -> i32 {
  return min(maxSpeed, a)
}
`
const game = `module demo.game

use demo.lib

kind Runner {
  key id: u32
  tier core
  var speed: i32 = 0

  rule run {
    let next = speed + 1
    speed = lib.speed_of(next)
  }
}
`
writeFileSync(join(dir, 'lib.mol'), lib)
writeFileSync(join(dir, 'game.mol'), game)
const uri = (f) => pathToFileURL(join(dir, f)).href

let failed = 0
const check = (name, ok, why = '') => {
  console.log(`${ok ? 'pass' : 'FAIL'}  lsp: ${name}${ok ? '' : ' ' + why}`)
  if (!ok) failed += 1
}

const child = spawn(bin, ['lsp'], { stdio: ['pipe', 'pipe', 'inherit'] })
let buffer = Buffer.alloc(0)
const waiting = new Map()
const notes = []
let next = 1
child.stdout.on('data', (chunk) => {
  buffer = Buffer.concat([buffer, chunk])
  while (true) {
    const head = buffer.indexOf('\r\n\r\n')
    if (head < 0) return
    const length = Number(/Content-Length: (\d+)/.exec(buffer.slice(0, head).toString())[1])
    if (buffer.length < head + 4 + length) return
    const msg = JSON.parse(buffer.slice(head + 4, head + 4 + length).toString())
    buffer = buffer.slice(head + 4 + length)
    if (msg.id !== undefined && waiting.has(msg.id)) {
      waiting.get(msg.id)(msg)
      waiting.delete(msg.id)
    } else if (msg.method) {
      notes.push(msg)
    }
  }
})
const write = (msg) => {
  const body = JSON.stringify({ jsonrpc: '2.0', ...msg })
  child.stdin.write(`Content-Length: ${Buffer.byteLength(body)}\r\n\r\n${body}`)
}
const request = (method, params) => new Promise((resolve) => {
  const id = next++
  waiting.set(id, resolve)
  write({ id, method, params })
})
const notify = (method, params) => write({ method, params })
const diagnosticsFor = async (u) => {
  for (let i = 0; i < 200; i += 1) {
    const found = notes.filter((n) => n.method === 'textDocument/publishDiagnostics' && n.params.uri === u)
    if (found.length) return found[found.length - 1].params.diagnostics
    await new Promise((r) => setTimeout(r, 25))
  }
  return null
}
const at = (line, character) => ({ line, character })

const timer = setTimeout(() => {
  console.log('FAIL  lsp: the session timed out')
  process.exit(1)
}, 30000)

const init = await request('initialize', { processId: process.pid, rootUri: pathToFileURL(dir).href, capabilities: {} })
const caps = init.result?.capabilities ?? {}
check('initialize lists what it does', caps.documentFormattingProvider && caps.definitionProvider && caps.referencesProvider && caps.renameProvider && caps.hoverProvider && caps.documentSymbolProvider && caps.completionProvider && caps.codeActionProvider, JSON.stringify(init))
notify('initialized', {})

notify('textDocument/didOpen', { textDocument: { uri: uri('lib.mol'), languageId: 'molten', version: 1, text: lib } })
const diags = await diagnosticsFor(uri('lib.mol'))
const named = diags?.find((d) => d.code === 'MOL0712')
check('diagnostics carry the lint code, on the name', named && named.severity === 2 && named.range.start.line === 3 && named.range.start.character === 6 && named.range.end.character === 14, JSON.stringify(diags))

const actions = await request('textDocument/codeAction', { textDocument: { uri: uri('lib.mol') }, range: named?.range, context: { diagnostics: [named] } })
const fix = actions.result?.[0]
const touched = fix?.edit?.documentChanges?.map((c) => c.textDocument?.uri)
check('a quick fix renames it in every place', fix?.kind === 'quickfix' && fix.title.includes('MAX_SPEED') && fix.edit.documentChanges[0].edits.length === 2, JSON.stringify(actions))
check('the quick fix names the file it edits', touched?.includes(uri('lib.mol')))

notify('textDocument/didOpen', { textDocument: { uri: uri('game.mol'), languageId: 'molten', version: 1, text: game } })
const gameDiags = await diagnosticsFor(uri('game.mol'))
check('a clean file has no diagnostics', Array.isArray(gameDiags) && gameDiags.length === 0, JSON.stringify(gameDiags))

// game.mol line 12 (0-based 11): `    speed = lib.speed_of(next)`. speed_of starts at character 16.
const def = await request('textDocument/definition', { textDocument: { uri: uri('game.mol') }, position: at(11, 18) })
check('definition goes to the fn in the other file', def.result?.length === 1 && def.result[0].uri === uri('lib.mol') && def.result[0].range.start.line === 5 && def.result[0].range.start.character === 3, JSON.stringify(def))
const local = await request('textDocument/definition', { textDocument: { uri: uri('game.mol') }, position: at(11, 26) })
check('definition finds a local let', local.result?.[0]?.range.start.line === 10 && local.result[0].range.start.character === 8, JSON.stringify(local))
const useLine = await request('textDocument/definition', { textDocument: { uri: uri('game.mol') }, position: at(2, 10) })
check('definition on a use line opens the module', useLine.result?.[0]?.uri === uri('lib.mol'), JSON.stringify(useLine))

const refs = await request('textDocument/references', { textDocument: { uri: uri('lib.mol') }, position: at(5, 5), context: { includeDeclaration: true } })
check('references find the fn in both files', refs.result?.length === 2 && new Set(refs.result.map((r) => r.uri)).size === 2, JSON.stringify(refs))

const prep = await request('textDocument/prepareRename', { textDocument: { uri: uri('lib.mol') }, position: at(5, 5) })
check('prepareRename gives the name', prep.result?.placeholder === 'speed_of', JSON.stringify(prep))
const renamed = await request('textDocument/rename', { textDocument: { uri: uri('lib.mol') }, position: at(5, 5), newName: 'capped' })
const changes = renamed.result?.changes ?? {}
check('rename edits every use, in every file', changes[uri('lib.mol')]?.length === 1 && changes[uri('game.mol')]?.length === 1 && changes[uri('game.mol')][0].newText === 'capped', JSON.stringify(renamed))
const taken = await request('textDocument/rename', { textDocument: { uri: uri('lib.mol') }, position: at(5, 5), newName: 'maxSpeed' })
check('rename to a name already there is refused, with why', taken.error && taken.error.message.includes('already'), JSON.stringify(taken))

const hover = await request('textDocument/hover', { textDocument: { uri: uri('lib.mol') }, position: at(6, 15) })
check('hover shows the declaration and its comment', hover.result?.contents?.value.includes('const maxSpeed: i32') && hover.result.contents.value.includes('The top speed'), JSON.stringify(hover))
const hoverLocal = await request('textDocument/hover', { textDocument: { uri: uri('game.mol') }, position: at(11, 26) })
check('hover on a local gives its type', /next: \w+/.test(hoverLocal.result?.contents?.value ?? ''), JSON.stringify(hoverLocal))

const outline = await request('textDocument/documentSymbol', { textDocument: { uri: uri('game.mol') } })
const runner = outline.result?.find((s) => s.name === 'Runner')
check('the outline has the kind with its members', runner && runner.kind === 5 && runner.children.some((c) => c.name === 'run') && runner.children.some((c) => c.name === 'speed'), JSON.stringify(outline))

const after = await request('textDocument/completion', { textDocument: { uri: uri('game.mol') }, position: at(11, 16) })
check('completion after a module name lists its names', after.result?.some((c) => c.label === 'speed_of') && after.result.some((c) => c.label === 'maxSpeed'), JSON.stringify(after.result?.slice(0, 10)))
const plain = await request('textDocument/completion', { textDocument: { uri: uri('game.mol') }, position: at(11, 4) })
check('completion lists names in scope', plain.result?.some((c) => c.label === 'Runner') && plain.result.some((c) => c.label === 'speed') && plain.result.some((c) => c.label === 'lib'), JSON.stringify(plain.result?.slice(0, 10)))

const messy = readFileSync(messyPath, 'utf8')
notify('textDocument/didOpen', { textDocument: { uri: uri('messy.mol'), languageId: 'molten', version: 1, text: messy } })
const formatted = await request('textDocument/formatting', { textDocument: { uri: uri('messy.mol') }, options: { tabSize: 2, insertSpaces: true } })
check('format document gives the one format', formatted.result?.length === 1 && formatted.result[0].newText === readFileSync(expectedPath, 'utf8'), JSON.stringify(formatted).slice(0, 300))
const same = await request('textDocument/formatting', { textDocument: { uri: uri('game.mol') }, options: { tabSize: 2, insertSpaces: true } })
check('a formatted file gets no edit', Array.isArray(same.result) && same.result.length === 0, JSON.stringify(same))

// An unsaved edit is what the checker reads.
notes.length = 0
notify('textDocument/didChange', { textDocument: { uri: uri('game.mol'), version: 2 }, contentChanges: [{ text: game.replace('speed + 1', 'speeed + 1') }] })
const broken = await diagnosticsFor(uri('game.mol'))
check('an unsaved change is checked', broken?.some((d) => d.code === 'MOL0201' && d.severity === 1 && d.range.start.line === 10), JSON.stringify(broken))
check('nothing was written to disk', readFileSync(join(dir, 'game.mol'), 'utf8') === game)

const bye = await request('shutdown', null)
check('shutdown answers', bye.result === null)
notify('exit', null)
child.on('exit', (code) => {
  clearTimeout(timer)
  check('exit after shutdown is 0', code === 0, String(code))
  process.exit(failed === 0 ? 0 : 1)
})
