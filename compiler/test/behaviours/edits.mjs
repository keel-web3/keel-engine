// T03: actual edit envelopes/inverses, schema diagnostics and both generated typed readers.
import { createHash } from 'node:crypto'
import { readFileSync, writeFileSync } from 'node:fs'
import { join } from 'node:path'

export default async function edits({ root, game, entry, level, run, parse, check, compare, drive, normal }) {
  const initial = readFileSync(level, 'utf8')
  const hand = JSON.stringify(JSON.parse(initial), null, '\t').replaceAll('\n', '\r\n') + '\r\n  '
  writeFileSync(level, hand)
  const query = () => parse(run('behaviours', entry, '--json'))
  const call = (op) => parse(run('edit', entry, typeof op === 'string' ? op : JSON.stringify(op), '--json'))
  const stack = []
  const apply = (op) => {
    const before = readFileSync(level, 'utf8'), result = call(op), after = readFileSync(level, 'utf8')
    check(`behaviour edits: ${op.op} succeeds through CLI`, result?.ok === true && result.inverse?.op === '_restore-behaviour-level', JSON.stringify(result))
    if (result?.ok) stack.push({ before, after, inverse: result.inverse, op: op.op })
    return result
  }
  const refuse = (name, op) => {
    const before = readFileSync(level, 'utf8'), result = call(op)
    check(`behaviour edits: ${name} refuses before any write`, result?.ok === false && readFileSync(level, 'utf8') === before && result.diagnostics?.length > 0, JSON.stringify(result))
  }
  const first = query()
  check('behaviour schema: one versioned query gives compiled ownership and typed fields', first?.schema === 'molten-behaviours@1' && first.canPlay === true && first.modules.some((m) => m.name === 'behaviours.booster') && first.files.some((f) => f.module === 'behaviours.base' && f.parsed), JSON.stringify(first))
  const meta = first.behaviours.find((b) => b.table === 'Booster')
  const fields = Object.fromEntries(meta.fields.map((f) => [f.name, f]))
  check('behaviour schema: actual f32/f64/Vec3 bounds and rounded constant defaults', fields.narrow.type.floatBits === 32 && fields.wide.type.floatBits === 64 && fields.offset.type.element.floatBits === 64 && fields.narrow.defaultKnown && fields.narrow.default === Math.fround(0.1), JSON.stringify(fields))
  check('behaviour schema: owner-dependent default stays unknown with its expression', fields.born.defaultKnown === false && fields.born.default === null && fields.born.defaultExpression === 'owner_key', JSON.stringify(fields.born))
  const ids = []
  for (const key of [0, 1, 2]) {
    const result = apply({ op: 'attach-behaviour', owner: { kind: 'Ship', key }, behaviour: 'behaviours.booster.Booster', fields: {} })
    ids.push(result?.op?.id)
    const q = query()
    check(`behaviour edits: placed/locked/generated owner ${key} reloads in a fresh process`, result?.op?.id === key + 1 && q?.attachments.some((a) => a.id === key + 1 && a.owner.kind === 'Ship' && a.owner.key === key), JSON.stringify(q))
  }
  refuse('duplicate id', { op: 'attach-behaviour', id: ids[0], owner: { kind: 'Ship', key: 0 }, behaviour: 'behaviours.booster.Booster', fields: {} })
  refuse('missing owner', { op: 'attach-behaviour', owner: { kind: 'Ship', key: 999 }, behaviour: 'behaviours.booster.Booster', fields: {} })
  refuse('missing behaviour', { op: 'attach-behaviour', owner: { kind: 'Ship', key: 0 }, behaviour: 'missing.Booster', fields: {} })
  refuse('unsafe op metadata', { op: 'detach-behaviour', id: ids[0], path: '/ignored' })
  refuse('unsafe owner metadata', { op: 'attach-behaviour', owner: { kind: 'Ship', key: 0, row: 0 }, behaviour: 'behaviours.booster.Booster', fields: {} })
  refuse('missing id', { op: 'detach-behaviour', id: 999 })
  refuse('invalid reorder', { op: 'reorder-behaviour', id: ids[0], index: 999 })
  for (const [field, value] of Object.entries({ power: 4, label: 'typed "value"', offset: [-9.5, 4.25, -1200], colour: { r: 255, g: 2, b: 3, a: 128 }, target: { kind: 'Ship', key: 2 }, mode: 'boost', narrow: 0.1, wide: 3.5, maybe: 0.1, born: 12 })) {
    apply({ op: 'set-behaviour-field', id: ids[0], field, value })
    const v = query()?.attachments.find((a) => a.id === ids[0])?.values.find((v) => v.name === field)
    check(`behaviour schema: ${field} retains override and typed effective value after reload`, v?.overridden === true && JSON.stringify(v.override) === JSON.stringify(value) && v.effectiveKnown === true && JSON.stringify(v.effective) === JSON.stringify(field === 'narrow' || field === 'maybe' ? Math.fround(value) : value), JSON.stringify(v))
  }
  apply({ op: 'reset-behaviour-field', id: ids[0], field: 'power' })
  let value = query().attachments.find((a) => a.id === ids[0]).values.find((v) => v.name === 'power')
  check('behaviour edits: reset exposes the inherited default and removes only the override', !value.overridden && value.defaultKnown && value.default === 2 && value.effective === 2, JSON.stringify(value))
  apply({ op: 'set-behaviour-field', id: ids[0], field: 'target', value: null })
  value = query().attachments.find((a) => a.id === ids[0]).values.find((v) => v.name === 'target')
  check('behaviour schema: explicit null is a known override', value.overridden && value.override === null && value.effectiveKnown && value.effective === null, JSON.stringify(value))
  for (const field of ['target', 'born']) apply({ op: 'reset-behaviour-field', id: ids[0], field })
  value = query().attachments.find((a) => a.id === ids[0]).values.find((v) => v.name === 'born')
  check('behaviour schema: reset restores unknown dynamic default without inventing its value', !value.overridden && !value.effectiveKnown && !value.defaultKnown && value.effective === null, JSON.stringify(value))
  for (const [name, field, value] of [['unknown field', 'missing', 1], ['wrong number', 'power', 'no'], ['enum', 'mode', 'missing'], ['reference', 'target', { kind: 'Ship', key: 999 }], ['colour', 'colour', { r: 256, g: 0, b: 0, a: 255 }]]) refuse(name, { op: 'set-behaviour-field', id: ids[0], field, value })
  refuse('unknown reset field', { op: 'reset-behaviour-field', id: ids[0], field: 'missing' })
  const beforeOrder = compare('edited attachments before reorder', `reload ${level}\nsnapshot\ntick\nsnapshot\ntick\nsnapshot\n`)
  apply({ op: 'reorder-behaviour', id: ids[2], index: 0 })
  const afterOrder = compare('edited attachments after reorder', `reload ${level}\nsnapshot\ntick\nsnapshot\ntick\nsnapshot\n`)
  check('behaviour edits: reorder changes display order and preserves all checked runtime state', query().attachments[0].id === ids[2] && JSON.stringify(beforeOrder.map(normal)) === JSON.stringify(afterOrder.map(normal)))
  apply({ op: 'detach-behaviour', id: ids[1] })
  check('behaviour edits: detach removes precisely its stable id', !query().attachments.some((a) => a.id === ids[1]))
  refuse('stale inverse', { ...stack[0].inverse })
  const unrelated = JSON.parse(readFileSync(level, 'utf8')); unrelated.things[0].key = 99
  refuse('inverse changing unrelated content', { op: '_restore-behaviour-level', expected: createHash('sha256').update(readFileSync(level)).digest('hex'), text: JSON.stringify(unrelated) })
  for (const step of [...stack].reverse()) {
    const undo = call(step.inverse)
    check(`behaviour edits: ${step.op} undo restores EXACT bytes`, undo?.ok === true && readFileSync(level, 'utf8') === step.before, JSON.stringify(undo))
    const redo = call(undo.inverse)
    check(`behaviour edits: ${step.op} redo restores EXACT bytes`, redo?.ok === true && readFileSync(level, 'utf8') === step.after, JSON.stringify(redo))
    const back = call(redo.inverse)
    check(`behaviour edits: ${step.op} redo inverse restores EXACT bytes`, back?.ok === true && readFileSync(level, 'utf8') === step.before, JSON.stringify(back))
  }
  check('behaviour edits: full undo restores the original hand formatting and CRLF bytes', readFileSync(level, 'utf8') === hand)
  const unchanged = readFileSync(level, 'utf8')
  const noop = call({ op: 'reset-behaviour-field', id: 41, field: 'power' })
  check('behaviour edits: no-op preserves original bytes and changed:false', noop?.ok && noop.changed === false && readFileSync(level, 'utf8') === unchanged, JSON.stringify(noop))

  const overflow = [['f32', 'narrow', '3.402823466385289e38'], ['negative f32', 'narrow', '-3.402823466385289e38'], ['f64', 'wide', '1e400'], ['optional', 'maybe', '1e400'], ['Vec3', 'offset', '[0,1e400,0]']]
  for (const [name, field, raw] of overflow) {
    refuse(`${name} overflow`, JSON.stringify({ op: 'set-behaviour-field', id: 17, field, value: 'RAW' }).replace('"RAW"', raw))
    const changed = JSON.parse(initial); changed.behaviours[1].fields[field] = 'RAW'
    const file = join(game, `overflow-${field}-${name.replaceAll(' ', '-')}.level.json`)
    writeFileSync(file, JSON.stringify(changed).replace('"RAW"', raw))
    const lines = compare(`${name} overflow refusal`, `level ${file}\nsnapshot\n`)
    check(`behaviour floats: both readers refuse ${name} overflow before writes`, lines[0].startsWith('level:MOL1603:'), lines.join('\n'))
  }
  const boundary = JSON.parse(initial)
  Object.assign(boundary.behaviours[1].fields, { narrow: 3.4028234663852886e38, wide: Number.MAX_VALUE, maybe: -3.4028234663852886e38, offset: [Number.MAX_VALUE, -Number.MAX_VALUE, 0] })
  const boundaryFile = join(game, 'ieee-boundary.level.json'); writeFileSync(boundaryFile, JSON.stringify(boundary))
  const boundaryStates = compare('finite IEEE limits', `reload ${boundaryFile}\nsnapshot\n`)
  check('behaviour floats: exact finite boundaries survive native/TS conversion', boundaryStates[0] === 'reload:' && JSON.parse(boundaryStates[1]).tables.find((t) => t.name === 'Booster').columns.narrow[0] === Math.fround(3.4028234663852886e38))
  for (const [field, raw] of [['wide', '1.7976931348623158e308'], ['narrow', '3.4028234663852886e38']]) {
    const result = call(JSON.stringify({ op: 'set-behaviour-field', id: 17, field, value: 'RAW' }).replace('"RAW"', raw))
    check(`behaviour floats: ${field} boundary follows binary64 JSON rounding`, result?.ok === true, JSON.stringify(result))
    if (result?.ok) check(`behaviour floats: ${field} boundary inverse restores original bytes`, call(result.inverse)?.ok && readFileSync(level, 'utf8') === unchanged)
  }
  const base = join(game, 'base.mol'), source = readFileSync(base, 'utf8'), line = source.slice(0, source.indexOf('var power: num = 1')).split('\n').length
  writeFileSync(base, source.replace('  on tune', '  var birth_tick: i64 = tick\n  always birth_tick >= 0\n\n  on tune'))
  const unlowered = query()
  const birth = unlowered?.behaviours.find((b) => b.table === 'Base')?.fields.find((f) => f.name === 'birth_tick')
  check('behaviour schema: unsupported dynamic initializer keeps its unknown expression and compiler refusal', unlowered?.canPlay === false && birth?.defaultKnown === false && birth.defaultExpression === 'tick' && unlowered.diagnostics.some((d) => d.code === 'MOL0601'), JSON.stringify(unlowered))
  check('behaviour schema: check/Play build reject the same actual lowering failure', parse(run('check', entry, '--json'))?.diagnostics?.some((d) => d.code === 'MOL0601') && parse(run('build', '--target', 'cpp', '--play', entry, '-o', join(root, 'unlowered-schema-build'), '--json'))?.diagnostics?.some((d) => d.code === 'MOL0601'))
  check('behaviour schema: ordinary build also refuses the same lowering failure', parse(run('build', '--target', 'cpp', entry, '-o', join(root, 'unlowered-ordinary-build'), '--json'))?.diagnostics?.some((d) => d.code === 'MOL0601'))
  refuse('unsupported source initializer', { op: 'set-behaviour-field', id: 17, field: 'power', value: 4 })
  writeFileSync(base, source)
  for (const [name, broken, code] of [['type', source.replace('var power: num = 1', 'var power: num = "bad"'), 'MOL0301'], ['parser', source.replace('var power: num = 1', 'var power num = 1'), 'MOL0110']]) {
    writeFileSync(base, broken)
    const result = query()
    check(`behaviour schema: broken ${name} keeps SAME versioned schema and available metadata`, result?.schema === 'molten-behaviours@1' && result.canPlay === false && result.ok === false && result.attachments.length === 2 && result.modules.length > 0 && result.behaviours.some((b) => b.module === 'behaviours.booster'), JSON.stringify(result))
    if (name === 'parser') check('behaviour schema: partial parser metadata keeps the actual written type unresolved', result.behaviours.find((b) => b.table === 'Booster').fields.some((f) => f.writtenType === 'Mode' && f.type.kind === 'unresolved'))
    check(`behaviour schema: broken ${name} has original base code/line and structured object`, result?.diagnostics?.some((d) => d.code === code && d.file === base && d.span.line === line && d.owner?.kind === 'Ship' && d.owner.key === 0 && d.attachmentId === 17), JSON.stringify(result))
    const contextual = result?.diagnostics?.filter((d) => d.code === 'MOL1602') ?? []
    check(`behaviour schema: broken ${name} context names its own attachment`, contextual.length > 0 && contextual.every((d) => d.message.includes(`${d.owner?.kind}#${d.owner?.key} attachment ${d.attachmentId} (`)), JSON.stringify(contextual))
    check(`behaviour schema: check/build refuse the same broken ${name} code`, parse(run('check', entry, '--json'))?.diagnostics?.some((d) => d.code === code) && parse(run('build', '--target', 'cpp', entry, '-o', join(root, 'broken-schema-build'), '--json'))?.diagnostics?.some((d) => d.code === code))
    writeFileSync(base, source)
  }
  check('behaviour schema: repaired source can play and all hand-formatted bytes remain', query()?.canPlay === true && readFileSync(level, 'utf8') === hand)
  writeFileSync(level, initial)
}
