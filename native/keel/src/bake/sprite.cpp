// keel/sprite.hpp: specimen-sprite.ts (materialLight, shadowMap, raster, contactShadow, spriteFraming, specimenSprite) and
// specimen-volumes.ts (paintVolumes), in the TypeScript's operation order. Math.sin / cos / pow / exp are keel::jsmath (V8's,
// to the bit), Math.hypot keel::dhypot, Math.max / min keel::js::max / min (NaN and signed zeros as JavaScript), `%` std::fmod,
// `x ** 2` x * x (V8's pow returns exactly that), Float32Array / Int16Array / Uint8Array stores the same conversions.
//
// Where this differs from the TypeScript's shape, it only skips work whose result is overwritten or never read:
//   - the mesh raster runs in two passes: the first finds each pixel's winning triangle exactly as the TypeScript's depth test
//     does (nearest z, the earlier triangle on a tie) and keeps its barycentrics; the second shades each covered pixel once,
//     with that triangle (the TypeScript shades every triangle that is nearest so far, and the last one standing is kept);
//   - projections are made once per vertex (the TypeScript projects each triangle's corners; the same expressions);
//   - per row and per pixel the edge functions' constant halves are hoisted (the same products, added in the same order);
//   - a wide triangle's rows (in the mesh raster and in the shadow map) are narrowed to the run of pixels its barycentric tests
//     can pass before they are walked -- found with those very tests, which are monotone along a row (see narrow());
//   - loops over particles and volumes are clamped to the cell rows and columns they could touch, and a volume pixel whose ray
//     clearly misses the volume's ellipsoid (every step would fail rad <= 1, so it paints nothing) is not marched;
//   - the volume noise's lattice hashes reuse each axis' fract(), computed as the TypeScript computes it.
// Each of these was checked against the plain transcription on every catalogue object at sizes 96 and 128 (levels 2 and 4,
// and continuous time), byte for byte, besides test_sprite's TypeScript vectors at 32 and 64.
#include "keel/sprite.hpp"

#include <algorithm>
#include <set>
#include <cmath>
#include <cstring>
#include <limits>

#include "keel/js_math.hpp"
#include "keel/curl.hpp"
#include "keel/dmath.hpp"
#include "keel/jsmath.hpp"

namespace keel {

struct SpriteScratch::Buffers {
  // Per vertex: camera-space positions and normals, and the projected corner (x, y, depth).
  std::vector<double> P, N, S;
  // Per pixel.
  std::vector<double> depth, bu, bw;
  std::vector<float> nrm;
  std::vector<std::int16_t> part, slot;
  std::vector<std::int32_t> win;
  std::vector<std::uint8_t> ink, dim, fill, before, classes;
  // The shadow map.
  std::vector<double> A, B, D, map;
  // The framing canvas.
  std::vector<std::uint8_t> frame, shades;
};

SpriteScratch::SpriteScratch() : b_(std::make_unique<Buffers>()) {}
SpriteScratch::~SpriteScratch() = default;
SpriteScratch::SpriteScratch(SpriteScratch&&) noexcept = default;
SpriteScratch& SpriteScratch::operator=(SpriteScratch&&) noexcept = default;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
constexpr double kFrames = kMotionFrames;
constexpr int kCanvas = 192;  // spriteFraming's M

/** specimen-sprite.ts FALLBACK: a material slot past the program's materials. */
const Material& fallback_material() {
  static const Material m{Choice<Finish>(Finish::matte), Choice<Screen>(Screen::bayer4), Choice<SurfacePattern>(SurfacePattern::none)};
  return m;
}

/** program.materials?.[Math.floor(slot / 3)] ?? FALLBACK */
const Material& material_of(const Program& program, double slot) {
  if (!program.materials) return fallback_material();
  const double i = std::floor(slot / 3);
  if (!(i >= 0) || i >= static_cast<double>(program.materials->size())) return fallback_material();
  return (*program.materials)[static_cast<std::size_t>(i)];
}

/** What raster needs of a material under a look. */
struct Surface {
  const Material* material = nullptr;
  ScreenId screen = ScreenId::bayer4;
  double grain = 0, shiny = 0;
  bool glowing = false;
};

Surface surface_of(const Material& m, const SpriteLook& look, bool lit) {
  Surface s;
  s.material = &m;
  const bool known = m.finish.known() && static_cast<int>(m.finish) < 8;
  const int f = known ? static_cast<int>(m.finish) : 0;
  if (m.screen == Screen::auto_) {
    s.screen = known && look.finishes[static_cast<std::size_t>(f)] ? *look.finishes[static_cast<std::size_t>(f)] : look.screens.body;
  } else {
    s.screen = screen_named(name_of(m.screen)).value_or(look.screens.body);
  }
  s.grain = lit && known && look.grain_finishes[static_cast<std::size_t>(f)] ? look.grain : 0;
  s.glowing = m.finish == Finish::glow;
  s.shiny = m.finish == Finish::metal ? 1 : m.finish == Finish::glass ? .8 : m.finish == Finish::water ? .7 : 0;
  return s;
}

/** norm3: v / Math.hypot(v), or v when that is 0 (or NaN). */
inline std::array<double, 3> norm3(double x, double y, double z) {
  double l = dhypot(x, y, z);
  if (l == 0 || std::isnan(l)) l = 1;
  return {x / l, y / l, z / l};
}

/** A Uint8Array store of a small whole number (NaN stores 0). */
inline std::uint8_t u8(double v) { return std::isnan(v) ? 0 : static_cast<std::uint8_t>(static_cast<int>(v)); }
/** An Int16Array store of a whole number. */
inline std::int16_t i16(double v) { return std::isfinite(v) ? static_cast<std::int16_t>(static_cast<std::int32_t>(std::fmod(std::trunc(v), 65536.0))) : 0; }

/**
 * A light value 1..3.2 lowered to a tone through a screen: the cartridge's banding (levels 2: bands 1..3), or the native
 * extension's L + 1 bands.
 */
inline std::uint8_t band_of(double light, ScreenId screen, int x, int y, int levels) {
  if (levels != 2) light = 1 + (light - 1) * levels / 2;
  const double band = std::floor(light), fraction = light - band;
  const double up = fraction < .18 ? 0 : fraction > .84 ? 1 : fraction > .18 + screen_at(screen, x, y) * .66 ? 1 : 0;
  return u8(js::min(levels + 1, band + up));
}

/**
 * Narrow a row's pixel run [lo, hi] to where `pass(x)` holds, given that `pass` is monotone in x: dir +1 (fails, then passes),
 * -1 (passes, then fails), 0 (the same everywhere). The run's end is found by stepping from `guess` (the real-arithmetic
 * crossing) with `pass` itself, so the pixels cut away are exactly ones `pass` rejects. False when nothing is left.
 *
 * Why the barycentric tests are monotone: a triangle's u at pixel x is fl(fl(A * fl(fl(x + .5) - d0) + R) / area), and every
 * IEEE rounding is a monotone function, so u (and w) only ever move one way along a row (A and area's signs say which);
 * k = (1 - u) - w then moves one way too whenever u and w do not move against each other.
 */
template <class Pass>
inline bool narrow(int& lo, int& hi, int dir, double guess, Pass pass) {
  if (lo > hi) return false;
  if (dir == 0) return pass(lo);
  int x;
  if (std::isfinite(guess)) {
    const double g = dir > 0 ? std::ceil(guess) : std::floor(guess);
    x = g <= lo ? lo : g >= hi ? hi : static_cast<int>(g);
  } else {
    x = dir > 0 ? lo : hi;
  }
  if (dir > 0) {
    if (pass(x)) {
      while (x > lo && pass(x - 1)) --x;
    } else {
      do ++x;
      while (x <= hi && !pass(x));
    }
    lo = x;
  } else {
    if (pass(x)) {
      while (x < hi && pass(x + 1)) ++x;
    } else {
      do --x;
      while (x >= lo && !pass(x));
    }
    hi = x;
  }
  return lo <= hi;
}

/** Which way a barycentric coordinate (A * (x + .5 - d0) + R) / area moves along a row: +1 up, -1 down, 0 not at all. */
inline int slope_sign(double A, double area) { return A == 0 ? 0 : (A > 0) == (area > 0) ? 1 : -1; }

/** Rows wider than this many pixels are narrowed before they are walked (narrower ones cost more to narrow than to walk). */
constexpr int kNarrowFrom = 6;

/** Monotone means finite: a triangle is narrowed only when its corner and edge values are far from overflow (and not NaN), so
 * no u, w or k along its rows can be infinite or NaN. Any other triangle is walked whole, as the TypeScript walks it. */
inline bool sane(double px, double py, double e0, double e1, double e2, double e3) {
  return std::fabs(px) + std::fabs(py) < 1e12 && std::fabs(e0) + std::fabs(e1) + std::fabs(e2) + std::fabs(e3) < 1e12;
}

/** The shadow map seen from the light (shadowMap). */
struct ShadowMap {
  bool built = false;
  double U[3]{}, V[3]{}, L[3]{};
  double a0 = 0, b0 = 0, sx = 0, sy = 0, radius = 0;
  int w = 0, h = 0;
  const double* map = nullptr;
  /** How far toward the light the nearest occluder sits, minus the point's own distance (positive: shadowed). */
  double at(double x, double y, double z) const {
    const double a = x * U[0] + y * U[1] + z * U[2], b = x * V[0] + y * V[1] + z * V[2];
    const double mx = std::floor(1 + (a - a0) * sx), my = std::floor(1 + (b - b0) * sy);
    if (std::isnan(mx) || std::isnan(my)) return std::numeric_limits<double>::quiet_NaN();
    if (mx < 0 || my < 0 || mx >= w || my >= h) return -kInf;
    return map[static_cast<std::size_t>(my) * static_cast<std::size_t>(w) + static_cast<std::size_t>(mx)] - (x * L[0] + y * L[1] + z * L[2]);
  }
};

ShadowMap shadow_map(const Program& program, const PartMesh& mesh, const std::vector<double>& P, const std::array<double, 3>& L, double scale,
                     SpriteScratch::Buffers& buf) {
  ShadowMap sm;
  sm.L[0] = L[0];
  sm.L[1] = L[1];
  sm.L[2] = L[2];
  const double up[3] = {std::fabs(L[1]) > .95 ? 1.0 : 0.0, std::fabs(L[1]) > .95 ? 0.0 : 1.0, 0};
  const auto U = norm3(up[1] * L[2] - up[2] * L[1], up[2] * L[0] - up[0] * L[2], up[0] * L[1] - up[1] * L[0]);
  const double V[3] = {L[1] * U[2] - L[2] * U[1], L[2] * U[0] - L[0] * U[2], L[0] * U[1] - L[1] * U[0]};
  for (int k = 0; k < 3; ++k) {
    sm.U[k] = U[static_cast<std::size_t>(k)];
    sm.V[k] = V[k];
  }
  const std::size_t n = P.size() / 3;
  buf.A.resize(n);
  buf.B.resize(n);
  buf.D.resize(n);
  double a0 = kInf, a1 = -kInf, b0 = kInf, b1 = -kInf, radius = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const double x = P[i * 3], y = P[i * 3 + 1], z = P[i * 3 + 2];
    buf.A[i] = x * U[0] + y * U[1] + z * U[2];
    buf.B[i] = x * V[0] + y * V[1] + z * V[2];
    buf.D[i] = x * L[0] + y * L[1] + z * L[2];
    a0 = js::min(a0, buf.A[i]);
    a1 = js::max(a1, buf.A[i]);
    b0 = js::min(b0, buf.B[i]);
    b1 = js::max(b1, buf.B[i]);
    radius = js::max(radius, dhypot(x, y, z));
  }
  sm.radius = radius;
  const double wd = js::min(256, std::ceil((a1 - a0) * scale) + 3), hd = js::min(256, std::ceil((b1 - b0) * scale) + 3);
  // (An empty mesh, or one at infinity: the TypeScript would throw making the map; here nothing is shadowed.)
  if (!(wd >= 3 && hd >= 3)) return sm;
  const int w = static_cast<int>(wd), h = static_cast<int>(hd);
  const double sx = (w - 3) / js::max(1e-6, a1 - a0), sy = (h - 3) / js::max(1e-6, b1 - b0);
  if (buf.map.capacity() < 256 * 256) buf.map.reserve(256 * 256);  // (its largest: no reallocation as views and poses change)
  buf.map.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), -kInf);
  double* map = buf.map.data();
  const std::vector<std::uint32_t>& ix = mesh.indices;
  const std::vector<double>& A = buf.A;
  const std::vector<double>& B = buf.B;
  const std::vector<double>& D = buf.D;
  for (std::size_t t = 0; t + 2 < ix.size(); t += 3) {
    const std::uint32_t i0 = ix[t], i1 = ix[t + 1], i2 = ix[t + 2];
    const Material& m = material_of(program, mesh.attrs[static_cast<std::size_t>(i0) * 4]);
    if (m.finish == Finish::vapor || m.finish == Finish::glow) continue;
    const double ax = 1 + (A[i0] - a0) * sx, ay = 1 + (B[i0] - b0) * sy, bx = 1 + (A[i1] - a0) * sx, by = 1 + (B[i1] - b0) * sy,
                 cx = 1 + (A[i2] - a0) * sx, cy = 1 + (B[i2] - b0) * sy;
    const double area = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy);
    if (std::fabs(area) < 1e-9) continue;
    const double ylo = js::max(0, std::floor(js::min(ay, by, cy))), yhi = js::min(h - 1, std::ceil(js::max(ay, by, cy)));
    const double xlo = js::max(0, std::floor(js::min(ax, bx, cx))), xhi = js::min(w - 1, std::ceil(js::max(ax, bx, cx)));
    if (!(ylo <= yhi && xlo <= xhi)) continue;
    const double e_ux = by - cy, e_uy = cx - bx, e_vx = cy - ay, e_vy = ax - cx;
    const double d0 = D[i0], d1 = D[i1], d2 = D[i2];
    const int su = slope_sign(e_ux, area), sv = slope_sign(e_vx, area), sk = su == -sv && su != 0 ? 2 : -(su != 0 ? su : sv);
    const bool wide = xhi - xlo + 1 > kNarrowFrom && sane(cx, cy, e_ux, e_uy, e_vx, e_vy);
    for (int y = static_cast<int>(ylo), y1 = static_cast<int>(yhi); y <= y1; ++y) {
      const double ry = y + .5 - cy, uy = e_uy * ry, vy = e_vy * ry;
      double* row = map + static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
      int x0 = static_cast<int>(xlo), x1 = static_cast<int>(xhi);
      if (wide) {
        auto U = [&](int x) { return (e_ux * (x + .5 - cx) + uy) / area; };
        auto V = [&](int x) { return (e_vx * (x + .5 - cx) + vy) / area; };
        if (!narrow(x0, x1, su, cx - .5 + (-.02 * area - uy) / e_ux, [&](int x) { return !(U(x) < -.02); })) continue;
        if (!narrow(x0, x1, sv, cx - .5 + (-.02 * area - vy) / e_vx, [&](int x) { return !(V(x) < -.02); })) continue;
        if (sk != 2 && !narrow(x0, x1, sk, cx - .5 + (1.02 * area - uy - vy) / (e_ux + e_vx), [&](int x) { return !(1 - U(x) - V(x) < -.02); })) continue;
      }
      for (int x = x0; x <= x1; ++x) {
        const double rx = x + .5 - cx;
        const double u = (e_ux * rx + uy) / area;
        if (u < -.02) continue;
        const double v = (e_vx * rx + vy) / area;
        if (v < -.02) continue;
        const double k = 1 - u - v;
        if (k < -.02) continue;
        const double d = u * d0 + v * d1 + k * d2;
        if (d > row[x]) row[x] = d;
      }
    }
  }
  sm.a0 = a0;
  sm.b0 = b0;
  sm.sx = sx;
  sm.sy = sy;
  sm.w = w;
  sm.h = h;
  sm.map = buf.map.data();
  sm.built = true;
  return sm;
}

// ---- specimen-volumes.ts: the CPU lowering of the palette volume shader.

inline double fract(double n) { return n - std::floor(n); }

/** noise(x, y, z): trilinear value noise of hash(X + i, Y + j, Z + k), smoothstepped, summed in the TypeScript's order (k, then
 * j, then i). Each axis' fract(c * .1031) is made once for its two lattice coordinates. */
inline double volume_noise(double x, double y, double z) {
  const double X = std::floor(x), Y = std::floor(y), Z = std::floor(z);
  auto smooth = [](double n) { return n * n * (3 - 2 * n); };
  const double fx = smooth(fract(x)), fy = smooth(fract(y)), fz = smooth(fract(z));
  const double hx[2] = {fract(X * .1031), fract((X + 1) * .1031)}, hy[2] = {fract(Y * .1031), fract((Y + 1) * .1031)},
               hz[2] = {fract(Z * .1031), fract((Z + 1) * .1031)};
  const double wx[2] = {1 - fx, fx}, wy[2] = {1 - fy, fy}, wz[2] = {1 - fz, fz};
  double n = 0;
  for (int k = 0; k < 2; ++k)
    for (int j = 0; j < 2; ++j)
      for (int i = 0; i < 2; ++i) {
        const double a = hx[i], b = hy[j], c = hz[k];
        const double d = a * (b + 33.33) + b * (c + 33.33) + c * (a + 33.33);
        const double h = (a + b + 2 * d) * (c + d);
        n += (h - std::floor(h)) * wx[i] * wy[j] * wz[k];
      }
  return n;
}

void paint_volumes(std::uint8_t* frame, double* depth, const VolumeInstances& volumes, const V3& center, double zoom, double yaw, double pitch,
                   std::uint8_t* shades, int size, int levels) {
  const double mid = size / 2.0;
  const int last = size - 2;
  const double c = jsmath::cos(yaw), s = jsmath::sin(yaw), pc = jsmath::cos(pitch), ps = jsmath::sin(pitch);
  const double right[3] = {c, 0, s}, up[3] = {s * ps, pc, -c * ps}, forward[3] = {-s * pc, ps, c * pc};
  const std::uint8_t hot_tone = static_cast<std::uint8_t>(levels + 1), warm_tone = static_cast<std::uint8_t>(levels);
  const float* d = volumes.data.data();
  for (std::size_t n = 0; n < volumes.count; ++n) {
    const std::size_t o = n * kVolumeFloats;
    const double x = d[o], y = d[o + 1], z = d[o + 2], base_radius = d[o + 3], seed = d[o + 5], age = d[o + 6];
    const bool fire = d[o + 4] == static_cast<float>(VolumeKind::fire);
    const double r = base_radius * (fire ? 1 : 1 + age * .7), height = fire ? 1.9 : 1;
    const double rx = x - center[0], ry = y - center[1], rz = z - center[2];
    const double px = mid + (rx * c + rz * s) * zoom, py = mid - (ry * pc - (-rx * s + rz * c) * ps) * zoom, pz = ry * ps + (-rx * s + rz * c) * pc;
    const double extent = r * height * zoom;
    const std::array<double, 3> warp = curl_noise(seed, age * 3, seed * .3, age);
    const double ylo = js::max(1, std::floor(py - extent)), yhi = js::min(last, std::ceil(py + extent));
    const double xlo = js::max(1, std::floor(px - extent)), xhi = js::min(last, std::ceil(px + extent));
    if (!(ylo <= yhi && xlo <= xhi)) continue;
    const double rh = r * height, freq = fire ? 3.4 : 2.1, drift = age * (fire ? 4 : 1.4), light = d[o + 9];
    double fd[8];
    for (int step = 0; step < 8; ++step) fd[step] = r * height * (1 - step / 3.5);
    // A pixel whose ray misses the volume's ellipsoid draws nothing (every step has rad > 1: no density, cover 0, below every
    // Bayer threshold). rad along the ray is a quadratic in fd; when even its minimum over all fd is clearly past 1, the
    // pixel is skipped without its eight steps. (Only with sane numbers: otherwise every pixel is marched.)
    const double g0 = forward[0] / r, g1 = forward[1] / rh, g2 = forward[2] / r, qa = g0 * g0 + g1 * g1 + g2 * g2;
    const bool cull = qa > 1e-12 && std::isfinite(qa) && std::isfinite(light) && std::isfinite(age) && r > 0 && std::isfinite(r);
    for (int sy = static_cast<int>(ylo), sy1 = static_cast<int>(yhi); sy <= sy1; ++sy)
      for (int sx = static_cast<int>(xlo), sx1 = static_cast<int>(xhi); sx <= sx1; ++sx) {
        const double dx = (sx + .5 - px) / zoom, dy = -(sy + .5 - py) / zoom;
        const double q0b = right[0] * dx + up[0] * dy, q1b = right[1] * dx + up[1] * dy, q2b = right[2] * dx + up[2] * dy;
        if (cull) {
          const double c0 = q0b / r, c1 = q1b / rh, c2 = q2b / r, qc = c0 * c0 + c1 * c1 + c2 * c2, qb = c0 * g0 + c1 * g1 + c2 * g2;
          if (qc - qb * qb / qa > 1 + 1e-6 * (1 + qc)) continue;
        }
        double dens = 0, hot = 0, front = -kInf;
        for (int step = 0; step < 8; ++step) {
          const double q0 = q0b + forward[0] * fd[step], q1 = q1b + forward[1] * fd[step], q2 = q2b + forward[2] * fd[step];
          const double e0 = q0 / r, e1 = q1 / rh, e2 = q2 / r;
          const double rad = e0 * e0 + e1 * e1 + e2 * e2;
          if (rad > 1) continue;
          const double ax = q0 / r * freq + warp[0] * .6 + seed * 7.13, ay = q1 / r * freq + warp[1] * .6 - drift, az = q2 / r * freq + warp[2] * .6;
          const double field = volume_noise(ax, ay, az) * .65 + volume_noise(ax * 2.3, ay * 2.3, az * 2.3) * .35;
          const double shape = (1 - rad) * (fire ? js::max(.2, 1 - q1 / rh * .65) : 1), v = js::max(0, field - .24) * 3.1 * shape;
          if (v > .03) front = js::max(front, pz + fd[step]);
          dens += v;
          hot += v * (1 - rad);
        }
        const double cover = (fire ? js::min(1, dens * .95 * (1 - age * .4)) : js::min(1, dens * .55 * (1 - age * .8))) * light;
        const std::size_t at = static_cast<std::size_t>(sy) * static_cast<std::size_t>(size) + static_cast<std::size_t>(sx);
        if (cover < screen_at(ScreenId::bayer4, sx, sy) || front < depth[at]) continue;
        frame[at] = fire ? (hot / js::max(.01, dens) > .42 && age < .65 ? hot_tone : warm_tone) : 1;
        if (shades) shades[at] = fire ? 0 : cover > .8 ? 3 : cover > .45 ? 2 : 1;
        depth[at] = front;
      }
  }
}

// ---- raster: one view of one posed frame.

enum class Ramp : std::uint8_t { other, rain, ember, bubble };
inline Ramp ramp_of(const std::string& r) {
  if (r == "rain") return Ramp::rain;
  if (r == "ember") return Ramp::ember;
  if (r == "bubble") return Ramp::bubble;
  return Ramp::other;
}

struct RasterJob {
  const Program* program = nullptr;
  const PartMesh* mesh = nullptr;
  std::span<const ParticleView> particles;
  const VolumeInstances* volumes = nullptr;
  double phase = 0;  // materialLight's phase (frames)
  double yaw = 0, zoom = 0, pitch = 0;
  V3 center{};
  int size = 0;
  std::uint8_t* classes = nullptr;  // framing: measure coverage classes, no lighting
  const SpriteLook* look = nullptr;
  bool has_ground = false;
  double ground = 0;
};

void raster(const RasterJob& job, SpriteScratch::Buffers& buf, std::uint8_t* frame, std::uint8_t* shades) {
  const Program& program = *job.program;
  const PartMesh& mesh = *job.mesh;
  const SpriteLook& look = *job.look;
  const int size = job.size, last = size - 2;
  const std::size_t cells = static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
  const double zoom = job.zoom, mid = size / 2.0;
  const double c = jsmath::cos(job.yaw), s = jsmath::sin(job.yaw), pc = jsmath::cos(job.pitch), ps = jsmath::sin(job.pitch);
  const bool lit = job.classes == nullptr;
  const int levels = lit ? std::clamp(look.levels, 2, 254) : 2;
  std::uint8_t* classes = job.classes;

  std::memset(frame, 0, cells);
  std::memset(shades, 0, cells);
  buf.depth.assign(cells, -kInf);
  buf.win.assign(cells, -1);
  buf.bu.resize(cells);
  buf.bw.resize(cells);
  buf.nrm.resize(cells * 3);
  buf.part.assign(cells, -1);
  buf.slot.assign(cells, -1);
  double* depth = buf.depth.data();

  // Camera-space positions and normals (x right, y up, z toward the viewer), and the projected corners, once per vertex.
  const std::size_t nv = mesh.positions.size() / 3;
  buf.P.resize(nv * 3);
  buf.N.resize(nv * 3);
  buf.S.resize(nv * 3);
  const V3& center = job.center;
  for (std::size_t i = 0; i < nv; ++i) {
    const double x = mesh.positions[i * 3] - center[0], y = mesh.positions[i * 3 + 1] - center[1], z = mesh.positions[i * 3 + 2] - center[2];
    const double rx = x * c + z * s, rz = -x * s + z * c;
    buf.P[i * 3] = rx;
    buf.P[i * 3 + 1] = y * pc - rz * ps;
    buf.P[i * 3 + 2] = y * ps + rz * pc;
    buf.S[i * 3] = mid + rx * zoom;
    buf.S[i * 3 + 1] = mid - (y * pc - rz * ps) * zoom;
    buf.S[i * 3 + 2] = y * ps + rz * pc;
    if (lit && i * 3 + 2 < mesh.normals.size()) {
      const double nx = mesh.normals[i * 3], ny = mesh.normals[i * 3 + 1], nz = mesh.normals[i * 3 + 2], qx = nx * c + nz * s, qz = -nx * s + nz * c;
      buf.N[i * 3] = qx;
      buf.N[i * 3 + 1] = ny * pc - qz * ps;
      buf.N[i * 3 + 2] = ny * ps + qz * pc;
    }
  }
  const std::array<double, 3> L = norm3(look.light[0], look.light[1], look.light[2]);
  const std::array<double, 3> H = norm3(L[0], L[1], L[2] + 1);
  const ShadowMap sm = lit && look.shadows ? shadow_map(program, mesh, buf.P, L, zoom * 1.6, buf) : ShadowMap{};
  const double bias = 2.2 / zoom;

  // Pass 1: each pixel's nearest triangle (the first one on a tie), and where in it the pixel's centre falls.
  const std::vector<std::uint32_t>& ix = mesh.indices;
  const double* S = buf.S.data();
  std::int32_t* win = buf.win.data();
  double* bu = buf.bu.data();
  double* bw = buf.bw.data();
  for (std::size_t t = 0; t + 2 < ix.size(); t += 3) {
    const double* a = S + static_cast<std::size_t>(ix[t]) * 3;
    const double* b = S + static_cast<std::size_t>(ix[t + 1]) * 3;
    const double* d = S + static_cast<std::size_t>(ix[t + 2]) * 3;
    const double area = (b[1] - d[1]) * (a[0] - d[0]) + (d[0] - b[0]) * (a[1] - d[1]);
    if (std::fabs(area) < 1e-7) continue;
    const double xlo = js::max(0, std::floor(js::min(a[0], b[0], d[0]))), xhi = js::min(size - 1, std::ceil(js::max(a[0], b[0], d[0])));
    const double ylo = js::max(0, std::floor(js::min(a[1], b[1], d[1]))), yhi = js::min(size - 1, std::ceil(js::max(a[1], b[1], d[1])));
    if (!(xlo <= xhi && ylo <= yhi)) continue;
    const double e_ux = b[1] - d[1], e_uy = d[0] - b[0], e_wx = d[1] - a[1], e_wy = a[0] - d[0];
    const auto tri = static_cast<std::int32_t>(t / 3);
    const int su = slope_sign(e_ux, area), sw = slope_sign(e_wx, area), sk = su == -sw && su != 0 ? 2 : -(su != 0 ? su : sw);
    const bool wide = xhi - xlo + 1 > kNarrowFrom && sane(d[0], d[1], e_ux, e_uy, e_wx, e_wy);
    for (int y = static_cast<int>(ylo), y1 = static_cast<int>(yhi); y <= y1; ++y) {
      const double ry = y + .5 - d[1], uy = e_uy * ry, wy = e_wy * ry;
      const std::size_t row = static_cast<std::size_t>(y) * static_cast<std::size_t>(size);
      int x0 = static_cast<int>(xlo), x1 = static_cast<int>(xhi);
      if (wide) {
        auto U = [&](int x) { return (e_ux * (x + .5 - d[0]) + uy) / area; };
        auto W = [&](int x) { return (e_wx * (x + .5 - d[0]) + wy) / area; };
        if (!narrow(x0, x1, su, d[0] - .5 - uy / e_ux, [&](int x) { return !(U(x) < 0); })) continue;
        if (!narrow(x0, x1, sw, d[0] - .5 - wy / e_wx, [&](int x) { return !(W(x) < 0); })) continue;
        if (sk != 2 && !narrow(x0, x1, sk, d[0] - .5 + (area - uy - wy) / (e_ux + e_wx), [&](int x) { return !(1 - U(x) - W(x) < 0); })) continue;
      }
      for (int x = x0; x <= x1; ++x) {
        const double rx = x + .5 - d[0];
        const double u = (e_ux * rx + uy) / area;
        if (u < 0) continue;
        const double w = (e_wx * rx + wy) / area;
        if (w < 0) continue;
        const double k = 1 - u - w;
        if (k < 0) continue;
        const double z = u * a[2] + w * b[2] + k * d[2];
        const std::size_t at = row + static_cast<std::size_t>(x);
        if (z <= depth[at]) continue;
        depth[at] = z;
        win[at] = tri;
        bu[at] = u;
        bw[at] = w;
      }
    }
  }

  // Pass 2: shade each covered pixel with its triangle.
  const std::size_t nmat = program.materials ? program.materials->size() : 0;
  Surface surfaces[16];
  const std::size_t cached = std::min<std::size_t>(nmat, 15);
  for (std::size_t m = 0; m < cached; ++m) surfaces[m] = surface_of((*program.materials)[m], look, lit);
  surfaces[15] = surface_of(fallback_material(), look, lit);
  auto surface = [&](double slot) -> Surface {
    if (nmat > 0) {
      const double i = std::floor(slot / 3);
      if (i >= 0 && i < static_cast<double>(nmat)) return i < 15 ? surfaces[static_cast<std::size_t>(i)] : surface_of((*program.materials)[static_cast<std::size_t>(i)], look, lit);
    }
    return surfaces[15];
  };
  const float* attrs = mesh.attrs.data();
  const double* P = buf.P.data();
  const double* N = buf.N.data();
  float* nrm = buf.nrm.data();
  const bool has_parts = !mesh.parts.empty();
  for (std::size_t at = 0; at < cells; ++at) {
    if (win[at] < 0) continue;
    const std::size_t t = static_cast<std::size_t>(win[at]) * 3;
    const std::size_t i0 = ix[t], i1 = ix[t + 1], i2 = ix[t + 2];
    const int x = static_cast<int>(at % static_cast<std::size_t>(size)), y = static_cast<int>(at / static_cast<std::size_t>(size));
    const double u = bu[at], w = bw[at], k = 1 - u - w;
    const double slot = attrs[i0 * 4], tone = std::fmod(slot, 3);
    const Surface sf = surface(slot);
    if (classes) classes[at] = 1;
    nrm[at * 3] = 0;
    nrm[at * 3 + 1] = 0;
    nrm[at * 3 + 2] = sf.glowing ? -9.f : 0.f;
    buf.part[at] = has_parts ? i16(mesh.parts[i0]) : std::int16_t{-1};
    buf.slot[at] = i16(slot);
    // Without light (framing), dark and bright tones are flat; lit, they shade like everything else one band lower or higher.
    if (!lit && tone == 1) {
      frame[at] = 1;
      continue;
    }
    if (!lit && tone == 2) {
      frame[at] = 3;
      continue;
    }
    auto uv = [&](std::size_t offset) { return u * attrs[i0 * 4 + offset] + w * attrs[i1 * 4 + offset] + k * attrs[i2 * 4 + offset]; };
    double normal_light = 2;
    if (lit) {
      // Smooth shading: the normal is interpolated across the triangle, then lit by the key light.
      const auto n = norm3(u * N[i0 * 3] + w * N[i1 * 3] + k * N[i2 * 3], u * N[i0 * 3 + 1] + w * N[i1 * 3 + 1] + k * N[i2 * 3 + 1],
                           u * N[i0 * 3 + 2] + w * N[i1 * 3 + 2] + k * N[i2 * 3 + 2]);
      if (!sf.glowing) {
        nrm[at * 3] = static_cast<float>(n[0]);
        nrm[at * 3 + 1] = static_cast<float>(n[1]);
        nrm[at * 3 + 2] = static_cast<float>(n[2]);
      }
      double diffuse = js::max(0, (n[0] * L[0] + n[1] * L[1] + n[2] * L[2] + look.wrap) / (1 + look.wrap));
      double spec = sf.shiny != 0 ? jsmath::pow(js::max(0, n[0] * H[0] + n[1] * H[1] + n[2] * H[2]), 22) * sf.shiny : 0;
      if (sm.built && !sf.glowing) {
        const double px = u * P[i0 * 3] + w * P[i1 * 3] + k * P[i2 * 3], py = u * P[i0 * 3 + 1] + w * P[i1 * 3 + 1] + k * P[i2 * 3 + 1],
                     pz = u * P[i0 * 3 + 2] + w * P[i1 * 3 + 2] + k * P[i2 * 3 + 2];
        if (sm.at(px, py, pz) > bias) {
          diffuse *= .12;
          spec = 0;
        }
      }
      // Emissive matter lights itself, brightest where it faces the viewer: a glowing sphere reads round.
      if (sf.glowing) {
        nrm[at * 3] = static_cast<float>(n[0]);
        nrm[at * 3 + 1] = static_cast<float>(n[1]);
        nrm[at * 3 + 2] = static_cast<float>(n[2] - 20);
      }
      normal_light = sf.glowing ? 1.5 + 1.55 * jsmath::pow(js::max(0, n[2]), .75) : 1.12 + (look.ambient + (1 - look.ambient) * diffuse) * 1.9 + spec * .9;
    }
    const double grain = sf.grain != 0 ? (screen_at(ScreenId::stipple, x, y) - .5) * sf.grain : 0;
    const double light =
        js::max(1.0, js::min(3.2, material_light(*sf.material, uv(1), uv(2), normal_light, job.phase) + grain + (tone == 1 ? -.85 : tone == 2 ? .85 : 0)));
    frame[at] = band_of(light, sf.screen, x, y, levels);
  }

  // Internal contours (lit renders only), the cel drawing of one object made of several parts:
  //  - where two different parts meet, the part behind gets an ink border (unless the two truly continue one smooth surface of
  //    one material), so a disc and its flares, a roof and its walls, read as separate shapes;
  //  - where one surface passes in front of a farther one, the farther pixel becomes ink;
  //  - where neighbouring normals turn sharply inside one part (a box edge), the darker-facing pixel drops one band.
  // Glow is never creased (it has no faces) but is bordered against other parts.
  if (lit) {
    const double dj = look.edges.depth / zoom;
    buf.ink.assign(cells, 0);
    buf.dim.assign(cells, 0);
    std::uint8_t* ink = buf.ink.data();
    std::uint8_t* dim = buf.dim.data();
    const std::int16_t* part = buf.part.data();
    const std::int16_t* slot = buf.slot.data();
    auto normal = [&](std::size_t i, int k) {
      const double v = nrm[i * 3 + static_cast<std::size_t>(k)];
      return k == 2 && v < -10 ? v + 20 : v;
    };
    auto glow = [&](std::size_t i) { return nrm[i * 3 + 2] < -10; };
    for (int y = 0; y < size; ++y)
      for (int x = 0; x < size; ++x) {
        const std::size_t a = static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x);
        if (!frame[a] || part[a] < 0) continue;
        const std::size_t neighbours[2] = {x + 1 < size ? a + 1 : cells, y + 1 < size ? a + static_cast<std::size_t>(size) : cells};
        for (const std::size_t b : neighbours) {
          if (b == cells || !frame[b] || part[b] < 0) continue;
          const double dz = depth[a] - depth[b];
          const double dot = normal(a, 0) * normal(b, 0) + normal(a, 1) * normal(b, 1) + normal(a, 2) * normal(b, 2);
          const std::size_t back = dz < 0 ? a : dz > 0 ? b : part[a] > part[b] ? a : b;
          if (std::fabs(dz) > dj) {
            ink[back] = 1;
            continue;
          }
          if (part[a] != part[b]) {
            if (slot[a] != slot[b] || dot < .93 || std::fabs(dz) > dj * .25) ink[back] = 1;
            continue;
          }
          if (!glow(a) && !glow(b) && dot < look.edges.crease) {
            const double la = normal(a, 0) * L[0] + normal(a, 1) * L[1] + normal(a, 2) * L[2], lb = normal(b, 0) * L[0] + normal(b, 1) * L[1] + normal(b, 2) * L[2];
            dim[la < lb ? a : b] = 1;
          }
        }
      }
    for (std::size_t i = 0; i < cells; ++i) {
      if (ink[i])
        frame[i] = 1;
      else if (dim[i] && frame[i] > 1)
        frame[i] = static_cast<std::uint8_t>(frame[i] - 1);
    }
  }
  // The outline: every empty pixel beside a drawn one is ink.
  buf.fill.assign(frame, frame + cells);
  {
    const std::uint8_t* fill = buf.fill.data();
    const std::size_t w = static_cast<std::size_t>(size);
    for (int y = 1; y < size - 1; ++y)
      for (int x = 1; x < size - 1; ++x) {
        const std::size_t at = static_cast<std::size_t>(y) * w + static_cast<std::size_t>(x);
        if (!fill[at] && (fill[at - 1] || fill[at + 1] || fill[at - w] || fill[at + w])) frame[at] = 1;
      }
  }
  // Particles: fading ones dissolve through the particle screen instead of popping out.
  const ScreenId pscreen = look.screens.particles;
  const std::uint8_t bright = static_cast<std::uint8_t>(levels + 1), dull = static_cast<std::uint8_t>(levels);
  for (const ParticleView& p : job.particles) {
    if (p.light < .06 || p.size < .002) continue;
    const double x0 = p.p[0] - center[0], y0 = p.p[1] - center[1], z0 = p.p[2] - center[2];
    const double rx = x0 * c + z0 * s, rz = -x0 * s + z0 * c;
    const double px = mid + rx * zoom, py = mid - (y0 * pc - rz * ps) * zoom, pz = y0 * ps + rz * pc;
    const Ramp ramp = ramp_of(p.ramp);
    const double r = js::max(.65, p.size * zoom), hy = ramp == Ramp::rain ? js::max(1.3, r * 2) : r, fade = js::min(1, p.light / .4);
    // (The TypeScript walks floor(py - hy)..ceil(py + hy) and skips what is off the cell's inner rows and columns.)
    const double ylo = js::max(1, std::floor(py - hy)), yhi = js::min(last, std::ceil(py + hy));
    const double xlo = js::max(1, std::floor(px - r)), xhi = js::min(last, std::ceil(px + r));
    if (!(ylo <= yhi && xlo <= xhi)) continue;
    for (int y = static_cast<int>(ylo), y1 = static_cast<int>(yhi); y <= y1; ++y)
      for (int x = static_cast<int>(xlo), x1 = static_cast<int>(xhi); x <= x1; ++x) {
        const double dx = x - px, dy = y - py;
        if (ramp == Ramp::rain) {
          if (std::fabs(dx - dy * .16) > .65 || std::fabs(dy) > hy) continue;
        } else if (ramp == Ramp::ember) {
          if (std::fabs(dx) * .8 + std::fabs(dy) * 1.3 > r) continue;
        } else if (dx * dx + dy * dy > r * r) {
          continue;
        }
        const std::size_t at = static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x);
        if (pz < depth[at]) continue;
        if (ramp == Ramp::bubble && dx * dx + dy * dy < (r - .7) * (r - .7)) continue;
        if (!classes && fade < 1 && screen_at(pscreen, x, y) > fade) continue;
        frame[at] = p.light > .70 ? bright : dull;
        shades[at] = 0;
        depth[at] = pz;
        if (classes) classes[at] = 4;
      }
  }
  if (classes) buf.before.assign(frame, frame + cells);
  if (job.volumes) paint_volumes(frame, depth, *job.volumes, center, zoom, job.yaw, job.pitch, shades, size, levels);
  if (classes)
    for (std::size_t at = 0; at < cells; ++at)
      if (frame[at] != buf.before[at] || (shades[at] && !classes[at])) classes[at] = shades[at] ? 3 : 2;
  // Cast shadow: every empty pixel is a point on the ground plane; if the shadow map says something stands between it and the
  // light, it is in shade -- denser where the occluder is close (contact), hatched.
  if (sm.built && job.has_ground) {
    const ScreenId hatch = look.screens.shadow;
    const double g = job.ground - center[1], R = js::max(.05, sm.radius);
    for (int y = 1; y <= last; ++y)
      for (int x = 1; x <= last; ++x) {
        const std::size_t at = static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x);
        if (frame[at]) continue;
        const double X = (x + .5 - mid) / zoom, Y = (mid - (y + .5)) / zoom, rz = (g * pc - Y) / ps;
        if (std::fabs(rz) > R * 1.6) continue;
        const double Z = g * ps + rz * pc, gap = sm.at(X, Y, Z);
        if (gap <= bias || std::isnan(gap)) continue;
        const double strength = js::min(.95, .42 + .5 * jsmath::exp(-gap / (R * .3)));
        if (screen_at(hatch, x, y) < strength) {
          frame[at] = 1;
          shades[at] = 1;
        }
      }
  }
}

/** The base footprint (lowest quarter of the body over the whole clip) sets one stable shadow ellipse (contactShadow). */
SpriteFraming::Shadow contact_shadow(const CompiledObject& compiled, const std::array<double, 2>& pivot, double ground, double zoom, double pitch,
                                     double row, int size) {
  double top = -kInf, reach = 0, base = 0;
  for (const PartMesh& m : compiled.meshes)
    for (std::size_t i = 1; i < m.positions.size(); i += 3) top = js::max(top, m.positions[i]);
  const double cut = ground + (top - ground) * .25;
  for (const PartMesh& m : compiled.meshes)
    for (std::size_t i = 0; i + 2 < m.positions.size(); i += 3) {
      const double r = dhypot(m.positions[i] - pivot[0], m.positions[i + 2] - pivot[1]);
      reach = js::max(reach, r);
      if (m.positions[i + 1] <= cut) base = js::max(base, r);
    }
  const double foot = (base == 0 || std::isnan(base)) ? reach * .6 : base;
  const double rx = js::max(3, js::min(size / 2.0 - 2, foot * zoom * 1.05));
  return {size / 2.0, row + .6, rx, js::max(1.6, rx * jsmath::sin(pitch) * 1.1)};
}

void resize_view(SpriteView& out, int size) {
  out.size = size;
  const std::size_t cells = static_cast<std::size_t>(size) * static_cast<std::size_t>(size);
  out.pixels.resize(cells);
  out.shades.resize(cells);
}

}  // namespace

double material_light(const Material& m, double u, double v, double normal_light, double phase) {
  double l = normal_light;
  const double t = phase / kFrames;
  if (m.finish == Finish::metal) l = 1.25 + (l - 1.4) * 1.3 + js::max(0, 1 - std::fabs(u - .3) * 12) * .5;
  if (m.finish == Finish::glass)
    l = 1.6 + normal_light * .25 + js::max(0, 1 - std::fabs(std::fmod(u + v * .2 + .06 * jsmath::sin(t * kPi * 2), 1) - .38) * 16) * .9;
  if (m.finish == Finish::water) l += jsmath::sin((u * 2 + v * 3 - t) * kPi * 2) * .30;
  if (m.finish == Finish::glow) l = normal_light + .22 * jsmath::sin((v * 2 - t) * kPi * 2);
  if (m.pattern == SurfacePattern::grain) l -= jsmath::sin(v * 36 + jsmath::sin(u * 12) * 2) > .65 ? .35 : 0;
  if (m.pattern == SurfacePattern::vein) l -= std::fabs(std::fmod(u * 5 + v * 3, 1) - .5) < .08 ? .5 : 0;
  if (m.pattern == SurfacePattern::crack) l -= std::fabs(std::fmod(u * 3 + jsmath::sin(v * 12) * .2, 1) - .5) < .06 ? .65 : 0;
  return js::max(1.25, js::min(3, l));
}

SpriteMeasure measure_sprite(const Program& program, const CompiledObject& compiled, const SpriteCamera& camera, int views) {
  SpriteMeasure out;
  out.pitch = camera.pitch;
  double ground = kInf, x0 = kInf, x1 = -kInf, z0 = kInf, z1 = -kInf;
  for (const PartMesh& m : compiled.meshes)
    for (std::size_t i = 0; i + 2 < m.positions.size(); i += 3) {
      const double x = m.positions[i], y = m.positions[i + 1], z = m.positions[i + 2];
      if (y < ground) ground = y;
      if (x < x0) x0 = x;
      if (x > x1) x1 = x;
      if (z < z0) z0 = z;
      if (z > z1) z1 = z;
    }
  if (!std::isfinite(ground)) {
    ground = 0;
    x0 = x1 = z0 = z1 = 0;
  }
  out.ground = ground;
  out.pivot = {(x0 + x1) / 2, (z0 + z1) / 2};
  bool vapor = false;
  if (program.dynamics)
    for (const Dynamic& d : *program.dynamics) vapor = vapor || d.kind == DynamicKind::vapor;
  const int M = kCanvas;
  const double z = 40 / js::max(.05, compiled.radius);
  out.zoom = z;
  const V3 origin{out.pivot[0], ground, out.pivot[1]};
  SpriteFraming::Body body, all;
  SpriteScratch scratch;
  SpriteScratch::Buffers& buf = scratch.buffers();
  const std::size_t cells = static_cast<std::size_t>(M) * static_cast<std::size_t>(M);
  buf.classes.resize(cells);
  buf.frame.resize(cells);
  buf.shades.resize(cells);
  const int frames = static_cast<int>(std::min<std::size_t>(compiled.meshes.size(), kMotionFrames));
  for (int frame = 0; frame < frames; ++frame)
    for (int view = 0; view < views; ++view) {
      std::fill(buf.classes.begin(), buf.classes.end(), 0);
      RasterJob job;
      job.program = &program;
      job.mesh = &compiled.meshes[static_cast<std::size_t>(frame)];
      if (static_cast<std::size_t>(frame) < compiled.particles.size()) job.particles = compiled.particles[static_cast<std::size_t>(frame)];
      if (static_cast<std::size_t>(frame) < compiled.volumes.size()) job.volumes = &compiled.volumes[static_cast<std::size_t>(frame)];
      job.phase = frame;
      job.yaw = view * kPi * 2 / views;
      job.zoom = z;
      job.pitch = camera.pitch;
      job.center = origin;
      job.size = M;
      job.classes = buf.classes.data();
      job.look = &kSpriteLook;
      raster(job, buf, buf.frame.data(), buf.shades.data());
      for (int y = 0; y < M; ++y)
        for (int x = 0; x < M; ++x) {
          const std::size_t at = static_cast<std::size_t>(y) * static_cast<std::size_t>(M) + static_cast<std::size_t>(x);
          const std::uint8_t k = buf.classes[at];
          if (!k || !buf.frame[at]) continue;
          const double side = js::max(M / 2.0 - x, x + 1 - M / 2.0), up = M / 2.0 - y, down = y + 1 - M / 2.0;
          auto grow = [&](SpriteFraming::Body& e) {
            if (side > e.side) e.side = side;
            if (up > e.up) e.up = up;
            if (down > e.down) e.down = down;
          };
          if (k == 1 || k == 2 || (k == 3 && vapor)) grow(body);
          grow(all);
        }
    }
  out.body = body;
  out.all = all;
  return out;
}

SpriteFraming sprite_framing(const Program& program, const CompiledObject& compiled, const SpriteMeasure& measure, int size, const SpriteCamera& camera) {
  // Fit the body's whole vertical extent and stand its lowest pixel on the shared shelf line (row size - margin - 2), so a
  // shelf of specimens rests on one line; travelling effects keep the same anchor.
  const SpriteFraming::Body& body = measure.body;
  const SpriteFraming::Body& all = measure.all;
  const double lift = std::floor(program.displayLift.value_or(0) * size + .5);
  const double side = size / 2.0 - camera.margin - 1, tall = size - 2 * camera.margin - 2 - lift, base = size - camera.margin - 1;
  const double k_body = js::min(side / body.side, tall / (body.up + body.down)), k_all = js::min(side / all.side, tall / (body.down + all.up));
  const double k = js::min(k_body, js::max(k_all, k_body * (1 - camera.effects))) * program.displayScale.value_or(.93);
  const double zoom = measure.zoom * k, row = base - lift - body.down * k, pc = jsmath::cos(camera.pitch);
  SpriteFraming f;
  f.zoom = zoom;
  f.row = row;
  f.lift = lift;
  f.center = {measure.pivot[0], measure.ground + (row - size / 2.0) / (pc * zoom), measure.pivot[1]};
  f.shadow = contact_shadow(compiled, measure.pivot, measure.ground, zoom, camera.pitch, row + lift, size);
  f.body = body;
  f.size = size;
  f.camera = camera;
  return f;
}

SpriteFraming sprite_framing(const Program& program, const CompiledObject& compiled, int size, const SpriteCamera& camera, int views) {
  return sprite_framing(program, compiled, measure_sprite(program, compiled, camera, views), size, camera);
}

void raster_sprite(const Program& program, const SpritePose& pose, const SpriteFraming& framing, double yaw, const SpriteLook& look,
                   SpriteScratch& scratch, SpriteView& out) {
  const int size = framing.size;
  resize_view(out, size);
  if (size <= 0 || pose.mesh == nullptr) return;
  const double pitch = framing.camera.pitch;
  const double pc = jsmath::cos(pitch), ground = framing.center[1] - (framing.row + framing.lift - size / 2.0) / (pc * framing.zoom);
  RasterJob job;
  job.program = &program;
  job.mesh = pose.mesh;
  job.particles = pose.particles;
  job.volumes = pose.volumes;
  job.phase = pose.phase;
  job.yaw = yaw;
  job.zoom = framing.zoom;
  job.pitch = pitch;
  job.center = framing.center;
  job.size = size;
  job.look = &look;
  job.has_ground = look.shadows && look.cast;
  job.ground = ground;
  std::uint8_t* frame = out.pixels.data();
  std::uint8_t* shades = out.shades.data();
  raster(job, scratch.buffers(), frame, shades);
  // Without the shadow map, the old fixed contact ellipse grounds the turn.
  if (!look.shadows) {
    const SpriteFraming::Shadow& sh = framing.shadow;
    const double ylo = js::max(1, std::floor(sh.cy - sh.ry)), yhi = js::min(size - 2, std::ceil(sh.cy + sh.ry));
    const double xlo = js::max(1, std::floor(sh.cx - sh.rx)), xhi = js::min(size - 2, std::ceil(sh.cx + sh.rx));
    if (ylo <= yhi && xlo <= xhi)
      for (int y = static_cast<int>(ylo), y1 = static_cast<int>(yhi); y <= y1; ++y)
        for (int x = static_cast<int>(xlo), x1 = static_cast<int>(xhi); x <= x1; ++x) {
          const double ex = (x + .5 - sh.cx) / sh.rx, ey = (y + .5 - sh.cy) / sh.ry, q = ex * ex + ey * ey;
          const std::size_t at = static_cast<std::size_t>(y) * static_cast<std::size_t>(size) + static_cast<std::size_t>(x);
          if (q < 1 && !frame[at] && screen_at(ScreenId::bayer4, x, y) < .5 * jsmath::pow(1 - q, .8)) {
            frame[at] = 1;
            shades[at] = 1;
          }
        }
  }
}

void specimen_sprite(const Program& program, const CompiledObject& compiled, const SpriteFraming& framing, int phase, int view, int views,
                     const SpriteLook& look, SpriteScratch& scratch, SpriteView& out) {
  const int frame = ((phase % kMotionFrames) + kMotionFrames) % kMotionFrames;
  const auto f = static_cast<std::size_t>(frame);
  if (f >= compiled.meshes.size()) {
    resize_view(out, framing.size);
    std::fill(out.pixels.begin(), out.pixels.end(), 0);
    std::fill(out.shades.begin(), out.shades.end(), 0);
    return;
  }
  SpritePose pose;
  pose.mesh = &compiled.meshes[f];
  if (f < compiled.particles.size()) pose.particles = compiled.particles[f];
  if (f < compiled.volumes.size()) pose.volumes = &compiled.volumes[f];
  pose.phase = frame;
  raster_sprite(program, pose, framing, view * kPi * 2 / views, look, scratch, out);
}

SpriteView specimen_sprite(const Program& program, const CompiledObject& compiled, const SpriteFraming& framing, int phase, int view, int views,
                           const SpriteLook& look) {
  SpriteScratch scratch;
  SpriteView out;
  specimen_sprite(program, compiled, framing, phase, view, views, look, scratch, out);
  return out;
}

SpriteView specimen_sprite(const Program& program, std::string_view seed, int phase, int view, int views, int size, const SpriteCamera& camera,
                           const SpriteLook& look) {
  const CompiledObject compiled = compile_object(program, seed);
  const SpriteFraming framing = sprite_framing(program, compiled, size, camera);
  return specimen_sprite(program, compiled, framing, phase, view, views, look);
}

SpriteRig sprite_rig(const Program& program, std::string_view seed) {
  SpriteRig rig;
  rig.scale = object_scale(program, seed);
  LookMeshOptions options;
  options.around = 10;
  options.rings = 3;
  rig.rest = rest_parts(program, rig.scale, options);
  return rig;
}

void specimen_sprite_at(const Program& program, std::string_view seed, const SpriteRig& rig, const SpriteFraming& framing, double at, double yaw,
                        const SpriteLook& look, SpriteScratch& scratch, SpriteView& out) {
  at -= std::floor(at);
  const PosedFrame posed = frame_at(program, seed, rig.scale, rig.rest, at);
  const std::vector<ParticleView> particles = particles_at(program, seed, rig.scale, at);
  SpritePose pose;
  pose.mesh = &posed.mesh;
  pose.particles = particles;
  pose.volumes = &posed.volumes;
  pose.phase = at * kFrames;
  raster_sprite(program, pose, framing, yaw, look, scratch, out);
}

SpecimenAudit audit_specimen(const Program& program, std::string_view seed, int size, const SpriteCamera& camera, int views) {
  std::vector<double> areas;
  std::set<std::vector<std::uint8_t>> phases;
  std::vector<std::vector<std::uint8_t>> frames;
  int x0 = size, x1 = -1, y0 = size, y1 = -1;
  double moving = 0, outline = 0, body = 0;
  for (int view = 0; view < views; view += 1) {
    const SpriteView v = specimen_sprite(program, seed, 0, view, views, size, camera);
    double a = 0;
    for (std::size_t i = 0; i < v.pixels.size(); i += 1) if (v.pixels[i] != 0 && v.shades[i] == 0) a += 1;
    areas.push_back(a);
  }
  for (int phase = 0; phase < kMotionFrames; phase += 1) {
    const SpriteView v = specimen_sprite(program, seed, phase, 1, views, size, camera);
    frames.push_back(v.pixels);
    phases.insert(v.pixels);
    for (std::size_t i = 0; i < v.pixels.size(); i += 1) {
      if (v.pixels[i] != 0 && v.shades[i] == 0) {
        const int x = static_cast<int>(i) % size, y = static_cast<int>(i) / size;
        x0 = std::min(x0, x);
        x1 = std::max(x1, x);
        y0 = std::min(y0, y);
        y1 = std::max(y1, y);
        if (phase == 0) {
          body += 1;
          if (v.pixels[i] == 1) outline += 1;
        }
      }
      if (v.pixels[i] != frames[0][i]) moving += 1;
    }
  }
  const auto diff = [](const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b) {
    double n = 0;
    for (std::size_t i = 0; i < a.size(); i += 1) if (a[i] != b[i]) n += 1;
    return n;
  };
  double step = 0;
  for (std::size_t i = 0; i + 1 < frames.size(); i += 1) step = std::max(step, diff(frames[i], frames[i + 1]));
  const auto [least, most] = std::minmax_element(areas.begin(), areas.end());
  SpecimenAudit a;
  a.turn_ratio = *most != 0 ? *least / *most : 0;
  a.thinnest_view = static_cast<double>(least - areas.begin());
  a.fill_width = x1 >= x0 ? static_cast<double>(x1 - x0 + 1) / size : 0;
  a.fill_height = y1 >= y0 ? static_cast<double>(y1 - y0 + 1) / size : 0;
  a.unique_phases = static_cast<double>(phases.size());
  a.moving_pixels = moving / kMotionFrames;
  a.loop_closes = diff(frames.back(), frames.front()) <= step * 1.25 + 8;
  a.outline_share = body != 0 ? outline / body : 0;
  a.body_pixels = body;
  return a;
}

}  // namespace keel
