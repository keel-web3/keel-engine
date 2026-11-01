# keel-save@1

One save format for every target. `native/platform/src/save.cpp` and `packages/keel/src/save.ts` read and write it, and one golden line holds them equal. All numbers are little-endian.

| Bytes | Field |
| --- | --- |
| 4 | `KSV1` |
| 4 | Whole length, digest included |
| 4 | Sequence: which write this was |
| 4 | The game's save version |
| 1, n | Save name |
| 2 | Field count |
| each | A field |
| 4 | Digest of everything before it |

A field is a name (1 length byte, then bytes), a type byte, 2 bytes of value length and the value.

| Type | Value |
| --- | --- |
| 0 | Integer, 8 bytes |
| 1 | Boolean, 8 bytes, 0 or 1 |
| 2 | Bytes |
| 3 | UTF-8 text |

The digest is CRC-32 (IEEE). It guards against damage, not an attacker, and it has to run on a Z80. sha256 stays the digest for anything addressed.

## Two slots

A save lives in two entries of a store, `NAME.0` and `NAME.1`. `SaveSlots::write` goes to the slot not holding the newest good save, with the next sequence, and reads it back. Nothing is ever renamed, so this works on battery RAM. A crash or pulled battery can only tear the spare. `load` takes the good slot with the higher sequence, and says when it fell back.

## Where it lands

`keel::platform::SaveStore` is the store. A pack gives its console's. `keel/platform/platform.hpp` is the rest of the layer: users, controllers, achievements, online, and suspend and resume.

On a build with `MOLTEN_SAVE_STORE` set, such as Android, a Molten `save` goes through that store in `keel-save@1`: its `molten-save@1` text sits in fields `molten.0` up, in two slots.

Not built yet: Molten's `save` as plain `keel-save@1` fields, upgrade steps, the fit report, and the retro store in battery RAM.
