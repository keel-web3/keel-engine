# Level transforms

A map placement uses `at: [x, y]`, mapped to `in x`/`in y` or `in start_x`/`in start_y`. Its existing map bounds, fixed-point transform math, parenting and rotation convention are unchanged. Map yaw 90 turns +x onto map +y. Map shapes and catalog generators remain two-dimensional placements.

A world placement declares `in at: Vec3` and uses `at: [x, y, z]`. The three signed components go directly to that input. They are finite f64 values within ±1e12, independent of the map's size and walk layer. Positions are not quantized. A kind with world input cannot take a two-component placement, and a map kind cannot take a three-component placement. A cut must consume the full Vec3 or fail with MOL0810; it cannot silently project it onto a map.

```mol
// The type's name and module are arbitrary; its structure is the contract.
type Quat {
  x: f64
  y: f64
  z: f64
  w: f64
}
kind Vessel {
  key id: u32
  in at: Vec3
  in turn: Quat
  in scale: f64
  in seed: u32
}
```

`turn` is a structural record with exactly four floating fields named x, y, z and w. A level's `rot` stays in degrees: yaw, or `[yaw, pitch, roll]`, each within ±360 in steps of 0.001. It maps to the Hamilton product `qY(yaw) * qX(pitch) * qZ(roll)`. World +y is up, +z is front, and positive yaw turns +z toward +x. The conversion uses integer half-angle trig and the same operations with BigInt in TS. It preserves an odd thousandth of a degree. Supplied `fields.turn` values retain their original components until a rotation override is applied; loading does not normalize them.

```json
{"kind":"Vessel","key":1,"at":[-600000000000.125,7271000.25,-300.5],"rot":[90,30,-20],"scale":1.5,"fields":{"seed":11}}
```

A scalar `scale` input consumes a uniform level scale. A Vec3 `scale` input consumes all three axes. Level scale factors use the existing range 0.001–1000 in steps of 0.0001. A nonuniform level scale for a scalar world input is an error. 3D parenting is unsupported and errors, including a map child of a world parent.

World rotation and scale override their own channels independently. If a placement already has `fields.turn` and `fields.scale`, an ordinary `set-field rot` overrides only turn, and `set-field scale` overrides only scale. The original fields remain fallback inputs. Undo removes or restores the override and returns the original canonical level bytes. World `rot: 0` and `scale: 1` stay explicit, so resetting an override to identity works. Removing an override requires its input to have a fallback field, or it is rejected as a missing input.

```sh
molten level edit world.level.json '{"op":"move","kind":"Vessel","key":1,"at":[-20,7271000.25,600000000000.125]}' --entry world.mol --json
molten level edit world.level.json rot Vessel:1 90,30,-20 --entry world.mol --json
molten level edit world.level.json scale Vessel:1 2.25 --entry world.mol --json
```

Each response's `inverse` is accepted by the same command. Save/reload uses the canonical level file; native `level FILE` and TS `level_set(text)` validate before replacing it and apply it at the next fresh start. A rejected reload preserves the previous document and running state.

A kind generator with a three-component `at` generates world rows. Its other inputs are `params`, with the existing integer `range` option. Stable kind/key identities, Lock, static Bake and dynamic Bake work on the rows that Play consumes.

```json
{"id":"fleet","gen":"Vessel","seed":19,"count":3,"key":10,"at":[-7271000.25,-100.5,600000000000.125],"radius":12,"apart":2,"params":{"turn":{"x":0,"y":0,"z":0,"w":1},"scale":1.25,"seed":{"range":[100,200]}}}
```

World generation draws whole-unit offsets from a sphere around the supplied center, with 3D Euclidean separation. A zero radius retains the exact supplied center. A nonzero radius is at most 1e9; `apart` is at most 1e12. Each row has 64 deterministic attempts. Coordinate additions are checked against the world bounds. World rows do not occupy map cells, and map rows do not consume world separation space.

A world spawn rule is `{ "point": [x,y,z], "radius": R, "apart": D }`, or `{ "anchor": {"kind":"Vessel","key":1}, "offset": [dx,dy,dz], "apart": D }`. An anchor offset retains all three components and uses world axes. Anchors must resolve to world rows. World rules cannot use map, region or player placement. Dynamic Bake keeps the generator's point/radius/apart rule and current non-position input values; reroll changes its placement by that rule. Static Bake fixes its position and inputs. Inverses restore the original generator/placement records.

Only games with `in at: Vec3` emit world helpers. Existing map-only C++/TS/browser output remains unchanged. `test/xform/world-checks.mjs` covers actual CLI builds, C++/TS snapshots, field overrides, exact inverses, save/reload, generators, spawn rules, native editor-link reloads and malformed input rejection. The native host check exercises the generated live reader without a graphics window.

## Resolved native object metadata

For a world kind, native `objects` reports `transform.world` from the actual typed input columns that loading gives the game. This includes fallback fields, top-level overrides, generated params, locked generator rows and spawn rules. It does not guess from a zero-initialized level transform or re-evaluate game code. Reading it leaves the level and game state unchanged.

- `world.at`: all three resolved position components.
- `world.turn`: the exact resolved structural quaternion `{x,y,z,w}`, including the loader's top-level rotation override when present. The original value is authoritative and is not normalized or rewritten by reporting. A kind with no supported quaternion input reports null.
- `world.rot`: unquantized floating `[yaw,pitch,roll]` degrees for the normalized quaternion, using the same YXZ matrix convention as the engine's Euler math (`qY * qX * qZ`, +y up, +z front). Yaw and roll are in [-180,180]; pitch is in [-90,90]. The display chooses roll zero at a pitch pole (cos(pitch) <= 1e-12). A zero quaternion has no orientation and reports null.
- `world.scale`: the actual resolved scale as `[x,y,z]`. A scalar repeats on all three axes; Vec3 preserves each component. Fixed-point scalar inputs are converted from their stored raw value to their physical factor. An unsupported scale input reports null.
- `transform.scaleInput`: `"scalar"`, `"vector"` or `"unsupported"`, derived from the kind's supported `in scale` declaration. This is an input capability, not an inference from the current scale value. A bool or absent scale input is unsupported even if its ordinary field happens to be named scale.

Euler angles are display/edit coordinates, not a lossless serialization of a quaternion. They are non-unique, and rounding them to the edit contract's 0.001-degree step can change the quaternion. Keep `world.turn` (or the original fallback field) for exact restoration. Converting the display to a level `rot` is an explicit user edit. A non-unit quaternion is normalized only for this display calculation; its genuine resolved components remain in `world.turn` and `values.turn.value`.

A placed row keeps its existing top-level `transform.rot/scale/parent` descriptors. A generated or runtime-spawned row with no placed transform reports `value:null, set:null` for those descriptors; its genuine field origins remain under `values`. `scaleInput` does not grant editing permission to a row that must first be placed/Baked.
