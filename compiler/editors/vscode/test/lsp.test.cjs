// The extension's language-server wiring under plain node, with a stand-in for the vscode API, against a real
// `molten lsp`. node test/lsp.test.cjs MOLTEN_BIN SCRATCH_DIR
'use strict'
const Module = require('node:module')
const { mkdirSync, rmSync, writeFileSync } = require('node:fs')
const { join } = require('node:path')
const { pathToFileURL } = require('node:url')
const [bin, scratch] = process.argv.slice(2)
const dir = join(scratch, 'vscode-lsp')
rmSync(dir, { recursive: true, force: true })
mkdirSync(dir, { recursive: true })
const lib = 'module demo.lib\n\nconst maxSpeed: i32 = 40\n\nfn speed_of(a: i32) -> i32 {\n  return min(maxSpeed, a)\n}\n'
const game = 'module demo.game\n\nuse demo.lib\n\nfn top() -> i32 {\n  return lib.speed_of(3)\n}\n'
writeFileSync(join(dir, 'lib.mol'), lib)
writeFileSync(join(dir, 'game.mol'), game)

const reg = {}
const sets = new Map()
const listeners = {}
class Range { constructor(a, b, c, d) { Object.assign(this, { start: { line: a, character: b }, end: { line: c, character: d } }) } }
class WorkspaceEdit { constructor() { this.edits = []; this.renames = [] } replace(uri, range, text) { this.edits.push({ uri: uri.toString(), range, text }) } renameFile(a, b) { this.renames.push([a.toString(), b.toString()]) } }
const Uri = { parse: (s) => ({ toString: () => s, fsPath: decodeURIComponent(s.replace('file://', '')) }) }
const vscode = {
  Range, WorkspaceEdit, Uri,
  Location: class { constructor(uri, range) { this.uri = uri.toString(); this.range = range } },
  Hover: class { constructor(contents, range) { this.contents = contents; this.range = range } },
  MarkdownString: class { constructor(value) { this.value = value } },
  DocumentSymbol: class { constructor(name, detail, kind, range, selectionRange) { Object.assign(this, { name, detail, kind, range, selectionRange, children: [] }) } },
  CompletionItem: class { constructor(label, kind) { Object.assign(this, { label, kind }) } },
  CodeAction: class { constructor(title, kind) { Object.assign(this, { title, kind }) } },
  CodeActionKind: { QuickFix: 'quickfix' },
  Diagnostic: class { constructor(range, message, severity) { Object.assign(this, { range, message, severity }) } },
  DiagnosticSeverity: { Error: 0, Warning: 1 },
  StatusBarAlignment: { Left: 1 },
  TextEdit: { replace: (range, newText) => ({ range, newText }) },
  languages: new Proxy({
    createDiagnosticCollection: (name) => ({ set: (u, d) => sets.set(name + ' ' + u.toString(), d), delete() {}, dispose() {} }),
  }, { get: (t, k) => t[k] || ((sel, provider) => { reg[k] = provider; return { dispose() {} } }) }),
  window: { createStatusBarItem: () => ({ text: '', show() {}, hide() {}, dispose() {} }) },
  workspace: new Proxy({
    getConfiguration: () => ({ get: (k, d) => (k === 'path' ? bin : d) }),
    workspaceFolders: [{ uri: { fsPath: dir, toString: () => pathToFileURL(dir).href } }],
    textDocuments: [],
  }, { get: (t, k) => (k in t ? t[k] : (f) => { listeners[k] = f; return { dispose() {} } }) }),
}
const load = Module._load
Module._load = function (request, ...rest) { return request === 'vscode' ? vscode : load.call(this, request, ...rest) }
const ext = require('../extension.js')

const doc = (name, text) => ({ uri: Uri.parse(pathToFileURL(join(dir, name)).href), languageId: 'molten', version: 1, getText: () => text })
const pos = (line, character) => ({ line, character })
let failed = 0, passed = 0
const check = (name, ok, why = '') => { if (ok) passed += 1; else { failed += 1; console.log(`FAIL  ${name} ${why}`) } }
const wait = async (f) => { for (let i = 0; i < 200 && !f(); i += 1) await new Promise((r) => setTimeout(r, 25)); return f() }

;(async () => {
  const context = { subscriptions: [] }
  const api = ext.activate(context)
  check('the server starts', await api.server.ready)
  const libDoc = doc('lib.mol', lib)
  const gameDoc = doc('game.mol', game)
  listeners.onDidOpenTextDocument(libDoc)
  listeners.onDidOpenTextDocument(gameDoc)
  const key = 'molten ' + libDoc.uri.toString()
  const diags = await wait(() => sets.get(key))
  const warning = diags && diags.find((d) => d.code === 'MOL0712')
  check('lint warnings reach Problems', warning && warning.severity === 1 && warning.range.start.line === 2 && warning.message.includes('why:'), JSON.stringify(diags))
  const actions = await reg.registerCodeActionsProvider.provideCodeActions(libDoc, warning.range, { diagnostics: [warning] })
  check('the quick fix renames in place', actions.length === 1 && actions[0].edit.edits.length === 2 && actions[0].edit.edits[0].text === 'MAX_SPEED', JSON.stringify(actions))
  const def = await reg.registerDefinitionProvider.provideDefinition(gameDoc, pos(5, 14))
  check('go to definition crosses files', def.length === 1 && def[0].uri === libDoc.uri.toString() && def[0].range.start.line === 4, JSON.stringify(def))
  const refs = await reg.registerReferenceProvider.provideReferences(libDoc, pos(4, 4), { includeDeclaration: true })
  check('find references sees both files', refs.length === 2, JSON.stringify(refs))
  const prep = await reg.registerRenameProvider.prepareRename(libDoc, pos(4, 4))
  check('rename starts on the name', prep && prep.placeholder === 'speed_of')
  const edit = await reg.registerRenameProvider.provideRenameEdits(libDoc, pos(4, 4), 'capped')
  check('rename edits both files', edit.edits.length === 2 && new Set(edit.edits.map((e) => e.uri)).size === 2, JSON.stringify(edit))
  let refused = ''
  try { await reg.registerRenameProvider.provideRenameEdits(libDoc, pos(4, 4), 'maxSpeed') } catch (e) { refused = e.message }
  check('a rename that would clash says why', refused.includes('already'), refused)
  const hover = await reg.registerHoverProvider.provideHover(libDoc, pos(5, 15))
  check('hover shows the const', hover && hover.contents.value.includes('const maxSpeed: i32'), JSON.stringify(hover))
  const symbols = await reg.registerDocumentSymbolProvider.provideDocumentSymbols(libDoc)
  check('the outline lists the file', symbols.map((s) => s.name).join(',') === 'maxSpeed,speed_of', JSON.stringify(symbols.map((s) => s.name)))
  const items = await reg.registerCompletionItemProvider.provideCompletionItems(gameDoc, pos(5, 13))
  check('completion after lib. lists its names', items.some((c) => c.label === 'speed_of'), JSON.stringify(items.map((c) => c.label)))
  for (const d of context.subscriptions) if (d && d.dispose) await d.dispose()
  console.log(`${passed} passed, ${failed} failed`)
  setTimeout(() => process.exit(failed === 0 ? 0 : 1), 200)
})()
