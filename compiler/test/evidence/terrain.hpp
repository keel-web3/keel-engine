// compare.cpp is the M0 harness, unchanged. It calls height_at with x, y and z apart, and Molten
// takes a Vec3, so this one adapter sits between them. The maths is all in the generated header.
#pragma once
#include "gen/terrain.hpp"

namespace space::terrain {

inline double height_at(double x, double y, double z, double radius, uint32_t seed) {
  return height_at(mol::Vec3{x, y, z}, radius, seed);
}

}  // namespace space::terrain
