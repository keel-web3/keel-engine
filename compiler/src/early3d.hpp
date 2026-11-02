// The early 3D class: N64, PS1, Saturn and DS from one cut, and the fixed GPU class on the same path. See class_early3d.cpp.
#pragma once
#include <string>
#include <utility>
#include <vector>

#include "targets.hpp"

namespace molten {

extern const char* const kEarlyHeader;
extern const char* const kEarlyCommon;
extern const char* const kPlatN64;
extern const char* const kPlatPs1;
extern const char* const kPlatDs;
extern const char* const kPlatSaturn;
extern const char* const kFixedShared;
extern const char* const kFixedTurn;
extern const char* const kPlatPsp;
extern const char* const kPlatCube;
extern const char* const kPlat3ds;
extern const char* const kPlatDc;
extern const char* const kPlatPs2;
extern const char* const kPlatXbox;
extern const char* const kShaderSource;
extern const char* const kLatteSolidV;
extern const char* const kLatteSolidP;
extern const char* const kLatteSpriteV;
extern const char* const kLatteSpriteP;
extern const char* const kXenosSolidV;
extern const char* const kXenosSolidP;
extern const char* const kXenosSpriteV;
extern const char* const kXenosSpriteP;
extern const char* const kPlatWiiu;
extern const char* const kPlatPs3;
extern const char* const kPlatXenon;
extern const char* const kXexGlue;
extern const char* const kXexImports;
extern const char* const kXexLink;
extern const char* const kElf2Xex;

// The console's own files for a built folder: its runtime and its Makefile or build script.
std::string early_plat_source(const std::string& plat);
std::string early_defines(const std::string& plat);

// What a console's build is: a build file, shell lines, and what they leave.
struct Recipe {
  const char* file;       // The build file's name, and its text.
  const char* text;
  const char* steps;      // Shell lines that make the image.
  const char* artifact;
  const char* elf;
  const char* size;       // The binutils `size` for it.
  const char* also = "";  // Anything else the image needs beside it.
};

// The fixed GPU class shares this class's cut, art and common runtime. Each of its consoles adds only these.
Recipe fixed_recipe(const std::string& plat);
const char* fixed_builder_name(const std::string& builder);
std::string fixed_plat_source(const std::string& plat);
std::string fixed_defines(const std::string& plat);
std::vector<std::pair<std::string, std::string>> fixed_files(const std::string& plat);

// The early shaders class is on the same path again, with a shader set per console. See runtime_shaders.cpp.
Recipe shader_recipe(const std::string& plat);
const char* shader_builder_name(const std::string& builder);
std::string shader_plat_source(const std::string& plat);
std::string shader_defines(const std::string& plat);
std::vector<std::pair<std::string, std::string>> shader_files(const std::string& plat);
// Turns one of kXenos* into the file libxenon loads, or gives "" and says why. See xenos_asm.cpp.
std::string xenos_assemble(const std::string& source, std::string& error);

int run_build_early3d(const TargetProfile& t, const Pack* pack, const Builder& builder, const Args& a);
int run_fit_early3d(const TargetProfile& t, const Pack* pack, const Builder& builder, const Args& a);

}  // namespace molten
