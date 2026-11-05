// keel::platform::LevelGens: a level's catalog generators in a running game. A level places them ({gen, version, seed,
// params} over a region, at a point, or terrain's over the map), never baked; a build hands each one to the app every frame
// (molten_world::level_draw_gen, from the game's draw) with the seed it draws from. This runs each one's C++ port
// (keel/platform/gen_mesh.hpp's make_gen), once per gen, version, seed, params, place and the ground under it, and draws
// the pieces it made with keel::gpu::MeshPass, KEEL's live mesh renderer, over a picture the app has drawn. A re-rolled
// seed, a live `level FILE` or a lock's seed is a new key: made again. A piece is a plant, a span, a ground: each asks the
// build's gate (`on(row)`) as it's drawn, so a class view, a pick, `sel` and `cam frame` see them one by one.
//
// The plain app (plain.app.cpp) uses it whenever its build carries generators. Any other app opts in as it does shapes:
//
//   keel::platform::LevelGens gens_{gfx};
//   // in the constructor:
//   keel::platform::LevelGens::hook(&gens_);
//   molten_world::level_draw_gen = [](const molten_world::LevelGen& g, size_t row, bool (*on)(size_t)) {
//     keel::platform::LevelGens::take(keel::platform::gen_place(g), row, on); };
//   // in draw(), after the game's draw and the app's own picture (rgba8, row 0 at the bottom):
//   gens_.begin(all);  // every generator the level places (gen_place of each of molten_world::level_gens()): the ground
//   molten_world::draw_gens();
//   gens_.draw(picture, width, height, camera);
//
// gens_.box() is the box round this frame's triangles, for App::drawn_box (`cam frame gen:ID`).
//
// Header only: whoever includes it links keel_biome, keel_flora, keel_terrain, keel_codec, keel_bake and keel_gpu_core.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <map>
#include <string>
#include <vector>

#include "keel/gpu/gfx.hpp"
#include "keel/gpu/mesh_pass.hpp"
#include "keel/look_table.hpp"
#include "keel/platform/app.hpp"
#include "keel/platform/gen_mesh.hpp"

namespace keel::platform {

/** A build's molten_world::LevelGen as a GenPlace: any type with its fields. */
template <class G>
GenPlace gen_place(const G& g) {
  GenPlace p;
  p.id = g.id, p.gen = g.gen, p.version = g.version, p.entry = g.entry, p.why = g.why, p.seed = g.seed;
  p.params = g.params, p.place = g.place, p.area = g.area, p.polygon = g.polygon, p.density = g.density, p.origin = g.origin;
  return p;
}

class LevelGens {
 public:
  explicit LevelGens(gpu::Gfx& gfx) : gfx_(gfx), pass_(gfx) {
    // A look for each kind of piece: ground, water, plant, bridge and the stand-in box.
    struct Tone {
      double hue, chroma, light, span;
    };
    const Tone tones[5] = {{118, 0.09, 0.56, 0.5}, {222, 0.12, 0.55, 0.15}, {140, 0.14, 0.42, 0.45}, {48, 0.08, 0.5, 0.3}, {300, 0.12, 0.62, 0.3}};
    LookTable table;
    for (int i = 0; i < 5; i += 1) {
      RoleLook r;
      r.hue = tones[i].hue, r.chroma = tones[i].chroma, r.light = tones[i].light, r.span = tones[i].span;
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
  ~LevelGens() {
    if (hooked() == this) hooked() = nullptr;
    gfx_.destroy(depth_);
  }
  LevelGens(const LevelGens&) = delete;
  LevelGens& operator=(const LevelGens&) = delete;

  static LevelGens*& hooked() {
    static LevelGens* on = nullptr;
    return on;
  }
  static void hook(LevelGens* gens) { hooked() = gens; }
  /** For molten_world::level_draw_gen: lands on the one hooked. */
  static void take(const GenPlace& g, std::size_t row, bool (*on)(std::size_t)) {
    if (hooked() != nullptr) hooked()->add(g, row, on);
  }

  /** A frame starts: its list is empty, and `all` is every generator the level places, whose reliefs are the ground. */
  void begin(std::vector<GenPlace> all) {
    all_ = std::move(all);
    frame_.clear();
  }
  /** One generator this frame, at its row: each piece it made that `on(row)` lets through is drawn. */
  void add(const GenPlace& g, std::size_t row, bool (*on)(std::size_t)) {
    Made& m = made(g);
    m.seen = draws_;
    for (std::size_t i = 0; i < m.made.pieces.size(); i += 1) {
      if (on == nullptr || on(row)) frame_.push_back({&m, i});
    }
  }
  /** Pieces this frame so far. */
  std::size_t count() const { return frame_.size(); }
  /** The first generator this frame drawn as a stand-in or making nothing, and why ("" when every one was made). */
  std::string why() const {
    for (const Placed& p : frame_) {
      if (!p.made->made.why.empty()) return p.made->made.why;
    }
    return "";
  }
  /** How many times a generator has been made: a check that a frame, a move of the camera or a pick makes none again. */
  long long makes() const { return makes_; }

  /** Draws this frame's pieces into `picture` from `camera`, as LevelShapes::draw does; `clear` clears it first. */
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
      Made& m = *p.made;
      const GenPiece& piece = m.made.pieces[p.piece];
      const int id = mesh_id(m, piece.mesh);
      if (id < 0) continue;
      gpu::MeshDraw d;
      d.mesh = id;
      if (piece.lod >= 0) {
        const int lod = mesh_id(m, piece.lod);
        if (lod >= 0) d.lod = gpu::MeshDraw::Lod{lod, piece.lod_error};
      }
      d.look = looks_[int(piece.look)];
      d.matrix = mirrored(piece.matrix);
      draws.push_back(d);
    }
    // A generator gone from the level for a while lets its meshes go.
    for (auto it = cache_.begin(); it != cache_.end();) {
      if (draws_ - it->second.seen > 600) {
        for (const std::string& k : it->second.gpu_keys) {
          if (!k.empty()) pass_.remove_mesh(k);
        }
        it = cache_.erase(it);
      } else {
        ++it;
      }
    }
    draws_ += 1;
    const double eye[3] = {-camera.eye[0], camera.eye[1], camera.eye[2]}, at[3] = {-camera.target[0], camera.target[1], camera.target[2]};  // Mirrored in x.
    const double dist = std::hypot(at[0] - eye[0], at[1] - eye[1], at[2] - eye[2]);
    const gpu::Projection view = gpu::projection_of(gpu::PerspShot{{eye[0], eye[1], eye[2]}, {at[0], at[1], at[2]}, camera.fov * M_PI / 180}, width, height, std::max(400.0, dist * 4));
    gpu::MeshTarget target;
    target.colour = picture, target.format = gpu::Format::rgba8, target.depth = depth_, target.depth_format = gpu::Format::depth32f;
    target.width = width, target.height = height, target.bottom_up = true;
    gpu::MeshStyle style;
    style.shadows = std::nullopt;
    gfx_.begin_frame();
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

  /** The box round this frame's triangles along `axes`, as LevelShapes::box gives it. False when there are none. */
  /** Each of this frame's triangles in the world (the game's space, as box has it), corner by corner, for App::drawn_screen;
      none past `most` in all (a relief is a great many): gives how many, or more than `most` when it stopped there. */
  template <class Each>
  std::size_t triangles(Each&& each, std::size_t most) const {
    std::size_t n = 0;
    for (const Placed& p : frame_) {
      const GenPiece& piece = p.made->made.pieces[p.piece];
      if (piece.mesh < 0) continue;
      const GenMesh& mesh = p.made->made.meshes[std::size_t(piece.mesh)];
      const std::vector<float>& v = mesh.positions;
      const std::array<float, 16>& m = piece.matrix;
      const auto at = [&](std::uint32_t i) {
        const std::size_t k = std::size_t(i) * 3;
        return std::array<double, 3>{m[0] * v[k] + m[4] * v[k + 1] + m[8] * v[k + 2] + m[12], m[1] * v[k] + m[5] * v[k + 1] + m[9] * v[k + 2] + m[13], m[2] * v[k] + m[6] * v[k + 1] + m[10] * v[k + 2] + m[14]};
      };
      for (std::size_t i = 0; i + 2 < mesh.indices.size(); i += 3) {
        if (++n > most) return n;
        const std::uint32_t a = mesh.indices[i], b = mesh.indices[i + 1], c = mesh.indices[i + 2];
        if (std::size_t(std::max({a, b, c})) * 3 + 2 >= v.size()) continue;
        each(at(a), at(b), at(c));
      }
    }
    return n;
  }

  bool box(const double axes[9], double lo[3], double hi[3]) const {
    bool any = false;
    for (int k = 0; k < 3; k += 1) lo[k] = INFINITY, hi[k] = -INFINITY;
    for (const Placed& p : frame_) {
      const GenPiece& piece = p.made->made.pieces[p.piece];
      if (piece.mesh < 0) continue;
      const std::vector<float>& v = p.made->made.meshes[std::size_t(piece.mesh)].positions;
      const std::array<float, 16>& m = piece.matrix;
      for (std::size_t i = 0; i + 2 < v.size(); i += 3) {
        const double w[3] = {m[0] * v[i] + m[4] * v[i + 1] + m[8] * v[i + 2] + m[12], m[1] * v[i] + m[5] * v[i + 1] + m[9] * v[i + 2] + m[13], m[2] * v[i] + m[6] * v[i + 1] + m[10] * v[i + 2] + m[14]};
        for (int k = 0; k < 3; k += 1) {
          const double along = axes[k * 3] * w[0] + axes[k * 3 + 1] * w[1] + axes[k * 3 + 2] * w[2];
          lo[k] = std::min(lo[k], along), hi[k] = std::max(hi[k], along);
        }
        any = true;
      }
    }
    return any;
  }

 private:
  struct Made {
    GenMade made;
    std::vector<std::string> gpu_keys;  // A mesh's in the pass, once it's been set; "" before.
    std::vector<int> ids;
    long long seen = 0;
  };
  struct Placed {
    Made* made;
    std::size_t piece;
  };

  // The generator's pieces, made again only when something it reads changed.
  Made& made(const GenPlace& g) {
    const std::string key = gen_key(g, all_);
    auto it = cache_.find(key);
    if (it != cache_.end()) return it->second;
    Made& m = cache_[key];
    m.made = make_gen(g, all_);
    m.gpu_keys.assign(m.made.meshes.size(), "");
    m.ids.assign(m.made.meshes.size(), -1);
    m.seen = draws_;
    makes_ += 1;
    if (!m.made.why.empty()) std::fprintf(stderr, "keel: generator %s: %s\n", g.id.c_str(), m.made.why.c_str());
    return m;
  }
  int mesh_id(Made& m, int mesh) {
    if (mesh < 0 || std::size_t(mesh) >= m.made.meshes.size()) return -1;
    if (m.ids[std::size_t(mesh)] >= 0) return m.ids[std::size_t(mesh)];
    const GenMesh& g = m.made.meshes[std::size_t(mesh)];
    if (g.indices.empty()) return -1;
    m.gpu_keys[std::size_t(mesh)] = "gen#" + std::to_string(serial_++);
    m.ids[std::size_t(mesh)] = pass_.set_mesh(m.gpu_keys[std::size_t(mesh)], look_mesh(g));
    return m.ids[std::size_t(mesh)];
  }
  // Mirrored in x, as LevelShapes' meshes, places and camera are: the picture comes out as the editor's camera sees it.
  static std::array<float, 16> mirrored(const std::array<float, 16>& m) {
    std::array<float, 16> out = m;
    for (int c = 0; c < 4; c += 1)
      for (int r = 0; r < 4; r += 1) {
        if ((c == 0) != (r == 0)) out[std::size_t(c * 4 + r)] = -m[std::size_t(c * 4 + r)];
      }
    return out;
  }
  static gpu::LookMesh look_mesh(const GenMesh& mesh) {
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

  gpu::Gfx& gfx_;
  gpu::MeshPass pass_;
  std::array<int, 5> looks_{};
  std::map<std::string, Made> cache_;
  std::vector<GenPlace> all_;
  std::vector<Placed> frame_;
  gpu::Texture depth_ = nullptr;
  int depth_w_ = 0, depth_h_ = 0;
  long long draws_ = 0, serial_ = 0, makes_ = 0;
};

}  // namespace keel::platform
