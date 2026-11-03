// A small language-server client for `molten lsp`: JSON-RPC with Content-Length framing over the child's stdio.
// No vscode here and no npm packages, so it runs under plain node too.
'use strict'
const { spawn } = require('node:child_process')

class LspClient {
  constructor(binary, args = ['lsp'], options = {}) {
    this.binary = binary
    this.args = args
    this.options = options
    this.next = 1
    this.waiting = new Map()
    this.handlers = new Map()
    this.buffer = Buffer.alloc(0)
    this.child = null
    this.dead = null  // Why the server stopped, once it has.
  }

  // Resolves with the server's capabilities, or rejects if it can't start.
  start(rootUri, initializationOptions) {
    return new Promise((resolve, reject) => {
      let child
      try {
        child = spawn(this.binary, this.args, { stdio: ['pipe', 'pipe', 'pipe'], ...this.options })
      } catch (e) {
        return reject(new Error(`can't run ${this.binary}: ${e.message}`))
      }
      this.child = child
      child.on('error', (e) => this.stop(`can't run ${this.binary}: ${e.message}`, reject))
      child.on('exit', (code) => this.stop(`molten lsp exited with ${code}`, reject))
      child.stdout.on('data', (chunk) => this.read(chunk))
      child.stderr.on('data', () => {})
      child.stdin.on('error', () => {})
      this.request('initialize', { processId: process.pid, rootUri: rootUri || null, capabilities: {}, initializationOptions: initializationOptions || {} }, 10000).then((r) => {
        this.notify('initialized', {})
        resolve(r.capabilities || {})
      }, reject)
    })
  }

  stop(why, reject) {
    if (this.dead) return
    this.dead = why
    for (const [, w] of this.waiting) w.reject(new Error(why))
    this.waiting.clear()
    if (reject) reject(new Error(why))
  }

  read(chunk) {
    this.buffer = Buffer.concat([this.buffer, chunk])
    while (true) {
      const head = this.buffer.indexOf('\r\n\r\n')
      if (head < 0) return
      const match = /Content-Length: (\d+)/i.exec(this.buffer.slice(0, head).toString())
      if (!match) {
        this.buffer = this.buffer.slice(head + 4)
        continue
      }
      const length = Number(match[1])
      if (this.buffer.length < head + 4 + length) return
      let msg
      try {
        msg = JSON.parse(this.buffer.slice(head + 4, head + 4 + length).toString('utf8'))
      } catch {
        msg = null
      }
      this.buffer = this.buffer.slice(head + 4 + length)
      if (!msg) continue
      if (msg.id !== undefined && this.waiting.has(msg.id) && !msg.method) {
        const w = this.waiting.get(msg.id)
        this.waiting.delete(msg.id)
        clearTimeout(w.timer)
        if (msg.error) w.reject(Object.assign(new Error(msg.error.message), { code: msg.error.code }))
        else w.resolve(msg.result)
      } else if (msg.method && this.handlers.has(msg.method)) {
        this.handlers.get(msg.method)(msg.params)
      }
    }
  }

  write(msg) {
    if (this.dead || !this.child) return
    const body = JSON.stringify({ jsonrpc: '2.0', ...msg })
    this.child.stdin.write(`Content-Length: ${Buffer.byteLength(body)}\r\n\r\n${body}`)
  }

  request(method, params, timeoutMs = 5000) {
    if (this.dead) return Promise.reject(new Error(this.dead))
    return new Promise((resolve, reject) => {
      const id = this.next++
      const timer = setTimeout(() => {
        this.waiting.delete(id)
        reject(new Error(`molten lsp took longer than ${timeoutMs} ms on ${method}`))
      }, timeoutMs)
      this.waiting.set(id, { resolve, reject, timer })
      this.write({ id, method, params })
    })
  }

  notify(method, params) {
    this.write({ method, params })
  }

  on(method, handler) {
    this.handlers.set(method, handler)
  }

  async shutdown() {
    if (this.dead || !this.child) return
    try {
      await this.request('shutdown', null, 2000)
    } catch {}
    this.notify('exit', null)
  }
}

module.exports = { LspClient }
