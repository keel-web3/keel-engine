// keel::platform::LevelShapes: the editor's shapes in a running game. A level's things of the built-in kind "shape" each hold a
// packages/shapes node; a build hands each one to the app every frame (molten_world::level_draw_shape, from the game's draw).
// This meshes each with keel::shapes, once per key and node (a moved shape keeps its mesh; a changed node is meshed again),
// and draws them at their places with keel::gpu::MeshPass, KEEL's live mesh renderer, over a picture the app has drawn.
//
// The plain app (plain.app.cpp) uses it whenever its build has shapes. Any other app opts in with a member and two lines:
//
//   keel::platform::LevelShapes shapes_{gfx};
//   // in the constructor:
//   keel::platform::LevelShapes::hook(&shapes_);   // molten_world::level_draw_shape now lands here
//   // in draw(), after the game's draw and the app's own picture (rgba8, row 0 at the bottom):
//   shapes_.draw(picture, width, height, camera);  // `camera` is an EditorCamera: the game's own, or the editor's
//
// shapes_.begin() before molten_world::draw starts a frame's list (draw() ends it). shapes_.box() is the box around this
// frame's triangles along any axes, for App::drawn_box (the editor's `cam frame`).
//
// Header only: whoever includes it links keel_shapes, keel_codec, keel_bake and keel_gpu_core (plain.app.cmake says so).
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include "keel/gpu/gfx.hpp"
#include "keel/gpu/mesh_pass.hpp"
#include "keel/json.hpp"
#include "keel/look_table.hpp"
#include "keel/platform/app.hpp"
#include "keel/shapes.hpp"
#include "keel/shapes_json.hpp"

namespace keel::platform {

class LevelShapes {
 public:
  explicit LevelShapes(gpu::Gfx& gfx) : gfx_(gfx), pass_(gfx) {
    // One look a hue, round the wheel: a shape wears the one its key picks, so two shapes side by side read as two.
    LookTable table;
    for (int i = 0; i < kHues; i += 1) {
      RoleLook r;
      r.hue = i * 360.0 / kHues, r.chroma = 0.1, r.light = 0.72, r.span = 0.42;
      LayerPaint paint(1);
      paint[0] = SlotPaint{r};
      looks_[i] = table.add(paint);
    }
    const LookTextures t = table.textures();
    gpu::LookSet set;
    set.palette = {t.palette.width, t.palette.height, t.palette.rgba};
    set.paints = {t.paints.width, t.paints.height, t.paints.data};
    set.looks = {t.looks.width, t.looks.height, t.looks.data};
    set.places = gpu::LookSet::Words{t.places.width, t.places.height, t.places.data};
    set.decals = gpu::LookSet::Rgba8{t.decals.width, t.decals.height, t.decals.rgba};
    pass_.set_looks(set);
  }
  ~LevelShapes() {
    if (hooked() == this) hooked() = nullptr;
    gfx_.destroy(depth_);
  }
  LevelShapes(const LevelShapes&) = delete;
  LevelShapes& operator=(const LevelShapes&) = delete;

  /** Where the game's shapes land: the one hooked. A build's level_draw_shape is a plain function pointer, so the app sets
      it to `LevelShapes::take` (hook does) and this says which LevelShapes takes them. */
  static LevelShapes*& hooked() {
    static LevelShapes* on = nullptr;
    return on;
  }
  static void hook(LevelShapes* shapes) { hooked() = shapes; }
  /** For molten_world::level_draw_shape: `[](const std::string& k, const mol::Vec3& p, const std::string& n) {
      keel::platform::LevelShapes::take(k, p.x, p.y, p.z, n); }`. */
  static void take(const std::string& key, double x, double y, double z, const std::string& node) {
    if (hooked() != nullptr) hooked()->add(key, x, y, z, node);
  }
  /** For molten_world::level_draw_shape_turned (a build with the level's transforms, MOLTEN_SHAPE_TURNS): the shape's world
      yaw, pitch and roll in degrees, and its scale along x, up and the map's y. */
  static void take_turned(const std::string& key, double x, double y, double z, double yaw, double pitch, double roll, double sx, double sy, double sz, const std::string& node) {
    if (hooked() != nullptr) hooked()->add(key, x, y, z, node, turn_of(yaw, pitch, roll, sx, sy, sz));
  }
  /**
   * A level transform as a 3x3 matrix, rows first, in the world's axes (x, up, and the map's y on z): R = Ryaw Rpitch Rroll,
   * then the scale along each axis. Yaw turns +x onto +z (on the map, +x onto +y), pitch raises +x toward up, and roll turns
   * up toward +z: compiler/src/level_xform.hpp's convention.
   */
  static std::array<double, 9> turn_of(double yaw, double pitch, double roll, double sx, double sy, double sz) {
    const double a = yaw * M_PI / 180, b = pitch * M_PI / 180, g = roll * M_PI / 180;
    const double ca = std::cos(a), sa = std::sin(a), cb = std::cos(b), sb = std::sin(b), cg = std::cos(g), sg = std::sin(g);
    const double ry[9] = {ca, 0, -sa, 0, 1, 0, sa, 0, ca}, rp[9] = {cb, -sb, 0, sb, cb, 0, 0, 0, 1}, rr[9] = {1, 0, 0, 0, cg, -sg, 0, sg, cg};
    auto mul = [](const double* l, const double* r, double* o) {
      for (int i = 0; i < 3; i += 1)
        for (int j = 0; j < 3; j += 1) o[i * 3 + j] = l[i * 3] * r[j] + l[i * 3 + 1] * r[3 + j] + l[i * 3 + 2] * r[6 + j];
    };
    double yp[9], m[9];
    mul(ry, rp, yp);
    mul(yp, rr, m);
    std::array<double, 9> out;
    for (int i = 0; i < 3; i += 1) out[i * 3] = m[i * 3] * sx, out[i * 3 + 1] = m[i * 3 + 1] * sy, out[i * 3 + 2] = m[i * 3 + 2] * sz;
    return out;
  }

  /** A frame's list starts empty. */
  void begin() { frame_.clear(); }
  /** One shape this frame: its level key, where it stands, and its node as JSON. */
  void add(const std::string& key, double x, double y, double z, const std::string& node, const std::array<double, 9>& turn = {1, 0, 0, 0, 1, 0, 0, 0, 1}) {
    Meshed& m = meshed(key, node);
    m.seen = draws_;  // So it isn't let go while this frame holds it.
    frame_.push_back({key, {x, y, z}, &m, turn});
  }
  /** This frame's shapes so far. */
  std::size_t count() const { return frame_.size(); }
  /** A shape whose node couldn't be meshed, and why ("" when every one could). */
  std::string why() const {
    for (const Placed& p : frame_) {
      if (!p.mesh->why.empty()) return p.key + ": " + p.mesh->why;
    }
    return "";
  }

  /**
   * Draws this frame's shapes into `picture` (rgba8, a colour target, row 0 at the bottom, as App::draw gives it), from
   * `camera`, over what's there: where no shape is, the picture is as it was. Opens and closes its own Gfx frame, outside
   * any pass. `clear` set clears the picture to it first (the plain app's shade). False when the pass couldn't draw.
   */
  bool draw(gpu::Texture picture, int width, int height, const EditorCamera& camera, const std::array<float, 4>* clear = nullptr) {
    if (depth_ == nullptr || depth_w_ != width || depth_h_ != height) {
      gfx_.destroy(depth_);
      gpu::TextureDesc d;
      d.format = gpu::Format::depth32f, d.width = width, d.height = height, d.use = gpu::use_depth_target;
      depth_ = gfx_.create_texture(d);
      depth_w_ = width, depth_h_ = height;
    }
    std::vector<gpu::MeshDraw> draws;
    draws.reserve(frame_.size());
    for (const Placed& p : frame_) {
      Meshed& m = *p.mesh;
      if (m.mesh.indices.empty()) continue;
      if (m.id < 0) m.id = pass_.set_mesh(m.gpu_key, look_mesh(m.mesh));
      gpu::MeshDraw d;
      d.mesh = m.id;
      d.look = looks_[m.hue];
      // Its turn and scale, mirrored in x on both sides as its mesh is (look_mesh), columns first.
      for (int r = 0; r < 3; r += 1)
        for (int c = 0; c < 3; c += 1) d.matrix[c * 4 + r] = float(p.turn[r * 3 + c] * ((r == 0) != (c == 0) ? -1 : 1));
      d.matrix[12] = float(-p.at[0]), d.matrix[13] = float(p.at[1]), d.matrix[14] = float(p.at[2]);  // Mirrored in x (look_mesh).
      draws.push_back(d);
    }
    // A shape gone from the level for a while lets its mesh go. (A pick's draws leave some out, so not at once.)
    for (auto it = cache_.begin(); it != cache_.end();) {
      if (draws_ - it->second.seen > 600) {
        if (it->second.id >= 0) pass_.remove_mesh(it->second.gpu_key);
        it = cache_.erase(it);
      } else {
        ++it;
      }
    }
    draws_ += 1;
    const gpu::Projection view = view_of(camera, width, height);
    gpu::MeshTarget target;
    target.colour = picture, target.format = gpu::Format::rgba8, target.depth = depth_, target.depth_format = gpu::Format::depth32f;
    target.width = width, target.height = height, target.bottom_up = true;
    gpu::MeshStyle style;
    style.shadows = std::nullopt;
    gfx_.begin_frame();
    // The depth starts clear every frame (the pass keeps a target's depth between calls), and the picture when asked.
    gpu::PassDesc pd;
    gpu::ColourAttachment colour;
    colour.texture = picture, colour.clear = clear != nullptr;
    if (clear != nullptr) colour.clear_colour = *clear;
    pd.colours = {colour};
    pd.depth = gpu::DepthAttachment{depth_, true, 1, true};
    gfx_.begin_pass(pd);
    gfx_.end_pass();
    const bool ok = draws.empty() || pass_.draw(target, view, draws, style);
    gfx_.end_frame();
    return ok;
  }

  /**
   * The box around this frame's triangles along `axes` (three unit vectors, x's then y's then z's), as App::drawn_box gives
   * it: lo[i] <= dot(v, axis i) <= hi[i] for every vertex v. False when this frame has no triangles.
   */
  bool box(const double axes[9], double lo[3], double hi[3]) const {
    bool any = false;
    for (int k = 0; k < 3; k += 1) lo[k] = INFINITY, hi[k] = -INFINITY;
    for (const Placed& p : frame_) {
      const std::vector<float>& v = p.mesh->mesh.positions;
      for (std::size_t i = 0; i + 2 < v.size(); i += 3) {
        const double* t = p.turn.data();
        const double w[3] = {t[0] * v[i] + t[1] * v[i + 1] + t[2] * v[i + 2] + p.at[0], t[3] * v[i] + t[4] * v[i + 1] + t[5] * v[i + 2] + p.at[1], t[6] * v[i] + t[7] * v[i + 1] + t[8] * v[i + 2] + p.at[2]};
        for (int k = 0; k < 3; k += 1) {
          const double along = axes[k * 3] * w[0] + axes[k * 3 + 1] * w[1] + axes[k * 3 + 2] * w[2];
          lo[k] = std::min(lo[k], along), hi[k] = std::max(hi[k], along);
        }
        any = true;
      }
    }
    return any;
  }

  /** Each of this frame's triangles in the world (the game's space, as box has it), corner by corner: for App::drawn_screen.
      Gives how many. */
  template <class Each>
  std::size_t triangles(Each&& each) const {
    std::size_t n = 0;
    for (const Placed& p : frame_) {
      const std::vector<float>& v = p.mesh->mesh.positions;
      const double* t = p.turn.data();
      const auto at = [&](std::uint32_t i) {
        const std::size_t k = std::size_t(i) * 3;
        return std::array<double, 3>{t[0] * v[k] + t[1] * v[k + 1] + t[2] * v[k + 2] + p.at[0], t[3] * v[k] + t[4] * v[k + 1] + t[5] * v[k + 2] + p.at[1], t[6] * v[k] + t[7] * v[k + 1] + t[8] * v[k + 2] + p.at[2]};
      };
      const std::vector<std::uint32_t>& ix = p.mesh->mesh.indices;
      for (std::size_t i = 0; i + 2 < ix.size(); i += 3) {
        if (std::size_t(std::max({ix[i], ix[i + 1], ix[i + 2]})) * 3 + 2 >= v.size()) continue;
        each(at(ix[i]), at(ix[i + 1]), at(ix[i + 2])), n += 1;
      }
    }
    return n;
  }

  /** The projection draw uses for `camera`, in its own space: the game's mirrored in x (look_mesh). */
  static gpu::Projection view_of(const EditorCamera& camera, int width, int height) {
    const double eye[3] = {-camera.eye[0], camera.eye[1], camera.eye[2]}, at[3] = {-camera.target[0], camera.target[1], camera.target[2]};  // Mirrored in x (look_mesh).
    const double dist = std::hypot(at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]);
    return gpu::projection_of(gpu::PerspShot{{eye[0], eye[1], eye[2]}, {at[0], at[1], at[2]}, camera.fov * M_PI / 180}, width, height, std::max(200.0, dist * 4));
  }
  /** The depth the last draw wrote, for what's drawn after it into the same picture (the UI layer's world screens). */
  gpu::Texture depth() const { return depth_; }

  /** A camera over a level `width` by `height` (its "size", x on x and y on z): its middle, from the south and above, all of it in view. */
  static EditorCamera overview(double width, double height, double fov = 60) {
    EditorCamera c;
    const double span = std::max({width, height, 1.0});
    const double dist = span * 0.75 / std::tan(fov * M_PI / 360);
    const double pitch = 50 * M_PI / 180;
    c.target[0] = width / 2, c.target[1] = 0, c.target[2] = height / 2;
    c.eye[0] = c.target[0], c.eye[1] = dist * std::sin(pitch), c.eye[2] = c.target[2] + dist * std::cos(pitch);
    c.up[0] = 0, c.up[1] = 1, c.up[2] = 0;
    c.fov = fov;
    return c;
  }

 private:
  static constexpr int kHues = 8;
  struct Meshed {
    std::string node, gpu_key, why;
    shapes::Mesh mesh;
    int id = -1, hue = 0;
    long long seen = 0;
  };
  struct Placed {
    std::string key;
    std::array<double, 3> at;
    Meshed* mesh;
    std::array<double, 9> turn;  // Its turn and scale, rows first (turn_of); the identity for none.
  };

  // The key's mesh, meshed again only when its node changed: a move is only a new place.
  Meshed& meshed(const std::string& key, const std::string& node) {
    auto it = cache_.find(key);
    if (it != cache_.end() && it->second.node == node) return it->second;
    if (it != cache_.end() && it->second.id >= 0) pass_.remove_mesh(it->second.gpu_key);
    Meshed& m = cache_[key];
    m = Meshed{};
    m.node = node;
    m.gpu_key = "shape#" + key + "#" + std::to_string(serial_++);
    m.hue = hue_of(key);
    m.seen = draws_;
    try {
      m.mesh = shapes::mesh_of(shapes::node_of(json::parse(node)));
    } catch (const std::exception& e) {
      m.why = e.what();
      std::fprintf(stderr, "keel: shape %s isn't drawn: %s\n", key.c_str(), e.what());
    }
    meshes_ += 1;
    return m;
  }

  /** The look a key wears, one of eight: FNV-1a folded, as shape_view.js picks it in a page. */
  static int hue_of(const std::string& key) {
    std::uint32_t h = 2166136261u;
    for (unsigned char c : key) h = (h ^ c) * 16777619u;
    return int((h ^ (h >> 16)) % kHues);
  }

  // keel::shapes' triangles as a look mesh: every vertex wears slot 0, part 0, and its place in the shape's box. Mirrored in
  // x, as the placements and the camera are (draw): MeshPass's right is up x forward, the editor's forward x up, so the
  // picture comes out as the editor's camera sees the world, +x to the right looking down -z. The pass culls nothing.
  static gpu::LookMesh look_mesh(const shapes::Mesh& mesh) {
    gpu::LookMesh out;
    out.positions = mesh.positions, out.normals = mesh.normals, out.indices = mesh.indices;
    for (std::size_t i = 0; i < out.positions.size(); i += 3) out.positions[i] = -out.positions[i], out.normals[i] = -out.normals[i];
    float lo[3] = {INFINITY, INFINITY, INFINITY}, hi[3] = {-INFINITY, -INFINITY, -INFINITY};
    for (std::size_t i = 0; i + 2 < mesh.positions.size(); i += 3) {
      for (int k = 0; k < 3; k += 1) lo[k] = std::min(lo[k], mesh.positions[i + k]), hi[k] = std::max(hi[k], mesh.positions[i + k]);
    }
    const std::size_t n = mesh.positions.size() / 3;
    out.attrs.assign(n * 4, 0.0f);
    out.bodies.resize(n * 3);
    for (std::size_t i = 0; i < n; i += 1) {
      for (int k = 0; k < 3; k += 1) out.bodies[i * 3 + k] = (mesh.positions[i * 3 + k] - lo[k]) / std::max(1e-5f, hi[k] - lo[k]);
    }
    return out;
  }

 public:
  /** How many times a node has been meshed: a check that moving a shape doesn't mesh it again. */
  long long meshes() const { return meshes_; }

 private:
  gpu::Gfx& gfx_;
  gpu::MeshPass pass_;
  std::array<int, kHues> looks_{};
  std::map<std::string, Meshed> cache_;
  std::vector<Placed> frame_;
  gpu::Texture depth_ = nullptr;
  int depth_w_ = 0, depth_h_ = 0;
  long long draws_ = 0, serial_ = 0, meshes_ = 0;
};

}  // namespace keel::platform
