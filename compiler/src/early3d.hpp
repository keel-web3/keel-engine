// The early 3D class: N64, PS1, Saturn and DS from one cut. See class_early3d.cpp.
#pragma once
#include <string>

#include "targets.hpp"

namespace molten {

extern const char* const kEarlyHeader;
extern const char* const kEarlyCommon;
extern const char* const kPlatN64;
extern const char* const kPlatPs1;
extern const char* const kPlatSaturn;
extern const char* const kPlatDs;

// The console's own files for a built folder: its runtime and its Makefile or build script.
std::string early_plat_source(const std::string& plat);
std::string early_defines(const std::string& plat);

int run_build_early3d(const TargetProfile& t, const Pack* pack, const Builder& builder, const Args& a);
int run_fit_early3d(const TargetProfile& t, const Pack* pack, const Builder& builder, const Args& a);

}  // namespace molten
