// Changes one value in a JSON file's text and leaves the rest as the person wrote it: their spacing, their order, an
// entry kept on one line. A new member copies the layout of the ones beside it. [private]

/** The text's values with where each starts and ends, so an edit can splice just that span. */
function parse(text) {
  let i = 0
  const ws = () => { while (i < text.length && /\s/.test(text[i])) i += 1 }
  const fail = (what) => { throw new Error(`${what} at ${i}`) }
  const str = () => {
    const start = i
    if (text[i] !== '"') fail('expected a string')
    i += 1
    while (i < text.length && text[i] !== '"') i += text[i] === '\\' ? 2 : 1
    i += 1
    return JSON.parse(text.slice(start, i))
  }
  const value = () => {
    ws()
    const start = i, c = text[i]
    if (c === '{') {
      i += 1
      const members = []
      ws()
      if (text[i] !== '}') {
        for (;;) {
          ws()
          const keyStart = i, key = str()
          ws()
          if (text[i] !== ':') fail('expected :')
          i += 1
          members.push({ key, keyStart, value: value() })
          ws()
          if (text[i] === ',') { i += 1; continue }
          if (text[i] !== '}') fail('expected }')
          break
        }
      }
      i += 1
      return { type: 'object', start, end: i, members }
    }
    if (c === '[') {
      i += 1
      const items = []
      ws()
      if (text[i] !== ']') {
        for (;;) {
          items.push(value())
          ws()
          if (text[i] === ',') { i += 1; continue }
          if (text[i] !== ']') fail('expected ]')
          break
        }
      }
      i += 1
      return { type: 'array', start, end: i, items }
    }
    if (c === '"') { const s = str(); return { type: 'string', start, end: i, value: s } }
    const m = /^(-?\d[\d.eE+-]*|true|false|null)/.exec(text.slice(i))
    if (!m) fail('expected a value')
    i += m[0].length
    return { type: 'literal', start, end: i, value: JSON.parse(m[0]) }
  }
  const root = value()
  ws()
  if (i < text.length) fail('more after the end')
  return root
}

const splice = (text, from, to, put) => text.slice(0, from) + put + text.slice(to)

/** Sets `key` in an object node to `json` (already a JSON string), or adds it after the last member in their layout. */
function setMember(text, obj, key, json) {
  const m = obj.members.find((x) => x.key === key)
  if (m) return splice(text, m.value.start, m.value.end, json)
  const put = `${JSON.stringify(key)}: ${json}`
  if (!obj.members.length) return splice(text, obj.start, obj.end, `{ ${put} }`)
  const last = obj.members[obj.members.length - 1]
  const multiline = text.slice(obj.start, obj.members[0].keyStart).includes('\n')
  const lineStart = text.lastIndexOf('\n', last.keyStart) + 1
  return splice(text, last.value.end, last.value.end, multiline ? `,\n${text.slice(lineStart, last.keyStart)}${put}` : `, ${put}`)
}

/** Takes `key` out of an object node, with the comma that joined it. */
function removeMember(text, obj, key) {
  const k = obj.members.findIndex((x) => x.key === key)
  if (k < 0) return text
  const m = obj.members[k]
  if (obj.members.length === 1) return splice(text, obj.start, obj.end, '{}')
  if (k > 0) return splice(text, obj.members[k - 1].value.end, m.value.end, '')
  return splice(text, m.keyStart, obj.members[1].keyStart, '')
}

/** Sets or clears (`undefined`) a top-level key. */
function setTop(text, key, value) {
  const root = parse(text)
  return value === undefined ? removeMember(text, root, key) : setMember(text, root, key, JSON.stringify(value))
}

/** Sets or clears a key on the `targets` entry naming `name`. A bare `"gbc"` becomes `{ "target": "gbc", … }`, and back
 *  when only its name is left. A name the list doesn't have is refused: adding it would turn a machine on. */
function setTarget(text, name, key, value) {
  const root = parse(text)
  const list = root.members.find((m) => m.key === 'targets')?.value
  if (list?.type !== 'array') return { error: 'molten.json has no targets list' }
  const item = list.items.find((x) => (x.type === 'string' && x.value === name) || (x.type === 'object' && x.members.some((m) => m.key === 'target' && m.value.value === name)))
  if (!item) return { error: `molten.json's targets don't name ${name}` }
  if (item.type === 'string') {
    if (value === undefined) return { text }
    return { text: splice(text, item.start, item.end, `{ "target": ${JSON.stringify(name)}, ${JSON.stringify(key)}: ${JSON.stringify(value)} }`) }
  }
  if (value !== undefined) return { text: setMember(text, item, key, JSON.stringify(value)) }
  const out = removeMember(text, item, key)
  const left = parse(out).members.find((m) => m.key === 'targets').value.items.find((x) => x.start === item.start)
  return { text: left.members.length === 1 && left.members[0].key === 'target' ? splice(out, left.start, left.end, JSON.stringify(name)) : out }
}

module.exports = { parse, setTop, setTarget }
