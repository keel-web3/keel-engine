// The specimen validator: packages/bake/src/specimen-read.ts readSpecimen, ported exactly. It is what stands between a decoded
// program and the compiler: it refuses programs the compiler must not run, and normalises the rest into the one shape the
// compiler assumes.
//
//   refuses     the TypeScript's own checks, in its order, with its messages (SpecimenError::what(): "invalid joint name",
//               "unknown joint or material on part", "motion must form a closed loop", ...). The bit codec allows more than the
//               reader does (a tone of 3, a ring of 15, a hue of 400 through a float64 escape, a version 2 program with no
//               motion); those are refused here. So is an enumeration name the TypeScript reader's own lists don't have
//               (it checks against literals, not the schema): a value a schema gained decodes as an unknown Choice and is
//               refused here ("unsupported material or emitter", "unknown animation") until the reader accepts it too.
//               Two budgets. The detail-0 object (entries without a tier, or at 0) keeps the cartridge's limits: 24 parts
//               and expanded parts, 4 patterns, 8 tracks, 4 emitters, 2 dynamics, and 8 joints unless some entry has a tier
//               above 0 -- so a program without tiers reads exactly as it always did, messages included. The whole program
//               has 64 parts and expanded parts, 8 patterns, 16 joints and tracks, 8 emitters, 4 dynamics. A program whose
//               detail-0 object would be empty is refused ("detail 0 needs a part").
//   normalises  every part gets tone, material and joint (0, 0, "root"); a detail of 0 is left out (only tiers above 0 are
//               kept, on parts, patterns, tracks, emitters and dynamics); every track gets an easing ("smooth"); the motion
//               action is trimmed (JavaScript's String.prototype.trim: Unicode spaces, U+FEFF, line separators). A version 2
//               program always has materials, joints, motion, emitters and dynamics and never an animation; a version 1
//               program keeps only version, hue, variation, displayScale, color, parts, patterns and animation. Patterns are
//               kept only when there are some.
//
// Numbers are never changed (a -0 stays -0): the reader only checks bounds.
#pragma once

#include "keel/patterns.hpp"
#include "keel/program.hpp"

namespace keel {

/** readSpecimen(program). Throws SpecimenError. */
Program read_specimen(const Program& program);

/** JavaScript's String.prototype.trim on UTF-8. */
std::string js_trim(std::string_view s);
/** A UTF-8 string's JavaScript length (UTF-16 code units). */
std::size_t js_length(std::string_view s);

}  // namespace keel
