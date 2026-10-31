// Primitive patterns: a program's repeated parts expanded into plain ones (packages/bake/src/primitive-patterns.ts,
// expandPrimitivePattern and specimenParts). A pattern is one shared part plus a repeat -- an exact mirror across x or z, a row
// of `count` copies `step` apart, or a horizontal ring of `count` copies around `center` -- and the original is included.
//
// Bit-exact with the TypeScript: the same operations in the same order (no fused multiply-add), and a ring's cos/sin are
// V8's own Math.cos/Math.sin results, tabled for every angle a ring can have (count 1..12, so i * 2pi / count for i < count).
// A platform libm is not used: macOS's differs from V8 in the last bit at 11 of those 78 angles.
#pragma once

#include <stdexcept>
#include <string>
#include <vector>

#include "keel/program.hpp"

namespace keel {

/** A program a specimen reader or compiler refuses, with the TypeScript engine's message ("invalid joint name", ...). */
class SpecimenError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/** expandPrimitivePattern: the pattern's copies, the original first. Throws SpecimenError for a count outside 1..12 or a mirror axis other than 0 or 2. */
std::vector<Part> expand_pattern(const Pattern& pattern);

/** specimenParts: the program's parts, then every pattern's copies in order. Throws SpecimenError unless 1..64 parts result. */
std::vector<Part> specimen_parts(const Program& program);
std::vector<Part> specimen_parts(const std::vector<Part>& parts, const std::vector<Pattern>* patterns);

/** V8's Math.cos and Math.sin of i * Math.PI * 2 / count (1 <= count <= 12, 0 <= i < count), as a ring uses them. */
void ring_cos_sin(int count, int i, double& c, double& s);

}  // namespace keel
