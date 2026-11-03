// Molten for VS Code: `molten fmt` as the formatter, so a save leaves the file in the one format.
'use strict'
const vscode = require('vscode')
const { moltenPath, formatText } = require('./format')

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
  return { provider }
}

function deactivate() {}

module.exports = { activate, deactivate }
