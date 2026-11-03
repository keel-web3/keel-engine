// The extension's formatter under plain node, with a stand-in for the vscode API.
// node test/format.test.cjs MOLTEN_BIN EXAMPLES_DIR MESSY EXPECTED
'use strict'
const Module = require('node:module')
const { readFileSync, readdirSync } = require('node:fs')
const { join } = require('node:path')
const [bin, examples, messyPath, expectedPath] = process.argv.slice(2)

const state = { problems: new Map(), status: '', provider: null, settings: { path: bin, formatOnSave: true, lsp: false }, willSave: null }
class Range { constructor(a, b, c, d) { Object.assign(this, typeof a === 'object' ? { start: a, end: b } : { start: { line: a, character: b }, end: { line: c, character: d } }) } }
const vscode = {
  Range,
  Diagnostic: class { constructor(range, message, severity) { Object.assign(this, { range, message, severity }) } },
  DiagnosticSeverity: { Error: 0 },
  StatusBarAlignment: { Left: 1 },
  TextEdit: { replace: (range, newText) => ({ range, newText }) },
  languages: {
    createDiagnosticCollection: () => ({ set: (u, d) => state.problems.set(u.toString(), d), delete: (u) => state.problems.delete(u.toString()), dispose() {} }),
    registerDocumentFormattingEditProvider: (selector, provider) => { state.provider = provider; return { dispose() {} } },
  },
  window: { createStatusBarItem: () => ({ set text(t) { state.status = t }, get text() { return state.status }, show() {}, hide() { state.status = '' }, dispose() {} }) },
  workspace: {
    getConfiguration: () => ({ get: (k, d) => (k in state.settings ? state.settings[k] : d) }),
    onWillSaveTextDocument: (f) => { state.willSave = f; return { dispose() {} } },
    onDidSaveTextDocument: () => ({ dispose() {} }),
  },
}
const load = Module._load
Module._load = function (request, ...rest) { return request === 'vscode' ? vscode : load.call(this, request, ...rest) }
require('../extension.js').activate({ subscriptions: [] })

function doc(text, name) {
  const uri = { fsPath: name, toString: () => 'file://' + name }
  return {
    uri, languageId: 'molten', getText: () => text,
    positionAt: (offset) => { const before = text.slice(0, offset).split('\n'); return { line: before.length - 1, character: before[before.length - 1].length } },
  }
}

let failed = 0, passed = 0
const check = (name, ok, why = '') => { if (ok) passed += 1; else { failed += 1; console.log(`FAIL  ${name} ${why}`) } }
;(async () => {
  for (const f of readdirSync(examples).filter((n) => n.endsWith('.mol'))) {
    const text = readFileSync(join(examples, f), 'utf8')
    const edits = await state.provider.provideDocumentFormattingEdits(doc(text, join(examples, f)))
    check(`a formatted ${f} gets no edit`, edits.length === 0, JSON.stringify(edits).slice(0, 200))
  }
  const messy = readFileSync(messyPath, 'utf8')
  const edits = await state.provider.provideDocumentFormattingEdits(doc(messy, '/x/messy.mol'))
  check('a messy file gets one whole-document edit', edits.length === 1 && edits[0].newText === readFileSync(expectedPath, 'utf8'))
  check('that edit covers the whole document', edits[0] && edits[0].range.start.line === 0 && edits[0].range.end.line === messy.split('\n').length - 1)
  const broken = await state.provider.provideDocumentFormattingEdits(doc('module bad\n\nfn f( -> i32 {\n', '/x/bad.mol'))
  const problems = state.problems.get('file:///x/bad.mol') || []
  check('a file that does not parse is left alone', broken.length === 0)
  check('its error goes to Problems with the MOL code', problems.length > 0 && /^MOL\d+$/.test(problems[0].code) && problems[0].range.start.line === 2, JSON.stringify(problems))
  check('and to the status bar', state.status.includes('MOL'), state.status)
  await state.provider.provideDocumentFormattingEdits(doc(readFileSync(expectedPath, 'utf8'), '/x/bad.mol'))
  check('a good format clears the problem', !state.problems.has('file:///x/bad.mol') && state.status === '')
  state.settings.formatOnSave = false
  const d = doc(messy, '/x/save.mol')
  state.willSave({ document: d })
  check('molten.formatOnSave false declines a save', (await state.provider.provideDocumentFormattingEdits(d)).length === 0)
  state.settings.formatOnSave = true
  state.settings.path = '/nonexistent/molten'
  const missing = await state.provider.provideDocumentFormattingEdits(doc(messy, '/x/m.mol'))
  check('a missing binary leaves the text and says so', missing.length === 0 && state.status.includes('molten.path'), state.status)
  console.log(`${passed} passed, ${failed} failed`)
  process.exit(failed === 0 ? 0 : 1)
})()
