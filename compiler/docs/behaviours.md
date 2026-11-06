# Attached behaviours

A behaviour is an ordinary Molten table whose rows come from the level's attachments. The compiler reuses `kind`
checking and lowering, `from` expansion, fixed-tick rules, events, `face` and `send`. A declaration creates no rows.
One source file declares one behaviour; it may also declare ordinary types, enums, constants and pure functions.
Imports stay explicit `use` lines. A missing import or broken attached source refuses check and build.

```molten
module demo.ship

use demo.model

face Ships {
  energy: num
}

kind Ship {
  key id: u32
  in at: Vec3
  var energy: num = 0
  join Ships { energy }

  on thrust(t) {
    energy = energy + t.amount
  }
}
```

A separate behaviour file imports that owner module, its base and its ordinary enum/event declarations:

```molten
module demo.booster

use demo.ship
use demo.model
use demo.base

behaviour Booster from Base {
  power += 1
  var mode: Mode = boost

  rule act when tick == 0 {
    let owner = Ships.get(owner_key)
    if owner != none {
      send owner_key thrust { amount: power + owner.energy }
    }
  }

  on tune(t) {
    power = t.power
  }
}
```

`Base` is a behaviour in an imported source file. Its fields and rules expand through the existing `from` pass.
Field overrides in source keep the ordinary `=`, `+=`, `*=` and clamp semantics. `Mode`, `Ships`, `thrust` and `tune`
are ordinary enum, face and event declarations. The face and the Ship kind that joins it stay in `demo.ship`.
A behaviour may read an explicitly imported face. Both backends pass the owning World's existing preceding-tick
snapshot by read-only reference; the behaviour module creates no face table or second snapshot. Face keys come from
the joined kind in the face's own module. Imported face types, parameters and World members retain that module's
identity even when face names in different modules have the same lowercase spelling.

MOL0432 still rejects an ordinary kind reading a foreign face and every kind or behaviour joining a foreign face.
That join restriction also applies to inherited joins: cloning source through `from` does not transfer face ownership.
Only behaviour expression reads receive the imported-face permission. Cross-row writes remain forbidden; `send`
uses the existing next-tick event queue. No new expression or event language is introduced.

The compiler supplies read-only `id: u32`, `owner_kind: text` and `owner_key: u32` inputs. Their names, key/in
members and `mol_override_` names are reserved in behaviours. An owner is an existing game kind with an ordinary
u32 key. Read its published state through a face; send to its key to change it. Cross-row access keeps the existing
checker restrictions. Authoring `spawn Behaviour` is refused. Runtime row creation goes through the attachment reader.

## Saved attachments

A `molten-level@1` optionally has a `behaviours` array, in presentation order:

```json
{
  "schema": "molten-behaviour@1",
  "id": 17,
  "behaviour": "demo.booster.Booster",
  "owner": {"kind": "Ship", "key": 2},
  "fields": {"power": 3, "mode": "boost"}
}
```

Every record has exactly these five fields. `id` is a nonzero u32, unique across the level. Keep it on reorder, Save,
reload and Undo. `behaviour` is the module-qualified declaration name. Behaviour table names must also be unique
among loaded game kinds, as the existing runtime spawn dispatcher names tables by their kind name.

`owner` uses the object's stable game kind/key, including generated and locked rows. Validation resolves the actual
level's scene and checks against those rows. A generated row absent at the selected scene seed is an invalid target.
The native/TS runtime checks the rows solved for its current seed before making any attachments. It never assigns
ownership from row index or display order. Repeated attachments of one behaviour are allowed with separate IDs.

The runtime sorts by attachment ID before creating rows. Saved order does not change rule, message or simulation
order. Tables run through the ordinary tick pipeline: face reads see the preceding published face; sends land on the
following tick. An unattached object receives no behaviour row. An unattached base remains an empty table.

Only mutable `var` fields accept level overrides. Omission uses the normal compiled initial expression, including
inherited defaults. Reset removes the override key. An explicit JSON null is a supplied optional value, distinct from
omission. Per-field presence bits in the generated spawn input preserve that distinction. T03 supplies edit writers,
operation inverses and CLI schema integration; this change supplies their reader/validation contract.

## Field values and metadata

| Molten field | JSON override | Metadata kind |
| --- | --- | --- |
| num, f32, f64, integer/range/fixed-point | finite number in its declared range and step | number |
| text | string | text |
| bool | boolean | bool |
| Vec3 | `[x,y,z]`, preserving negative/world coordinates | vec3 |
| enum | declared member spelling | enum, with values |
| structural RGBA type with r/g/b/a u8 fields | `{r,g,b,a}`, all four bytes | colour |
| structural type with kind:text and key:u32 fields | `{kind,key}` naming an existing row | object |
| optional supported field | value or null | optional, with element |

Integer and fixed-point JSON overrides must have an exact raw integer within +/-9007199254740991, so C++ and TS
read the same supplied value. Defaults remain normal compiled Molten expressions. Object-reference fields are optional
and start at `none`; the persisted attachment supplies a checked target. Lists, arbitrary structs and nonoptional
reference defaults are refused with MOL1601, rather than accepted and dropped. Colour/reference types are structural,
so they reuse the game's ordinary constructor, storage and generated readers.

`behaviour_schema(const Project&, bool locations = true)` in `compiler/src/behaviours.hpp` returns an LJ object:

```json
{
  "schema": "molten-behaviours@1",
  "behaviours": [{
    "name": "demo.booster.Booster", "table": "Booster", "base": "demo.base.Base",
    "span": {"file":"booster.mol","line":5,"column":11,"endLine":5,"endColumn":18},
    "fields": [{
      "name":"power", "type":{"kind":"number","name":"num"},
      "default":2, "defaultKnown":true, "defaultExpression":"1 + 1",
      "inherited":true, "origin":"demo.booster.Booster",
      "span":{"file":"base.mol","line":4,"column":3,"endLine":4,"endColumn":8}
    }]
  }],
  "kinds":[{"name":"Ship","key":"id","u32":true}]
}
```

Each field has its own source span, inherited flag, origin and full type descriptor. Enums include `name` and `values`;
integer descriptors include decimal-string `low`/`high` bounds and `frac` bits; optional descriptors include `element`;
colours include typed component `fields`. `base` is the qualified immediate base or null.

`default` is a native JSON value when `defaultKnown` is true, including a known null. The existing table metadata
evaluator supplies known constant values, extended to native text/Vec3/struct constructors. For expressions it cannot
resolve, `defaultKnown` is false and `default` is null. `defaultExpression` always keeps canonical Molten text. Schema
consumers must use the generated runtime for dynamic defaults and must not interpret expressions themselves.
The runtime schema omits source locations so generated bytes do not depend on the absolute checkout path.

The narrow callable APIs for T03 are:

- `prepare_behaviours(Project&, Diagnostics&)`, after ordinary `lower_from`, supplies reserved inputs.
- `check_behaviours(Project&, Diagnostics&)`, after ordinary checking, checks supported field forms.
- `behaviour_schema(const Project&, bool locations = true)` returns checked type/default metadata.
- `validate_behaviours(const Project&, const LJ& level, const std::vector<LJ>& owners)` returns `LevelProblem`s.
  `owners` are the scene's resolved `{kind,key,...}` records. No mutation occurs.
- `behaviour_source_diagnostics(Project&, Diagnostics&)` adds object context to existing source failures.
- `read_level`/`write_level` retain versioned attachment records and saved order, including an explicit empty array.

Generated native and TS Play readers expose `behaviour_schema()` and use this same metadata. The compiler and native
reader share `behaviour_runtime.hpp`; its TS twin lives in `behaviours_ts.cpp`. Invalid live levels return their stable
code and reason before spawning rows. An invalid reload leaves the previous accepted level/world intact.
Full-table targets support attachments. Cut targets require an explicit cut without attachments and refuse attachment
records with MOL1603; no 3D placement or behaviour is silently converted to a cut.

## Diagnostics and checks

MOL1601 reports a declaration/field form that the attachment reader cannot support. MOL1602 names a missing or broken
attached source and its owner. MOL1603 reports attachment shape, version, ID, owner, override or reference failures.
Ordinary parser/type errors retain their original code, file and span. Broken attached source also receives MOL1602
with the original code and attached object. Level errors point to the actual level file/line; source errors retain the
actual source file/span. `fmt`, `outline` and ordinary table discovery recognize the declaration.

Run `bash compiler/test/behaviours/run-focused.sh` in an owned checkout on yuna-mbp after a passing disk/load preflight.
After an explicit E4 owner allowance, the manager can set `E4_T01_STORAGE_ALLOWANCE_MIB` to that granted ceiling;
the runner needs at most 512 MiB of it. It builds Molten, runs all MOL1601–1603 fixtures and the native/TS fixture. The same integration checks are part of
`node compiler/test/run.mjs`. The runner refuses below 30 GiB without an explicit E4 allowance; it removes its scoped
cache, generated games and activity after the run. T03's actual
edit operations and their byte-exact inverses are separate acceptance work.

When the project contains no behaviour declarations or records, the existing emitters receive empty attachment
metadata and return their original generated bytes. Full-suite/shipping comparison remains the integration proof.
