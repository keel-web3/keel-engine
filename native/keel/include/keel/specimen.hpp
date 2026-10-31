// Specimens: a program -> posed geometry. KEEL's packages/bake/src/specimen.ts (objectScale, worldOf, objectWorld, keyAt,
// skeletonAt, particlesAt, compileObject), plus the pieces a live GPU renderer wants on their own.
//
// The program given here is a READ one (keel::read_specimen: parts carry tone/material/joint, a version 2 program has motion,
// joints, emitters and dynamics); read_specimen's normalisation is what makes these functions total.
//
//   object_scale     the shape seed's stretch per axis: stream(roll(seed), 0).between(1 - variation, 1 + variation) x 3
//   world_of         parts -> boxes, wedges and capsules, scaled (a capsule's radius by the mean of the x and z scales)
//   rest_parts       compileObject's rest list: ONE look mesh PER PART (the same tessellation a merged group would have, so
//                    every vertex knows its part), grouped by joint in first-seen order, parts in program order within a joint
//   rest_groups      the same meshes concatenated per joint exactly as a frame lays them, with each vertex's part index: the
//                    static vertex buffers of a rigidly skinned specimen, at any {around, rings}
//   skeleton_at      the posed bone tree at any `at` in [0, 1) of the motion loop (root first, then the program's joints)
//   skin_matrix      a group's bone as one 4x4 (column-major float) taking rest vertices to the world: what a GPU skins with
//   frame_at         one complete posed frame at any `at`: rest parts through the skeleton, plus dynamic matter and volumes
//   particles_at     emitter particles at `at`: each reconstructed from its birth through the particle pool, so loops close
//   compile_object   the TypeScript's baked object: 16 frames of meshes, skeletons, volumes and particles, and the one
//                    center and radius that frames every phase and direction
//
// PARTS. Every posed mesh carries `parts`: per vertex, the index of the specimen part it belongs to (specimenParts order:
// the program's parts, then pattern copies), or 1000 + i for dynamic matter node i. A renderer borders and shades the parts of
// one drawing separately with it (SPRITE_LOOK.edges). A per-part look mesh numbers its solid 0, so attrs[3] is always 0 here.
//
// DETAIL (specimen-detail.ts). Every function below that takes a program also takes `max_detail` (default kMaxDetail: the
// whole program, as before): it draws program_at_detail(program, max_detail), the program with every part, pattern, track,
// emitter and dynamic above that tier deleted. Joints and materials are kept. A program without tiers is the same at every
// level. The cartridge is level 0, phones, the browser and handhelds 1, desktops 2 (a target's quality.detail). Seeded
// randomness never shifts between levels: an emitter's stream is keyed by its tier and its rank in that tier (emitter_slots),
// so it draws the same numbers wherever it is drawn. For live rendering at a level, filter once with program_at_detail and
// pass that (with the default max_detail), rather than filtering per frame.
//
#pragma once

#include <array>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "keel/matter.hpp"
#include "keel/mesh.hpp"
#include "keel/particles.hpp"
#include "keel/program.hpp"
#include "keel/rig.hpp"

namespace keel {

/** The highest detail tier any entry of the program has (0 for a program without tiers): specimenDetail. */
int program_detail(const Program& program);
/** The program a rendition at `max_detail` draws (specimenAtDetail): entries above that tier left out, in order, each keeping its
 *  tier; joints, materials and the rest untouched. A pattern goes when its own tier or its part's is above the level. */
Program program_at_detail(const Program& program, int max_detail);
/** Each emitter's first random stream (emitterSlots): 31 + 1000 * tier + 8 * its rank among its tier's emitters. */
std::vector<std::uint32_t> emitter_slots(const Program& program);

/** The per-axis stretch a shape seed gives a program (every level shares it: it reads only the program's variation). */
V3 object_scale(const Program& program, std::string_view seed);
/** Parts as a bake world, scaled: material slot = material * 3 + tone. */
BakeWorld world_of(std::span<const Part> parts, const V3& scale);
/** The program's world: its parts with patterns expanded, scaled by the seed (objectWorld). */
BakeWorld object_world(const Program& program, std::string_view seed, int max_detail = kMaxDetail);

/** A track's pose at `at`: rot (radians) and off, eased between the keys around it. */
struct KeyPose {
  V3 rot{}, off{};
};
KeyPose key_at(const std::vector<PoseKey>& keys, double at, Easing easing = Easing::smooth);

/** The posed skeleton at `at` in [0, 1) of the loop (skeletonAt). Bones: "root", then the program's joints in order. */
Skeleton skeleton_at(const Program& program, const V3& scale, double at, int max_detail = kMaxDetail);

/** A look mesh with each vertex's specimen part index (PartMesh). */
struct PartMesh : LookMesh {
  std::vector<float> parts;  // one a vertex: the part's index in specimen_parts(program), or 1000 + dynamic node index
};

/** One part's rest mesh, and the bone it rides. */
struct RestPart {
  std::string joint;  // "root" or a joint name
  int bone = 0;       // the joint's index in skeleton_at's bones
  int index = 0;      // the part's index in specimen_parts(program)
  V3 pivot{};         // the joint's pivot, scaled ([0, 0, 0] for root)
  LookMesh mesh;      // in the scaled rest pose
};
/** compileObject's rest list (it uses {around: 10, rings: 3}): joints in first-seen order, each joint's parts in order. */
std::vector<RestPart> rest_parts(const Program& program, const V3& scale, const LookMeshOptions& options, int max_detail = kMaxDetail);

/** One joint's rest parts, concatenated as a posed frame lays them (indices offset, attrs and bodies as each part's). */
struct RestGroup {
  std::string joint;
  int bone = 0;
  V3 pivot{};
  PartMesh mesh;
};
/** The rest parts per joint, in order: concatenating these meshes gives a posed frame's part vertices, in rest pose. */
std::vector<RestGroup> rest_groups(std::span<const RestPart> parts);
inline std::vector<RestGroup> rest_groups(const Program& program, const V3& scale, const LookMeshOptions& options, int max_detail = kMaxDetail) {
  return rest_groups(rest_parts(program, scale, options, max_detail));
}

/** A rest group's bone as a column-major 4x4: world = m (v - pivot) + p. (For a GPU; the CPU path stays bit-exact instead.) */
std::array<float, 16> skin_matrix(const PosedBone& bone, const V3& pivot);

/** One posed frame: everything compileObject builds for a frame, at any `at`. */
struct PosedFrame {
  Skeleton skeleton;
  PartMesh mesh;                              // rest parts posed, then each dynamic node's matter meshes
  VolumeInstances volumes{128};               // world-space volumes
  std::vector<std::array<double, 3>> points;  // matter's extra bound points, world space
};
/** `rest` is rest_parts at the same max_detail. */
PosedFrame frame_at(const Program& program, std::string_view seed, const V3& scale, std::span<const RestPart> rest, double at, int max_detail = kMaxDetail);

/** Emitter particles at `at` (particlesAt), world space. */
std::vector<ParticleView> particles_at(const Program& program, std::string_view seed, const V3& scale, double at, int max_detail = kMaxDetail);

/** One part alone at `at`: only its own mesh is built, with the same bits as that part in frame_at. Identity (scale and skeleton)
 *  always runs. `index` is the part's place in specimen_parts at this detail. Indices count from the part's first vertex. */
PartMesh part_at(const Program& program, std::string_view seed, int index, double at, int max_detail = kMaxDetail);

struct CompiledObject {
  std::vector<PartMesh> meshes;                       // kMotionFrames posed meshes, with part indices
  std::vector<std::vector<ParticleView>> particles;   // per frame
  V3 center{};
  double radius = 0;
  std::vector<Skeleton> skeletons;                    // per frame
  std::vector<VolumeInstances> volumes;               // per frame
};
/** compileObject(program, seed, detail): the baked object at a level (the whole program by default). */
CompiledObject compile_object(const Program& program, std::string_view seed, int max_detail = kMaxDetail);
/** compile_object a frame at a time: same bits however it's cut up, and the program runs in the caller's time. */
class CompileSteps {
 public:
  CompileSteps(const Program& program, std::string_view seed, int max_detail = kMaxDetail);
  /** Builds one more frame. False once none are left. */
  bool step();
  double progress() const { return static_cast<double>(frame_) / kMotionFrames; }
  /** Frames the object. Call once, after the last step. */
  CompiledObject finish();

 private:
  Program program_;
  std::string seed_;
  V3 scale_{};
  std::vector<RestPart> rest_;
  CompiledObject out_;
  std::vector<double> matter_bounds_;
  int frame_ = 0;
};

/** The object as plain bytes, and back with the same bits. */
std::vector<std::uint8_t> save_object(const CompiledObject& object);
CompiledObject load_object(std::span<const std::uint8_t> bytes);

/** The one shared copy of that object: the same program, seed and level give the same pointer for as long as anyone holds it. */
std::shared_ptr<const CompiledObject> shared_object(const Program& program, std::string_view seed, int max_detail = kMaxDetail);

}  // namespace keel
