// The frame loop: draws the scene with keel_gpu, adds the marks that sit over it, and handles the mouse. [private]
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <thread>
#include "keel/colour.hpp"
#include "keel/gpu/gfx_sdl.hpp"
#include "keel/gpu/mesh_pass.hpp"
#include "keel/look_table.hpp"
#include "keel/mesh.hpp"
#include "viewport.hpp"

using namespace keel::gpu;

namespace {

constexpr double kPi = 3.14159265358979;
using V3 = std::array<double, 3>;

/** sRGB bytes' worth of colour to a role: OKLCH, as look tables take it. */
keel::RoleLook role(float r, float g, float b, keel::LookFinish finish = keel::LookFinish::matte) {
  auto line = [](float c) { return c <= 0.04045f ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
  const double R = line(r), G = line(g), B = line(b);
  const double l = std::cbrt(0.4122214708 * R + 0.5363325363 * G + 0.0514459929 * B);
  const double m = std::cbrt(0.2119034982 * R + 0.6806995451 * G + 0.1073969566 * B);
  const double s = std::cbrt(0.0883024619 * R + 0.2817188376 * G + 0.6299787005 * B);
  const double L = 0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s;
  const double A = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
  const double Bb = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
  keel::RoleLook out;
  out.hue = std::fmod(std::atan2(Bb, A) * 180 / kPi + 360, 360);
  out.chroma = std::hypot(A, Bb);
  out.light = L;
  out.finish = finish;
  return out;
}

LookSet lookSet(const keel::LookTextures& t) {
  LookSet out;
  out.palette = {t.palette.width, t.palette.height, t.palette.rgba};
  out.paints = {t.paints.width, t.paints.height, t.paints.data};
  out.looks = {t.looks.width, t.looks.height, t.looks.data};
  out.places = LookSet::Words{t.places.width, t.places.height, t.places.data};
  out.decals = LookSet::Rgba8{t.decals.width, t.decals.height, t.decals.rgba};
  return out;
}

constexpr int kPartHues = 8;

/** Molten's five paints: hull, trim, glass, glow, dark. Three colours come from the recipe; glass and dark are the editor's. */
keel::LayerPaint paintsOf(const Asset& a) {
  auto& c = a.colours;
  keel::LayerPaint p(5);
  p.reserve(5 + kPartHues);
  const auto finish = a.matte ? keel::LookFinish::matte : keel::LookFinish::metal;
  p[0] = keel::SlotPaint{role(c[0], c[1], c[2], finish)};
  p[1] = keel::SlotPaint{role(c[3], c[4], c[5], finish)};
  p[2] = keel::SlotPaint{role(0.16f, 0.26f, 0.36f, keel::LookFinish::metal)};
  p[3] = keel::SlotPaint{role(c[6], c[7], c[8], keel::LookFinish::glow)};
  p[4] = keel::SlotPaint{role(0.11f, 0.12f, 0.15f)};
  for (int i = 0; i < kPartHues; i++) { // Parts view: one hue for each part, round the wheel
    keel::RoleLook r;
    r.hue = i * 360.0 / kPartHues; r.chroma = 0.13; r.light = 0.74;
    p.push_back(keel::SlotPaint{r});
  }
  return p;
}

/** `parts`: paint by part number, for the Parts view. */
LookMesh meshOf(const Asset& a, bool parts = false) {
  LookMesh m;
  const size_t n = a.art.size() / 8;
  m.positions.reserve(n * 3); m.normals.reserve(n * 3); m.attrs.reserve(n * 4); m.bodies.reserve(n * 3); m.indices.reserve(n);
  const auto& b = a.bounds;
  for (size_t i = 0; i < n; i++) {
    const float* v = a.art.data() + i * 8;
    m.positions.insert(m.positions.end(), {v[0], v[1], v[2]});
    m.normals.insert(m.normals.end(), {v[3], v[4], v[5]});
    m.attrs.insert(m.attrs.end(), {parts ? (float)(5 + (int)v[6] % kPartHues) : v[7], 0, 0, v[6]});
    for (int k = 0; k < 3; k++) m.bodies.push_back((v[k] - b[k]) / std::max(1e-5f, b[k + 3] - b[k]));
    m.indices.push_back((uint32_t)i);
  }
  return m;
}

V3 add(V3 a, V3 b, double k = 1) { return {a[0] + b[0] * k, a[1] + b[1] * k, a[2] + b[2] * k}; }

constexpr const char* kFloor = "#floor";
constexpr int kFloorHalf = 40; // metres each way from the middle

/** The ground the editor stands a scene on: metre squares in two greys, so size and distance read. Not picked. At y = 0, or
 * just under the lowest thing when something reaches below that (a space scene), so it never hides what's there. */
std::shared_ptr<Asset> floorAsset() {
  auto a = std::make_shared<Asset>();
  a->key = a->prefix = kFloor;
  a->matte = true;
  a->colours = {0.22f, 0.24f, 0.28f, 0.18f, 0.2f, 0.235f, 0.5f, 0.8f, 1.f};
  a->art.reserve((size_t)(2 * kFloorHalf) * (2 * kFloorHalf) * 6 * 8);
  for (int x = -kFloorHalf; x < kFloorHalf; x++) for (int z = -kFloorHalf; z < kFloorHalf; z++) {
    const float paint = (float)((x + z) & 1), x0 = (float)x, x1 = x0 + 1, z0 = (float)z, z1 = z0 + 1;
    for (auto [px, pz] : {std::pair{x0, z0}, {x0, z1}, {x1, z1}, {x0, z0}, {x1, z1}, {x1, z0}}) a->art.insert(a->art.end(), {px, 0.f, pz, 0.f, 1.f, 0.f, 0.f, paint});
  }
  a->bounds = {(float)-kFloorHalf, 0, (float)-kFloorHalf, (float)kFloorHalf, 0, (float)kFloorHalf};
  return a;
}

/** The marks over the picture. They're plain lines, drawn into the finished pixels. */
struct Canvas {
  uint8_t* px; int w, h;
  void dot(int x, int y, const uint8_t* c) {
    if (x < 0 || y < 0 || x >= w || y >= h) return;
    uint8_t* p = px + ((size_t)y * w + x) * 4;
    p[0] = c[0]; p[1] = c[1]; p[2] = c[2];
  }
  void line(double x0, double y0, double x1, double y1, const uint8_t* c, int thick = 1) {
    const int n = (int)std::min(6000.0, std::max(std::fabs(x1 - x0), std::fabs(y1 - y0))) + 1;
    for (int i = 0; i <= n; i++) {
      const double t = (double)i / n;
      const int x = (int)(x0 + (x1 - x0) * t), y = (int)(y0 + (y1 - y0) * t);
      for (int a = 0; a < thick; a++) for (int b = 0; b < thick; b++) dot(x + a, y + b, c);
    }
  }
};

const uint8_t kAxis[3][3] = {{0xff, 0x5f, 0x79}, {0x8d, 0xe0, 0x8f}, {0x8d, 0x9b, 0xff}};
const uint8_t kMark[3] = {0x8d, 0x9b, 0xff};
const uint8_t kGrid[3] = {0x33, 0x3a, 0x48};
const uint8_t kWire[3] = {0x9a, 0xa4, 0xb8};
const uint8_t kPart[3] = {0xff, 0xd8, 0x6b};

double segmentDistance(double x, double y, const std::array<double, 3>& a, const std::array<double, 3>& b) {
  const double dx = b[0] - a[0], dy = b[1] - a[1], len = dx * dx + dy * dy;
  const double t = len > 0 ? std::clamp(((x - a[0]) * dx + (y - a[1]) * dy) / len, 0.0, 1.0) : 0;
  return std::hypot(x - a[0] - dx * t, y - a[1] - dy * t);
}

/** Where the line of sight through a picture pixel meets the level plane y = `level`, in front and within `far`. */
bool onLevel(const Projection& v, double px, double py, double level, double far, V3& out) {
  const double w = v.width, h = v.height;
  const double sx = (px - w / 2) / (w / 2) * v.tan_half_fov * (w / h), sy = -(py - h / 2) / (h / 2) * v.tan_half_fov;
  V3 d;
  for (int c = 0; c < 3; c++) d[c] = v.forward[c] + v.right[c] * sx + v.up[c] * sy;
  if (std::fabs(d[1]) < 1e-9) return false;
  const double t = (level - v.origin[1]) / d[1];
  if (t <= 0 || t * std::hypot(d[0], d[1], d[2]) > far) return false;
  out = add({v.origin[0], v.origin[1], v.origin[2]}, d, t);
  return true;
}

}  // namespace

int runRender() {
  SDL_SetHint(SDL_HINT_MAC_BACKGROUND_APP, "1"); // no Dock icon: the shell is the app
  if (!SDL_Init(SDL_INIT_VIDEO)) fprintf(stderr, "viewport: SDL_Init: %s\n", SDL_GetError());
  SDL_GPUDevice* device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_MSL | SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
  if (!device) { fprintf(stderr, "viewport: no GPU device: %s\n", SDL_GetError()); return 3; }
  auto gfx = make_sdl_gfx(device);
  auto present = makePresent();
  {
    MeshPass pass(*gfx);
    keel::LookTable table;
    table.add(keel::LayerPaint(1));
    pass.set_looks(lookSet(table.textures()));

    struct Loaded { std::shared_ptr<Asset> asset; int mesh = -1, partsMesh = -1, look = 0; std::map<int, std::string> paths; };
    std::map<std::string, Loaded> assets;
    std::vector<std::array<float, 16>> matrices;
    std::vector<Placed> placed;
    std::vector<MeshDraw> draws;
    std::vector<std::string> drawIds;
    std::array<float, 32> glow{};
    glow[3] = 1;
    std::array<float, 32 * 4> bloom{};
    bloom[3 * 4] = 0.6f; bloom[3 * 4 + 1] = 0.8f; bloom[3 * 4 + 2] = 1; bloom[3 * 4 + 3] = 1;

    double yaw = 0.7, pitch = 0.5, dist = 0;
    {
      std::lock_guard<std::mutex> l(g.lock);
      g.newAssets.insert(g.newAssets.begin(), floorAsset());
    }
    V3 focus{0, 0, 0};
    uint32_t stamp = ~0u;
    std::vector<uint8_t> pixels;
    int w = (int)g.size[0], h = (int)g.size[1];

    // The mouse. `press` is where the button went down; `axis` is the handle being dragged, -1 for none. A press off the
    // handles asks what's under it: a thing slides along the level it stands on (`slide`, held by `grab`, the thing's
    // offset from the pointer on that level), and empty space orbits. `got` is that answer: 0 waiting, 1 a thing, 2 nothing.
    struct { bool down = false, moved = false, slide = false; float x = 0, y = 0, lastX = 0, lastY = 0; int axis = -1, seq = 0, got = 0; V3 grab{0, 0, 0}; } press;
    std::string dragId;
    struct Wanted { uint64_t ticket; std::string rid; double at; int press = 0; };
    std::map<uint64_t, Wanted> wanted;
    std::vector<PickAsk> asks, floors;
    std::vector<Input> inputs;

    const bool probe = getenv("KEEL_VP_PROBE"); // the lag gate reads this square off the screen
    bool flash = false;
    auto next = std::chrono::steady_clock::now();
    double last = 0;
    while (!g.stop) {
      const double began = nowSeconds();
      std::vector<std::shared_ptr<Asset>> fresh;
      std::string selected, captureTo, mode, light;
      int selectedPart = -1;
      bool grid = false;
      {
        std::lock_guard<std::mutex> l(g.lock);
        fresh.swap(g.newAssets);
        inputs.clear(); inputs.swap(g.inputs);
        asks.clear(); asks.swap(g.picks);
        floors.clear(); floors.swap(g.floors);
        if (stamp != g.placedStamp) { stamp = g.placedStamp; if (dragId.empty()) placed = g.placed; }
        selected = g.selected;
        selectedPart = g.selectedPart;
        mode = g.view;
        light = g.light;
        grid = g.overlay;
        captureTo.swap(g.captureTo);
        w = std::clamp((int)g.size[0], 16, 7680); h = std::clamp((int)g.size[1], 16, 4320);
      }
      for (auto& a : fresh) {
        Loaded& l = assets[a->key];
        l.asset = a;
        l.mesh = pass.set_mesh(a->key, meshOf(*a));
        l.partsMesh = pass.set_mesh(a->key + "#parts", meshOf(*a, true));
        l.paths.clear();
        for (auto& p : a->parts) l.paths[p.number] = a->prefix + "." + p.path;
      }
      if (!fresh.empty()) {
        // (A paint already in the table gives back its look: every plain shape shares one. So keep what add says.)
        keel::LookTable table;
        for (auto& [key, l] : assets) l.look = table.add(paintsOf(*l.asset));
        pass.set_looks(lookSet(table.textures()));
      }

      // The camera frames what's there the first time there is something.
      double radius = 1, ground = 0; // ground: the floor's height, y = 0 unless something reaches below it
      bool shown = false; // a placed thing whose mesh is here; the floor alone doesn't count
      for (auto& p : placed) {
        auto it = assets.find(p.key);
        if (it == assets.end()) continue;
        shown = true;
        ground = std::min(ground, p.pos[1] + it->second.asset->bounds[1] * p.scale - 0.01);
        auto& b = it->second.asset->bounds;
        radius = std::max({radius, std::hypot(b[3] - b[0], b[4] - b[1], b[5] - b[2]) * p.scale * 0.5, std::hypot(p.pos[0], p.pos[1], p.pos[2])});
      }
      if (!dist && shown) dist = radius * 2.4;
      const double far = std::max(200.0, dist + radius * 4);
      const double d = dist ? dist : 10;
      const V3 eye = add(focus, {std::cos(pitch) * std::sin(yaw), std::sin(pitch), std::cos(pitch) * std::cos(yaw)}, d);
      Projection view = projection_of(PerspShot{eye, focus, 0.75}, w, h, far);
      const double reach = std::min(far, d * 4); // a drop or a slide near the horizon stops here, not kilometres out

      auto worldOf = [&](const Placed& p) { return p.pos; };
      auto axisEnd = [&](const Placed& p, int axis) {
        V3 dir{0, 0, 0};
        dir[axis] = view.tan_half_fov * 0.24 * d; // about a quarter of the picture's height
        return add(worldOf(p), dir);
      };
      Placed* sel = nullptr;
      for (auto& p : placed) if (p.id == selected) sel = &p;

      auto placedById = [&](const std::string& id) -> Placed* {
        for (auto& p : placed) if (p.id == id) return &p;
        return nullptr;
      };
      // The shell makes a move an edit; until it comes back, this copy and the shared one hold where it was let go.
      auto sendMoved = [&](const Placed& p) {
        char b[200];
        snprintf(b, sizeof b, "{\"evt\":\"moved\",\"id\":\"%s\",\"pos\":[%.4f,%.4f,%.4f]}", p.id.c_str(), p.pos[0], p.pos[1], p.pos[2]);
        sendEvent(b);
        std::lock_guard<std::mutex> l(g.lock);
        for (auto& q : g.placed) if (q.id == p.id) q.pos = p.pos;
      };
      auto deselect = [&] {
        std::lock_guard<std::mutex> l(g.lock);
        g.selected.clear();
        g.selectedPart = -1;
        sendEvent("{\"evt\":\"pick\",\"hit\":false,\"id\":\"\",\"part\":-1,\"path\":\"\",\"ms\":0}");
      };

      // The mouse, oldest first.
      struct PressAsk { float x, y; int seq; };
      std::vector<PressAsk> pressPicks;
      for (auto& in : inputs) {
        const double px = in.x * w, py = in.y * h;
        if (in.kind == 1) {
          flash = !flash;
          press.down = true; press.moved = false; press.slide = false; press.x = press.lastX = in.x; press.y = press.lastY = in.y; press.axis = -1;
          press.seq++; press.got = 0;
          // The nearest handle within reach, but not at its middle, where all three meet: a press there moves it freely.
          if (sel) {
            const auto mid = view.project(worldOf(*sel));
            double best = 12;
            if (std::hypot(px - mid[0], py - mid[1]) > 16) for (int a = 0; a < 3; a++) {
              const double gap = segmentDistance(px, py, mid, view.project(axisEnd(*sel, a)));
              if (gap < best) { best = gap; press.axis = a; dragId = sel->id; }
            }
          }
          if (press.axis < 0) pressPicks.push_back({in.x, in.y, press.seq});
        } else if (in.kind == 2 && press.down) {
          if (std::hypot((in.x - press.x) * w, (in.y - press.y) * h) > 4) press.moved = true;
          Placed* held = press.slide ? placedById(dragId) : nullptr;
          V3 at;
          if (press.axis >= 0 && sel) {
            const auto a = view.project(worldOf(*sel)), b = view.project(axisEnd(*sel, press.axis));
            const double sx = b[0] - a[0], sy = b[1] - a[1], len = sx * sx + sy * sy;
            if (len > 1) sel->pos[press.axis] += ((in.x - press.lastX) * w * sx + (in.y - press.lastY) * h * sy) / len * view.tan_half_fov * 0.24 * d;
          } else if (held) {
            if (onLevel(view, px, py, held->pos[1], reach, at)) { held->pos[0] = at[0] + press.grab[0]; held->pos[2] = at[2] + press.grab[2]; }
          } else if (press.moved && press.got == 2) {
            yaw -= (in.x - press.lastX) * 4;
            pitch = std::clamp(pitch + (double)(in.y - press.lastY) * 3, -1.4, 1.4);
          }
          press.lastX = in.x; press.lastY = in.y;
        } else if (in.kind == 3 && press.down) {
          press.down = false;
          press.lastX = in.x; press.lastY = in.y;
          Placed* held = press.slide ? placedById(dragId) : nullptr;
          if (press.axis >= 0 && sel && press.moved) sendMoved(*sel);
          else if (held && press.moved) sendMoved(*held);
          else if (!press.moved && press.got == 2) deselect(); // a click on nothing; one still waiting is answered below
          if (press.slide) { std::lock_guard<std::mutex> l(g.lock); g.held.clear(); }
          press.slide = false;
          dragId.clear();
        } else if (in.kind == 4) {
          dist = std::clamp(dist * std::exp(in.y * 0.004), radius * 0.2, radius * 30);
        }
      }
      // Where a drag from a panel would land: the floor under the pointer.
      for (auto& f : floors) {
        V3 at;
        char b[200];
        if (onLevel(view, f.x * w, f.y * h, ground, reach, at)) snprintf(b, sizeof b, "{\"hit\":true,\"pos\":[%.4f,%.4f,%.4f]}", at[0], at[1], at[2]);
        else snprintf(b, sizeof b, "{\"hit\":false}");
        sendEvent("{\"rid\":" + f.rid + ",\"result\":" + b + "}");
      }

      matrices.resize(placed.size());
      draws.clear();
      drawIds.clear();
      const bool work = light != "game"; // the editor's floor and work light, or what the game itself draws
      if (auto f = assets.find(kFloor); work && f != assets.end()) { // the ground, first; an empty id, so a pick on it is a miss
        MeshDraw dr;
        dr.mesh = f->second.mesh;
        dr.look = f->second.look;
        dr.matrix[13] = (float)ground;
        draws.push_back(dr);
        drawIds.push_back("");
      }
      for (size_t i = 0; i < placed.size(); i++) {
        auto it = assets.find(placed[i].key);
        if (it == assets.end()) continue;
        matrices[i] = keel::mesh_matrix({.x = placed[i].pos[0], .y = placed[i].pos[1], .z = placed[i].pos[2], .yaw = placed[i].yaw, .scale = placed[i].scale});
        MeshDraw dr;
        dr.mesh = mode == "parts" ? it->second.partsMesh : it->second.mesh;
        dr.look = it->second.look;
        dr.matrix = matrices[i];
        dr.glow = glow;
        dr.bloom = bloom;
        draws.push_back(dr);
        drawIds.push_back(placed[i].id);
      }

      MeshStyle style;
      style.clear = std::array<double, 3>{0.015, 0.02, 0.035};
      style.outline = 0.6;
      style.bloom = 4;
      style.cull = false; // so a pick's draw is the index it says, and nothing goes missing at the edges
      if (work) { // a steady light to model by, whatever the game's own lighting is doing
        style.ambient = 0.3;
        style.fog = MeshFog{style.clear.value(), d * 1.5, d * 4};         // the floor fades into the sky, no edge
        style.shadows = ShadowStyle{.reach = std::max(12.0, radius * 4)}; // a sharp map near what's there, not over all the floor
      }
      const MeshTarget target = pass.picture(w, h);
      gfx->begin_frame();
      pass.draw(target, view, draws, style);
      for (auto& c : pressPicks) {
        const uint64_t t = pass.request_pick((int)(c.x * w), (int)(c.y * h));
        if (t) wanted[t] = {t, "", nowSeconds(), c.seq};
        else if (c.seq == press.seq) press.got = 2; // refused: as if nothing were there, so the drag orbits
      }
      for (auto& a : asks) {
        const uint64_t t = pass.request_pick((int)(a.x * w), (int)(a.y * h));
        if (t) wanted[t] = {t, a.rid, nowSeconds()};
        else sendEvent("{\"rid\":" + a.rid + ",\"error\":\"pick refused\"}");
      }
      gfx->end_frame();

      if (!gfx->read_rgba8(target.colour, pixels, true)) { fprintf(stderr, "viewport: read failed\n"); return 4; }
      for (size_t i = 3; i < pixels.size(); i += 4) pixels[i] = 255;
      Canvas canvas{pixels.data(), w, h};
      if (grid) for (int i = -10; i <= 10; i++) {
        const double s = radius * 0.4;
        auto a = view.project({i * s, 0, -10 * s}), b = view.project({i * s, 0, 10 * s}), c = view.project({-10 * s, 0, i * s}), e = view.project({10 * s, 0, i * s});
        canvas.line(a[0], a[1], b[0], b[1], kGrid);
        canvas.line(c[0], c[1], e[0], e[1], kGrid);
      }
      // Edges of placed art, as the matrices put it in the world. `only`: one part's triangles.
      auto edges = [&](size_t i, int only, const uint8_t* colour, int thick) {
        auto it = assets.find(placed[i].key);
        if (it == assets.end()) return;
        const auto& m = matrices[i];
        const auto& art = it->second.asset->art;
        for (size_t t = 0; t + 24 <= art.size(); t += 24) {
          if (only >= 0 && (int)art[t + 6] != only) continue;
          std::array<double, 3> s[3];
          for (int k = 0; k < 3; k++) {
            const float* v = art.data() + t + k * 8;
            s[k] = view.project({m[0] * v[0] + m[4] * v[1] + m[8] * v[2] + m[12], m[1] * v[0] + m[5] * v[1] + m[9] * v[2] + m[13], m[2] * v[0] + m[6] * v[1] + m[10] * v[2] + m[14]});
          }
          if (s[0][2] <= 0.5 || s[1][2] <= 0.5 || s[2][2] <= 0.5) continue; // behind the camera: depth 0.5 is the eye
          for (int k = 0; k < 3; k++) canvas.line(s[k][0], s[k][1], s[(k + 1) % 3][0], s[(k + 1) % 3][1], colour, thick);
        }
      };
      if (mode == "wire") {
        for (size_t i = 0; i < pixels.size(); i += 4) { pixels[i] = 4; pixels[i + 1] = 5; pixels[i + 2] = 9; }
        for (size_t i = 0; i < placed.size(); i++) edges(i, -1, placed[i].id == selected ? kMark : kWire, 1);
      }
      if (sel && selectedPart >= 0) for (size_t i = 0; i < placed.size(); i++) if (&placed[i] == sel) edges(i, selectedPart, kPart, 1);
      if (sel) {
        auto it = assets.find(sel->key);
        const auto mid = view.project(worldOf(*sel));
        if (it != assets.end()) {
          // Corners of the box the thing sits in, on screen.
          auto& b = it->second.asset->bounds;
          double x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
          for (int k = 0; k < 8; k++) {
            auto s = view.project(add(worldOf(*sel), {b[k & 1 ? 3 : 0] * sel->scale, b[k & 2 ? 4 : 1] * sel->scale, b[k & 4 ? 5 : 2] * sel->scale}));
            x0 = std::min(x0, s[0]); y0 = std::min(y0, s[1]); x1 = std::max(x1, s[0]); y1 = std::max(y1, s[1]);
          }
          const double t = std::min(14.0, (x1 - x0) / 4);
          for (int sx : {0, 1}) for (int sy : {0, 1}) {
            const double x = sx ? x1 : x0, y = sy ? y1 : y0;
            canvas.line(x, y, x + (sx ? -t : t), y, kMark, 2);
            canvas.line(x, y, x, y + (sy ? -t : t), kMark, 2);
          }
        }
        for (int a = 0; a < 3; a++) {
          auto e = view.project(axisEnd(*sel, a));
          canvas.line(mid[0], mid[1], e[0], e[1], kAxis[a], 3);
          std::lock_guard<std::mutex> l(g.lock);
          g.handles[a][0] = (float)(e[0] / w); g.handles[a][1] = (float)(e[1] / h);
          g.handleMid[0] = (float)(mid[0] / w); g.handleMid[1] = (float)(mid[1] / h);
        }
      }
      if (probe) { // and the tear gate finds the picture's edges by this green frame
        const auto edge = [&](int x, int y) { uint8_t* p = pixels.data() + (size_t)(y * w + x) * 4; p[0] = 0; p[1] = 255; p[2] = 0; };
        for (int y = 0; y < h; y++) for (int x = 0; x < 8 && x < w; x++) { edge(x, y); edge(w - 1 - x, y); }
      }
      if (probe) for (int y = 0; y < std::min(h, 80); y++) for (int x = w / 2 - 80; x < w / 2 + 80; x++) {
        uint8_t* p = pixels.data() + (size_t)(y * w + x) * 4;
        p[0] = p[1] = p[2] = flash ? 255 : 0;
      }
      if (!captureTo.empty()) { writePng(captureTo, pixels.data(), w, h); sendEvent("{\"evt\":\"capture\",\"path\":\"" + captureTo + "\"}"); }
      const uint64_t frame = g.frame.fetch_add(1) + 1;
      present->show(pixels.data(), w, h, frame);

      MeshPick pick;
      while (pass.poll_pick(pick)) {
        auto it = wanted.find(pick.ticket);
        if (it == wanted.end()) continue;
        Wanted want = it->second;
        wanted.erase(it);
        std::string id, path;
        if (pick.hit && pick.draw >= 0 && pick.draw < (int)drawIds.size()) {
          id = drawIds[pick.draw];
          for (auto& p : placed) if (p.id == id) {
            auto a = assets.find(p.key);
            if (a == assets.end()) continue;
            auto n = a->second.paths.find(pick.part);
            if (n != a->second.paths.end()) path = n->second;
          }
        }
        char ms[40];
        snprintf(ms, sizeof ms, "%.2f", (nowSeconds() - want.at) * 1000);
        const std::string body = "\"hit\":" + std::string(id.empty() ? "false" : "true") + ",\"id\":\"" + id + "\",\"part\":" + std::to_string(pick.part) + ",\"path\":\"" + path + "\",\"ms\":" + ms;
        if (!want.rid.empty()) sendEvent("{\"rid\":" + want.rid + ",\"result\":{" + body + "}}");
        else if (want.press == press.seq) {
          press.got = id.empty() ? 2 : 1;
          if (id.empty()) {
            if (!press.down && !press.moved) deselect(); // the click was let go before this came back
          } else {
            {
              std::lock_guard<std::mutex> l(g.lock);
              g.selected = id;
              g.selectedPart = pick.part;
              sendEvent("{\"evt\":\"pick\"," + body + "}");
            }
            // The thing follows the pointer along the level it stands on, held where it was pressed. The answer can come
            // after the pointer has moved on, or even been let go: it catches up to the pointer, or lands where it was let go.
            Placed* p = press.moved || press.down ? placedById(id) : nullptr;
            V3 from, to;
            if (p && onLevel(view, press.x * w, press.y * h, p->pos[1], far, from)) {
              press.grab = {p->pos[0] - from[0], 0, p->pos[2] - from[2]};
              if (press.moved && onLevel(view, press.lastX * w, press.lastY * h, p->pos[1], reach, to)) { p->pos[0] = to[0] + press.grab[0]; p->pos[2] = to[2] + press.grab[2]; }
              if (press.down) {
                press.slide = true;
                dragId = id;
                std::lock_guard<std::mutex> l(g.lock);
                g.held = id;
              } else if (press.moved) sendMoved(*p);
            }
          }
        }
        g.picksDone++;
      }

      const double t = nowSeconds();
      {
        std::lock_guard<std::mutex> l(g.lock);
        g.workMs.push_back((float)((t - began) * 1000)); if (g.workMs.size() > 4096) g.workMs.erase(g.workMs.begin(), g.workMs.begin() + 2048);
        if (last > 0) { g.frameMs.push_back((float)((t - last) * 1000)); if (g.frameMs.size() > 4096) g.frameMs.erase(g.frameMs.begin(), g.frameMs.begin() + 2048); }
      }
      last = t;
      next += std::chrono::microseconds(16667);
      const auto now = std::chrono::steady_clock::now();
      if (next < now) next = now;
      std::this_thread::sleep_until(next);
    }
  }
  gfx.reset();
  SDL_DestroyGPUDevice(device);
  return 0;
}
