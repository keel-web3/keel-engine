// An interior set as data: the pieces of a shell (a tube, rooms, bores swept along a path) and the portals where
// one piece opens into another. keel/lit's buildSet builds it watertight: each piece is air, the shell is the
// boundary of their union, so a portal's hole is exactly the connecting piece's own section.
//
//   prism  a convex profile (x, y) swept straight along z from z[0] to z[1]       (a tunnel tube)
//   room   an axis-aligned box                                                     (a hall, an alcove)
//   sweep  a floor-to-ceiling section between two walls, each a polyline of (x, z)
//          samples (the same count), a floor and a height                          (a ramp, a lane, a bore)
//
// Every piece names its group (which mesh / material draws it) and its material (a code its shader reads); `open`
// leaves faces out (a tunnel's mouth): "start" / "end" for a prism or sweep, "-x" "+x" "-y" "+y" "-z" "+z" for a room.
// Portals: [host, piece] -- piece opens into host. Pieces that overlap without a portal are an error, as is a portal
// whose piece does not reach into its host; buildSet says which.

import { array, enumOf, named, num, optional, ref, struct, tuple, union, withDefault, alt } from "../schema.ts";
import { coord, localDelta, size } from "./common.ts";

const FACES = ["start", "end", "-x", "+x", "-y", "+y", "-z", "+z"] as const;
const base = {
  id: ref("ids"),
  group: ref("groups"),
  material: withDefault(num(), 0),
  open: withDefault(array(enumOf(FACES), { max: 8 }), []),
};

export const SET_SHELL = named("keel/set/shell", struct({
  name: ref("names"),
  pieces: array(union("kind", {
    prism: struct({ ...base, profile: array(tuple([localDelta, localDelta]), { max: 64 }), z: tuple([coord, coord]), step: withDefault(size, 0) }),
    room: struct({ ...base, min: tuple([coord, coord, coord]), max: tuple([coord, coord, coord]) }),
    sweep: struct({
      ...base,
      // the walls: left (+x when heading +z) and right, sample by sample
      left: array(tuple([localDelta, localDelta])),
      right: array(tuple([localDelta, localDelta])),
      // the distance along at each sample (aShell.y), or at the first (then on by the midline's length)
      along: withDefault(alt([num(), array(num())]), 0),
      floor: coord, height: size,
    }),
  }, { capacity: 16 })),
  portals: withDefault(array(tuple([ref("ids"), ref("ids")])), []),
  note: optional(ref("str")),
}), { doc: "An interior set: tube, rooms and swept bores as air, and the portals between them; keel/lit buildSet makes it watertight." });
