// TS twin of behaviour_runtime.hpp. The focused gate compares both real table readers.
#include "behaviours.hpp"
#include "json.hpp"

namespace molten {
std::string behaviour_level_ts(std::string code, const Project& project, bool typed) {
  if (!has_behaviours(project)) return code;
  auto replace = [](std::string& text, const std::string& from, const std::string& to) {
    const size_t at = text.find(from);
    if (at != std::string::npos) text.replace(at, from.size(), to);
  };
  std::string helper = "const behaviour_schema$" + std::string(typed ? ": any" : "") + " = " + write_lj(behaviour_schema(project, false)) + "\n";
  helper += "export function behaviour_schema()" + std::string(typed ? ": any" : "") + " { return behaviour_schema$ }\n";
  helper += R"TS(
function behaviour_keys$(v$T, keys$T)$B {
  return v !== null && typeof v === 'object' && !Array.isArray(v) && Object.keys(v).every((k$T) => keys.includes(k))
}
function behaviour_u32$(v$T, nonzero = false)$B {
  return Number.isInteger(v) && v >= (nonzero ? 1 : 0) && v <= 4294967295
}
function behaviour_ref$(v$T)$B {
  return behaviour_keys$(v, ['kind','key']) && Object.keys(v).length === 2 && typeof v.kind === 'string' && v.kind.length > 0 && behaviour_u32$(v.key)
}
function behaviour_exists$(v$T, owners$T)$B {
  return owners.some((o$T) => o.kind === v.kind && o.key === v.key)
}
function behaviour_fits$(v$T, t$T, owners$T)$S {
  switch (t.kind) {
    case 'optional': return v === null ? '' : behaviour_fits$(v, t.element, owners)
    case 'number': {
      if (typeof v !== 'number' || !Number.isFinite(v)) return 'expected a finite number'
      if (t.low !== undefined && (v < Number(t.low) || v > Number(t.high))) return "number is outside its type's range"
      if (t.frac !== undefined && !Number.isInteger(v * 2 ** t.frac)) return "number is not on its type's step"
      if (t.frac !== undefined && !Number.isSafeInteger(v * 2 ** t.frac)) return "integer override exceeds exact JSON range"
      return ''
    }
    case 'text': return typeof v === 'string' ? '' : 'expected text'
    case 'bool': return typeof v === 'boolean' ? '' : 'expected bool'
    case 'enum': return typeof v === 'string' && t.values.includes(v) ? '' : 'expected a declared enum member'
    case 'vec3':
      if (!Array.isArray(v) || v.length !== 3) return 'expected [x,y,z]'
      for (const n of v) {
        if (typeof n !== 'number' || !Number.isFinite(n)) return 'expected finite Vec3 components'
        if (t.element !== undefined) { const why = behaviour_fits$(n, t.element, owners); if (why) return 'Vec3 component: ' + why }
      }
      return ''
    case 'object': return behaviour_ref$(v) && behaviour_exists$(v, owners) ? '' : 'object reference has no valid level target'
    case 'colour':
      if (v === null || typeof v !== 'object' || Array.isArray(v) || Object.keys(v).length !== 4) return 'colour is {r,g,b,a}'
      for (const f of t.fields) { const why = behaviour_fits$(v[f.name], f.type, owners); if (why) return f.name + ': ' + why }
      return ''
  }
  return 'unsupported behaviour field type'
}
function behaviour_lowered$(v$T, t$T)$A {
  if (t.kind === 'optional') return v === null ? v : behaviour_lowered$(v, t.element)
  if (t.kind === 'number' && t.floatBits === 32) return Math.fround(v)
  return t.kind === 'number' && t.frac > 0 ? v * 2 ** t.frac : v
}
function behaviour_outside$(level$T)$S {
  for (const [section, field] of [['things','kind'],['gens','gen']]) {
    for (const row of level[section] ?? []) {
      if (!behaviour_schema$.behaviours.some((b$T) => b.table === row[field])) continue
      const who = section === 'things' ? row.kind + '#' + String(row.key) : 'generator ' + row.id
      return 'MOL1603: ' + who + ': behaviour rows come from attachments, never ' + section
    }
  }
  return ''
}
function behaviour_append$(level$T, owners$T, spawns$T)$S {
  if (!Object.hasOwn(level, 'behaviours')) return ''
  if (!Array.isArray(level.behaviours)) return 'MOL1603: behaviours is an array'
  const ids = new Set()
  for (const a of level.behaviours) {
    const who = (a?.owner?.kind ?? '') + '#' + String(a?.owner?.key ?? '') + ' attachment ' + String(a?.id ?? '') + ' (' + (a?.behaviour ?? '') + ')'
    const fail = (why$T, code = 'MOL1603') => code + ': ' + who + ': ' + why
    if (!behaviour_keys$(a, ['schema','id','behaviour','owner','fields']) || Object.keys(a).length !== 5) return fail('attachment is {schema,id,behaviour,owner,fields}')
    if (a.schema !== 'molten-behaviour@1') return fail('unsupported attachment version: expected molten-behaviour@1')
    if (!behaviour_u32$(a.id, true)) return fail('id is a nonzero u32')
    if (typeof a.behaviour !== 'string' || a.behaviour.length === 0) return fail('behaviour is its module-qualified name')
    if (!behaviour_ref$(a.owner)) return fail('owner is {kind,key}, with a u32 key')
    if (!behaviour_keys$(a.fields, Object.keys(a.fields ?? {}))) return fail('fields is an object of overrides')
    if (ids.has(a.id)) return fail('duplicate attachment id')
    ids.add(a.id)
    const b = behaviour_schema$.behaviours.find((b$T) => b.name === a.behaviour)
    if (b === undefined) return fail('no loaded behaviour source', 'MOL1602')
    const kind = behaviour_schema$.kinds.find((k$T) => k.name === a.owner.kind)
    if (kind === undefined || !kind.u32 || !behaviour_exists$(a.owner, owners)) return fail('owner has no existing u32-keyed level row')
    for (const [name, value] of Object.entries(a.fields)) {
      const f = b.fields.find((f$T) => f.name === name)
      if (f === undefined) return fail('no mutable field ' + name)
      const why = behaviour_fits$(value, f.type, owners)
      if (why) return fail(name + ': ' + why)
    }
  }
  for (const a of [...level.behaviours].sort((a$T,b$T) => a.id - b.id)) {
    const b = behaviour_schema$.behaviours.find((b$T) => b.name === a.behaviour)
    const v$T = { id: a.id, owner_kind: a.owner.kind, owner_key: a.owner.key }
    for (const [name, value] of Object.entries(a.fields)) {
      const f = b.fields.find((f$T) => f.name === name)
      v[name] = behaviour_lowered$(value, f.type)
      v['mol_override_' + name] = true
    }
    spawns.push([b.table, v])
  }
  return ''
}
)TS";
  for (const auto& [from, to] : std::vector<std::pair<std::string, std::string>>{{"$T", typed ? ": any" : ""}, {"$A", typed ? ": any" : ""}, {"$S", typed ? ": string" : ""}, {"$B", typed ? ": boolean" : ""}}) {
    for (size_t at = 0; (at = helper.find(from, at)) != std::string::npos; at += to.size()) helper.replace(at, from.size(), to);
  }
  replace(code, "// Spawns each placed thing, in the level's order.", helper + "\n// Spawns each placed thing, in the level's order.");
  std::string append = "  const behaviour_owners" + std::string(typed ? ": any" : "") + " = []\n";
  append += "  for (const [name, v] of spawns) {\n    const kind = behaviour_schema$.kinds.find((k" + std::string(typed ? ": any" : "") + ") => k.name === name)\n    if (kind !== undefined) behaviour_owners.push({ kind: name, key: v[kind.key] })\n  }\n";
  append += "  const behaviour_why = behaviour_append$(level, behaviour_owners, spawns)\n  if (behaviour_why !== '') return behaviour_why\n";
  replace(code, "  const spawns = []\n", "  const outsideWhy = behaviour_outside$(level)\n  if (outsideWhy !== '') return outsideWhy\n  const spawns = []\n");
  replace(code, "  if (w !== null)", append + "  if (w !== null)");
  replace(code, "do_spawn(w, kind, v)", "(do_spawn(w, kind, v) || do_attach(w, kind, v))");
  return code;
}
}  // namespace molten
