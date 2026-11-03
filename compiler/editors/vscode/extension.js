// Molten for VS Code: `molten fmt` as the formatter, so a save leaves the file in the one format, and the
// compiler's own language server for diagnostics, quick fixes, definition, references, rename, hover,
// outline and completion.
'use strict'
const vscode = require('vscode')
const { moltenPath, formatText } = require('./format')
const { LspClient } = require('./lsp_client')

const TIME_LIMIT_MS = 3000

function activate(context) {
  const problems = vscode.languages.createDiagnosticCollection('molten-fmt')
  const status = vscode.window.createStatusBarItem(vscode.StatusBarAlignment.Left)
  context.subscriptions.push(problems, status)
  // A save in progress, so `molten.formatOnSave: false` can decline the format that VS Code asks for on save.
  const saving = new Set()
  context.subscriptions.push(
    vscode.workspace.onWillSaveTextDocument((e) => {
      if (e.document.languageId === 'molten') saving.add(e.document.uri.toString())
    }),
    vscode.workspace.onDidSaveTextDocument((d) => saving.delete(d.uri.toString())),
  )

  const provider = {
    async provideDocumentFormattingEdits(document) {
      const config = vscode.workspace.getConfiguration('molten', document.uri)
      if (saving.has(document.uri.toString()) && !config.get('formatOnSave', true)) return []
      const text = document.getText()
      const result = await formatText(moltenPath(config.get('path', '')), text, document.uri.fsPath, TIME_LIMIT_MS)
      if (!result.ok) {
        problems.set(document.uri, result.diagnostics.map((d) => {
          const range = new vscode.Range(d.span.line - 1, d.span.col - 1, d.span.endLine - 1, Math.max(d.span.endCol - 1, d.span.col))
          const item = new vscode.Diagnostic(range, `${d.message}\nwhy: ${d.why}\nfix: ${d.fix}`, vscode.DiagnosticSeverity.Error)
          item.code = d.code
          item.source = 'molten fmt'
          return item
        }))
        status.text = `$(error) molten fmt: ${result.error}`
        status.show()
        return []
      }
      problems.delete(document.uri)
      status.hide()
      if (result.text === text) return []
      const whole = new vscode.Range(document.positionAt(0), document.positionAt(text.length))
      return [vscode.TextEdit.replace(whole, result.text)]
    },
  }
  context.subscriptions.push(vscode.languages.registerDocumentFormattingEditProvider({ language: 'molten' }, provider))
  const server = startServer(context, status)
  return { provider, server }
}

// --- The language server. ---

function startServer(context, status) {
  const config = vscode.workspace.getConfiguration('molten')
  if (!config.get('lsp', true)) return null
  const folder = vscode.workspace.workspaceFolders && vscode.workspace.workspaceFolders[0]
  // molten.engine: what ${KEEL_ENGINE} means in molten.json, for a VS Code that didn't start from a shell that sets it.
  const engine = config.get('engine', '')
  const env = engine ? { ...process.env, KEEL_ENGINE: engine } : process.env
  const client = new LspClient(moltenPath(config.get('path', '')), ['lsp'], { cwd: folder ? folder.uri.fsPath : undefined, env })
  const lint = vscode.languages.createDiagnosticCollection('molten')
  const published = new Map()  // uri -> the server's diagnostics, so a quick fix can send back their data.
  context.subscriptions.push(lint, { dispose: () => client.shutdown() })

  // Module folders for a project whose molten.json names none: the same as MOLTEN_PATH on the command line.
  const modulePaths = config.get('modulePaths', []).filter((p) => typeof p === 'string' && p.length > 0)
  context.subscriptions.push(vscode.workspace.onDidChangeConfiguration((e) => {
    if (e.affectsConfiguration('molten.modulePaths') || e.affectsConfiguration('molten.engine') || e.affectsConfiguration('molten.path') || e.affectsConfiguration('molten.lsp')) {
      vscode.window.showInformationMessage('Molten: reload the window to start molten lsp with the new settings.')
    }
  }))
  const ready = client.start(folder ? folder.uri.toString() : null, { modulePaths }).then(
    () => true,
    (e) => {
      status.text = `$(warning) molten lsp: ${e.message}. Set molten.path to a molten with \`lsp\`.`
      status.show()
      return false
    },
  )

  const range = (r) => new vscode.Range(r.start.line, r.start.character, r.end.line, r.end.character)
  const position = (p) => ({ line: p.line, character: p.character })
  const doc = (d) => ({ uri: d.uri.toString() })
  const location = (l) => new vscode.Location(vscode.Uri.parse(l.uri), range(l.range))

  client.on('textDocument/publishDiagnostics', (params) => {
    published.set(params.uri, params.diagnostics)
    lint.set(vscode.Uri.parse(params.uri), params.diagnostics.map((d) => {
      const why = d.data && d.data.why ? `\nwhy: ${d.data.why}\nfix: ${d.data.fix}` : ''
      const item = new vscode.Diagnostic(range(d.range), d.message + why, d.severity === 1 ? vscode.DiagnosticSeverity.Error : vscode.DiagnosticSeverity.Warning)
      item.code = d.code
      item.source = 'molten'
      return item
    }))
  })

  const isMolten = (d) => d.languageId === 'molten'
  const open = (d) => isMolten(d) && client.notify('textDocument/didOpen', { textDocument: { uri: d.uri.toString(), languageId: 'molten', version: d.version, text: d.getText() } })
  ready.then((ok) => ok && vscode.workspace.textDocuments.forEach(open))
  context.subscriptions.push(
    vscode.workspace.onDidOpenTextDocument((d) => ready.then((ok) => ok && open(d))),
    vscode.workspace.onDidChangeTextDocument((e) => ready.then((ok) => ok && isMolten(e.document) &&
      client.notify('textDocument/didChange', { textDocument: { uri: e.document.uri.toString(), version: e.document.version }, contentChanges: [{ text: e.document.getText() }] }))),
    vscode.workspace.onDidSaveTextDocument((d) => ready.then((ok) => ok && isMolten(d) && client.notify('textDocument/didSave', { textDocument: doc(d) }))),
    vscode.workspace.onDidCloseTextDocument((d) => ready.then((ok) => ok && isMolten(d) && client.notify('textDocument/didClose', { textDocument: doc(d) }))),
  )

  const ask = async (method, params) => ((await ready) ? client.request(method, params) : null)
  const editOf = (w) => {
    const edit = new vscode.WorkspaceEdit()
    if (!w) return edit
    for (const [uri, edits] of Object.entries(w.changes || {})) for (const e of edits) edit.replace(vscode.Uri.parse(uri), range(e.range), e.newText)
    for (const c of w.documentChanges || []) {
      if (c.kind === 'rename') edit.renameFile(vscode.Uri.parse(c.oldUri), vscode.Uri.parse(c.newUri))
      else for (const e of c.edits) edit.replace(vscode.Uri.parse(c.textDocument.uri), range(e.range), e.newText)
    }
    return edit
  }
  const symbol = (s) => {
    const out = new vscode.DocumentSymbol(s.name, s.detail || '', s.kind - 1, range(s.range), range(s.selectionRange))
    out.children = (s.children || []).map(symbol)
    return out
  }
  const language = { language: 'molten' }
  context.subscriptions.push(
    vscode.languages.registerDefinitionProvider(language, {
      async provideDefinition(d, p) { return ((await ask('textDocument/definition', { textDocument: doc(d), position: position(p) })) || []).map(location) },
    }),
    vscode.languages.registerReferenceProvider(language, {
      async provideReferences(d, p, c) { return ((await ask('textDocument/references', { textDocument: doc(d), position: position(p), context: { includeDeclaration: !!(c && c.includeDeclaration) } })) || []).map(location) },
    }),
    vscode.languages.registerRenameProvider(language, {
      async prepareRename(d, p) {
        const r = await ask('textDocument/prepareRename', { textDocument: doc(d), position: position(p) })
        return r ? { range: range(r.range), placeholder: r.placeholder } : null
      },
      async provideRenameEdits(d, p, newName) { return editOf(await ask('textDocument/rename', { textDocument: doc(d), position: position(p), newName })) },
    }),
    vscode.languages.registerHoverProvider(language, {
      async provideHover(d, p) {
        const h = await ask('textDocument/hover', { textDocument: doc(d), position: position(p) })
        return h ? new vscode.Hover(new vscode.MarkdownString(h.contents.value), h.range ? range(h.range) : undefined) : null
      },
    }),
    vscode.languages.registerDocumentSymbolProvider(language, {
      async provideDocumentSymbols(d) { return ((await ask('textDocument/documentSymbol', { textDocument: doc(d) })) || []).map(symbol) },
    }),
    vscode.languages.registerCompletionItemProvider(language, {
      async provideCompletionItems(d, p) { return ((await ask('textDocument/completion', { textDocument: doc(d), position: position(p) })) || []).map((c) => new vscode.CompletionItem(c.label, c.kind - 1)) },
    }, '.'),
    vscode.languages.registerCodeActionsProvider(language, {
      async provideCodeActions(d, r, context) {
        const mine = (published.get(d.uri.toString()) || []).filter((s) => context.diagnostics.some((v) =>
          v.code === s.code && v.range.start.line === s.range.start.line && v.range.start.character === s.range.start.character))
        if (!mine.length) return []
        const actions = (await ask('textDocument/codeAction', { textDocument: doc(d), range: { start: position(r.start), end: position(r.end) }, context: { diagnostics: mine } })) || []
        return actions.map((a) => {
          const action = new vscode.CodeAction(a.title, vscode.CodeActionKind.QuickFix)
          action.edit = editOf(a.edit)
          action.isPreferred = !!a.isPreferred
          return action
        })
      },
    }),
  )
  return { client, ready, published }
}

function deactivate() {}

module.exports = { activate, deactivate }
