// The editor's Scene (EU): a play build held at tick 0 and drawn from an editor camera, with the same build and renderer as
// Play, so a world the game's code makes shows before anything plays. KEEL's [ExecuteAlways] / @tool. Lines on the link:
//   edit on | edit off          hold at tick 0, paused, take no player input, and draw from the editor camera; off goes back
//                               to the game's camera and plays from there
//   cam                         say the camera
//   cam orbit YAW PITCH         turn about the target, in degrees (pitch stops at +-89)
//   cam pan RIGHT UP            slide the target and eye across the view, in distances (1 is the distance to the target)
//   cam fly FORWARD RIGHT UP    move the target and eye along the view's axes, in the game's own units
//   cam zoom F                  the distance to the target times F
//   cam look EX EY EZ TX TY TZ  the eye and the target, in the game's units
//   cam frame ID                the target on the middle of the object's world box, the box around the triangles it
//                               draws (App::drawn_box), at the distance that makes it about half the view; with no
//                               triangles, its pos and a radius (its scale, else 1). Again on the same object, the same camera
//   objects                     every object (molten_view_link.hpp's keel_objects): the Hierarchy. Each value's origin is
//                               source, tunable or runtime; in a game with a level, what the level sets is level, generator,
//                               locked or burned (with the level file, kind and key, and the generator or `from` record)
//   sel ID | sel                outline the object, in the edit view, held or playing, or clear the selection: drawn alone
//                               (its draw lines only, keel_view_only, from the frame's own camera), so the ring is its
//                               own; half orange where something's in front; kept on it as it moves (OutlinePace)
// Each says one line back in the frame that shows it: `edit {...}`, `cam {...}`, `objects {...}`, `sel {...}`, or
// `Refused LINE: why`. Ids are the Scene's: `Kind#key` (a kind with a key, as a level thing is kind and key), `Kind@row`,
// and a state's own name (the graph's id for it). `? X Y` says the same id as "object".
// These move the editor's own camera. The game's cameras (M16: `cams`, `cam use|set|blend`, and the cameras `objects` adds)
// are editor_cameras.hpp's.
// No SDL here: the suite's stand-in host runs the same camera and outline.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <sstream>
#include <string>
#include <vector>

namespace keel_editor {

/** The editor camera: a target, and the eye at a distance from it, turned by yaw (about +y) and pitch. +y is up. */
struct SceneCamera {
  double target[3] = {0, 0, 0};
  double yaw = 0, pitch = 20, distance = 10, fov = 60;

  void eye(double out[3]) const {
    const double y = yaw * M_PI / 180, p = pitch * M_PI / 180;
    out[0] = target[0] + distance * std::cos(p) * std::sin(y);
    out[1] = target[1] + distance * std::sin(p);
    out[2] = target[2] + distance * std::cos(p) * std::cos(y);
  }
  /** The view's axes: forward (eye to target), right and up. */
  void axes(double f[3], double r[3], double u[3]) const {
    double e[3];
    eye(e);
    for (int i = 0; i < 3; i += 1) f[i] = target[i] - e[i];
    const double fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    for (int i = 0; i < 3; i += 1) f[i] = fl > 0 ? f[i] / fl : (i == 2 ? -1 : 0);
    // right = forward x up(0,1,0), up = right x forward
    r[0] = -f[2], r[1] = 0, r[2] = f[0];
    const double rl = std::sqrt(r[0] * r[0] + r[2] * r[2]);
    if (rl > 1e-9) r[0] /= rl, r[2] /= rl;
    else r[0] = 1, r[2] = 0;
    u[0] = r[1] * f[2] - r[2] * f[1], u[1] = r[2] * f[0] - r[0] * f[2], u[2] = r[0] * f[1] - r[1] * f[0];
  }
  /** Points the camera from `eye` at `at`. */
  void look(const double e[3], const double at[3]) {
    for (int i = 0; i < 3; i += 1) target[i] = at[i];
    const double dx = e[0] - at[0], dy = e[1] - at[1], dz = e[2] - at[2];
    distance = std::max(1e-6, std::sqrt(dx * dx + dy * dy + dz * dz));
    pitch = std::asin(std::clamp(dy / distance, -1.0, 1.0)) * 180 / M_PI;
    yaw = std::atan2(dx, dz) * 180 / M_PI;
  }
  std::string json() const {
    double e[3], f[3], r[3], u[3];
    eye(e);
    axes(f, r, u);
    std::ostringstream o;
    o.precision(9);
    const auto v = [&](const double* x) { o << "[" << x[0] + 0.0 << ", " << x[1] + 0.0 << ", " << x[2] + 0.0 << "]"; };
    o << "{\"eye\": ";
    v(e);
    o << ", \"target\": ";
    v(target);
    o << ", \"forward\": ";
    v(f);
    o << ", \"up\": ";
    v(u);
    o << ", \"yaw\": " << yaw << ", \"pitch\": " << pitch << ", \"distance\": " << distance << ", \"fov\": " << fov << "}";
    return o.str();
  }
};

/** Reads a JSON array of three numbers at the start of `text` (an object's pos), or false. */
inline bool three_of(const std::string& text, double out[3]) {
  std::string s = text;
  std::replace(s.begin(), s.end(), ',', ' ');
  if (s.empty() || s[0] != '[') return false;
  std::istringstream in(s.substr(1));
  return bool(in >> out[0] >> out[1] >> out[2]);
}

/** A `cam` line's verb and numbers: it moves the camera and gives "", or gives why it can't. `frame` is the host's. */
inline std::string move_camera(SceneCamera& c, const std::string& verb, const std::vector<double>& n) {
  const auto need = [&](size_t k) { return n.size() == k ? std::string() : verb + " takes " + std::to_string(k) + " numbers"; };
  if (verb == "orbit") {
    if (auto why = need(2); !why.empty()) return why;
    c.yaw = std::fmod(c.yaw + n[0], 360.0), c.pitch = std::clamp(c.pitch + n[1], -89.0, 89.0);
  } else if (verb == "pan" || verb == "fly") {
    if (auto why = need(verb == "pan" ? 2 : 3); !why.empty()) return why;
    double f[3], r[3], u[3];
    c.axes(f, r, u);
    const double a = verb == "pan" ? 0 : n[0], b = verb == "pan" ? n[0] * c.distance : n[1], d = verb == "pan" ? n[1] * c.distance : n[2];
    for (int i = 0; i < 3; i += 1) c.target[i] += f[i] * a + r[i] * b + u[i] * d;
  } else if (verb == "zoom") {
    if (auto why = need(1); !why.empty()) return why;
    if (!(n[0] > 0)) return "zoom takes a factor over 0";
    c.distance *= n[0];
  } else if (verb == "look") {
    if (auto why = need(6); !why.empty()) return why;
    const double e[3] = {n[0], n[1], n[2]}, t[3] = {n[3], n[4], n[5]};
    c.look(e, t);
  } else {
    return "cam takes orbit YAW PITCH, pan RIGHT UP, fly FORWARD RIGHT UP, zoom F, look EX EY EZ TX TY TZ or frame ID";
  }
  return "";
}

/** The view's right, up and forward, x's then y's then z's: the axes `cam frame` asks for the object's box along. */
inline void view_axes(const SceneCamera& c, double axes[9]) { c.axes(axes + 6, axes, axes + 3); }

/** Fits the camera to an object's box along the view's axes (view_axes), `lo` to `hi` (around the triangles it draws, or its
    pos and a radius): the target on the box's middle, the yaw and pitch kept, and the distance that makes the box's near
    side about half of a w x h view. Only the box, the turn, the fov and the view's shape decide it, never where the camera
    was, so framing the same object again leaves the camera exactly where it is. False, and the camera as it was, for a box
    of no size. */
inline bool fit_box(SceneCamera& c, const double lo[3], const double hi[3], int w, int h) {
  const double across = (hi[0] - lo[0]) / 2, upward = (hi[1] - lo[1]) / 2, along = (hi[2] - lo[2]) / 2;
  if (!(std::max(across, upward) > 1e-9) || !std::isfinite(across + upward + along)) return false;
  double axes[9];
  view_axes(c, axes);
  for (int i = 0; i < 3; i += 1) c.target[i] = 0;
  for (int k = 0; k < 3; k += 1) {
    for (int i = 0; i < 3; i += 1) c.target[i] += axes[k * 3 + i] * (lo[k] + hi[k]) / 2;
  }
  const double tall = std::tan(c.fov * M_PI / 360), wide = tall * (h > 0 ? double(w) / h : 1.0);
  c.distance = std::max(upward / (0.5 * tall), across / (0.5 * wide)) + along;
  return true;
}

/** Reads the object's `scale` from its JSON (a number, or three: the largest), for a radius when it draws nothing; else 1. */
inline double radius_of(const std::string& said) {
  const std::size_t at = said.find("\"scale\": ");
  if (at == std::string::npos) return 1;
  const std::string rest = said.substr(at + 9);
  double three[3], one = 0;
  if (three_of(rest, three)) one = std::max({std::fabs(three[0]), std::fabs(three[1]), std::fabs(three[2])});
  else if (std::istringstream in(rest); !(in >> one)) one = 0;
  return one > 0 && std::isfinite(one) ? one : 1;
}

/** What one object draws, from four pictures of the same frame and camera: `alone` (only its draw lines, keel_view_only) and
    `bare` (no line at all) give its own pixels, nothing else's: not the HUD its show lines put up, nor anything another
    line draws. `full` and `without` (its row hidden) say which of those are seen in the scene: 2 for a pixel of it that
    shows, 1 for one something else is in front of. Its bounding box, or false when it draws nothing here. */
inline bool mask_alone(const std::vector<std::uint8_t>& full, const std::vector<std::uint8_t>& without, const std::vector<std::uint8_t>& alone, const std::vector<std::uint8_t>& bare, int w, int h,
                       std::vector<std::uint8_t>& mask, int box[4]) {
  mask.assign(std::size_t(w) * std::size_t(h), 0);
  box[0] = w, box[1] = h, box[2] = -1, box[3] = -1;
  const std::size_t n = std::size_t(w) * std::size_t(h) * 4;
  // Quick (OutlinePace::quick): no `full` and `without`, so every pixel of it counts as one that shows.
  const bool quick = full.empty() && without.empty();
  if ((!quick && (full.size() != n || without.size() != n)) || alone.size() != n || bare.size() != n) return false;
  const auto differ = [](const std::vector<std::uint8_t>& a, const std::vector<std::uint8_t>& b, std::size_t i) { return a[i] != b[i] || a[i + 1] != b[i + 1] || a[i + 2] != b[i + 2]; };
  for (int y = 0; y < h; y += 1) {
    for (int x = 0; x < w; x += 1) {
      const std::size_t p = std::size_t(y) * std::size_t(w) + std::size_t(x);
      if (!differ(alone, bare, p * 4)) continue;
      mask[p] = quick || differ(full, without, p * 4) ? 2 : 1;
      box[0] = std::min(box[0], x), box[1] = std::min(box[1], y), box[2] = std::max(box[2], x), box[3] = std::max(box[3], y);
    }
  }
  return box[2] >= 0;
}

/** When the selection's outline is drawn again. Drawing it whole takes three more draws of the frame (`without`, `alone` and
    `bare`, mask_alone's), so it's kept, keyed on what the picture shows: the camera the frame is drawn from, the selection,
    the tick, the view and the game where it stands. `ident` is the selection and the view's size and colours, which the
    ring's pixels belong to. Each frame `due` says what to draw:
    - `whole` for a new ident (a `sel`, a resize, a class), so a `sel` reply says at once what's outlined and what's behind,
      and once the key has stayed put for 100 ms;
    - `quick` while the key moves (an orbit, a game playing, a chase camera): `alone` and `bare` only, no `behind`, at most
      once every 250 ms, the last ring painted on the frames between. The desktop host draws alone and bare on successive
      frames from the same camera when the app can hold it, else together. A moving selection keeps a ring that way for two more
      draws every fifteen frames at 60 a second, where a whole ring every frame is three more a frame (each draw of the
      space game with its readback costs about a frame of its own: at 100 ms the orbit's mean went up by 4 ms, a frame in
      five over 16 ms);
    - `trace` instead of quick, every frame the key moves, when the app can say where the object's triangles land
      (App::drawn_screen, `traced`): no draw at all, so the ring is on the object every frame. A traced whole is the
      triangles and one draw, `without`, for what shows and what's behind (mark_covered), not three;
    - `keep` otherwise: paint the ring as it is.
    `now` is milliseconds on any clock that only goes forward (the stand-in host's is its frames'). */
struct OutlinePace {
  enum Draw { keep, trace, quick, whole };
  static constexpr double settle_ms = 100, moving_ms = 250;
  std::string key, seen, ident;  // The key the ring was drawn at, the key last seen, the ident it was drawn for.
  double seen_at = 0, drawn_at = 0;
  bool was_whole = false, has = false;
  Draw due(const std::string& now_key, const std::string& now_ident, double now, bool traced = false) {
    if (now_key.empty()) {
      key.clear(), seen.clear(), ident.clear(), has = false;
      return keep;
    }
    if (now_key != seen) seen = now_key, seen_at = now;
    if (now_ident != ident) return whole;
    if (now_key == key && was_whole) return keep;
    if (now - seen_at >= settle_ms) return whole;
    if (now_key == key) return keep;
    if (traced) return trace;
    return now - drawn_at >= moving_ms ? quick : keep;
  }
  /** After a `due` draw: what it was drawn at, and whether the object drew anything (a ring to paint). */
  void drawn(Draw how, const std::string& at_key, const std::string& at_ident, double now, bool ring) {
    key = at_key, ident = at_ident, drawn_at = now, was_whole = how == whole, has = ring;
  }
  /** A ring for this ident is drawn: paint it, and a `sel` waiting on it can be said. */
  bool ready(const std::string& now_ident) const { return !now_ident.empty() && now_ident == ident; }
};

/** A quick outline is held until the next frame, unless its selection, scene or view changed. */
struct OutlineWork {
  std::string key, ident, scene;
  std::vector<std::uint8_t> alone;
  double at = 0;
  bool pending() const { return !key.empty(); }
  void cancel() { key.clear(), alone.clear(); }
  bool valid(const std::string& now_key, const std::string& now_scene) {
    if (pending() && (now_key.empty() || scene != now_scene)) cancel();
    return pending();
  }
  void begin(const std::string& k, const std::string& i, const std::string& s, double now) {
    key = k, ident = i, scene = s, at = now;
  }
};

/** The selection's outline: each pixel within two of the mask that isn't in it, `full` next to a part of it that shows,
    `half` next only to parts something covers. Only the box (mask_alone's) and two around it are looked at. */
struct Ring {
  std::vector<std::uint32_t> full, half;  // Pixel indexes, row by row from the top.
};
inline Ring ring_of(const std::vector<std::uint8_t>& mask, int w, int h, const int box[4]) {
  // Each pixel's nearest (in the 5 x 5 square round it) is the most of the mask there: the most along its row first, then
  // the most of those up and down its column, each a straight run of bytes the compiler does sixteen at a time. Nothing
  // outside the box is in the mask, so a row's ends and the rows past the box count as 0. A ring round half the view is
  // found again every frame a selection moves for a few tenths of a millisecond.
  Ring ring;
  const int x0 = std::max(0, box[0] - 2), x1 = std::min(w - 1, box[2] + 2), y0 = std::max(0, box[1] - 2), y1 = std::min(h - 1, box[3] + 2);
  if (x1 < x0 || y1 < y0) return ring;
  const std::size_t bw = std::size_t(x1 - x0 + 1), bh = std::size_t(y1 - y0 + 1);
  static thread_local std::vector<std::uint8_t> across_, padded_, near_;
  across_.resize(bw * bh), padded_.assign(bw + 4, 0), near_.resize(bw);
  // Plain pointers, each its own: a byte written through one could otherwise be any vector's insides, and nothing would
  // be done sixteen at a time.
  std::uint8_t* __restrict across = across_.data();
  std::uint8_t* __restrict padded = padded_.data();
  std::uint8_t* __restrict near = near_.data();
  const std::uint8_t* const all = mask.data();
  for (std::size_t r = 0; r < bh; r += 1) {
    std::memcpy(padded + 2, all + (std::size_t(y0) + r) * std::size_t(w) + std::size_t(x0), bw);
    std::uint8_t* __restrict out = across + r * bw;
    for (std::size_t i = 0; i < bw; i += 1) out[i] = std::max(std::max(std::max(padded[i], padded[i + 1]), std::max(padded[i + 2], padded[i + 3])), padded[i + 4]);
  }
  for (std::size_t r = 0; r < bh; r += 1) {
    const std::size_t from = r < 2 ? 0 : r - 2, to = std::min(bh - 1, r + 2);
    std::memcpy(near, across + from * bw, bw);
    for (std::size_t k = from + 1; k <= to; k += 1) {
      const std::uint8_t* __restrict more = across + k * bw;
      for (std::size_t i = 0; i < bw; i += 1) near[i] = std::max(near[i], more[i]);
    }
    const std::size_t at = (std::size_t(y0) + r) * std::size_t(w) + std::size_t(x0);
    const std::uint8_t* __restrict row = all + at;
    for (std::size_t i = 0; i < bw; i += 1) near[i] = row[i] != 0 ? 0 : near[i];  // On the ring: near it, not in it.
    for (std::size_t i = 0; i < bw; i += 8) {
      std::uint64_t eight = 0;
      std::memcpy(&eight, near + i, std::min<std::size_t>(8, bw - i));
      if (eight == 0) continue;  // Most of a row is inside or far off: eight at a look.
      for (std::size_t j = i; j < std::min(bw, i + 8); j += 1)
        if (near[j] != 0) (near[j] == 2 ? ring.full : ring.half).push_back(std::uint32_t(at + j));
    }
  }
  return ring;
}
/** The mask (as mask_alone's, 2 for each pixel) of triangles in picture pixels, top row 0: x, y a vertex, three a triangle,
    as App::drawn_screen gives them. A pixel is in when its middle is in a triangle (or on its edge). False when none is.
    With `was`, the box this mask was last made in (by this, or mark_covered after it), only that is cleared, not the
    whole picture; it's then this one's box. */
inline bool mask_triangles(const std::vector<float>& xy, int w, int h, std::vector<std::uint8_t>& mask, int box[4], int* was = nullptr) {
  if (was == nullptr || mask.size() != std::size_t(w) * std::size_t(h)) mask.assign(std::size_t(w) * std::size_t(h), 0);
  else if (was[2] >= was[0] && was[3] >= was[1])
    for (int y = std::max(0, was[1]); y <= std::min(h - 1, was[3]); y += 1) {
      const int from = std::max(0, was[0]), to = std::min(w - 1, was[2]);
      if (from <= to) std::memset(&mask[std::size_t(y) * std::size_t(w) + std::size_t(from)], 0, std::size_t(to - from + 1));
    }
  // Locals, not `box` or the vector: a byte written into the mask could be either, so they'd be read again each one.
  int x_lo = w, y_lo = h, x_hi = -1, y_hi = -1;
  std::uint8_t* const data = mask.data();
  const float* const v = xy.data();
  for (std::size_t t = 0; t + 5 < xy.size(); t += 6) {
    double ax = v[t], ay = v[t + 1], bx = v[t + 2], by = v[t + 3], cx = v[t + 4], cy = v[t + 5];
    const double area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    if (!(std::fabs(area) > 1e-12)) continue;  // On edge, or not a number.
    if (area < 0) std::swap(bx, cx), std::swap(by, cy);
    const int lx = std::max(0, int(std::floor(std::min({ax, bx, cx}) - 0.5))), hx = std::min(w - 1, int(std::ceil(std::max({ax, bx, cx}) - 0.5)));
    const int ly = std::max(0, int(std::floor(std::min({ay, by, cy}) - 0.5))), hy = std::min(h - 1, int(std::ceil(std::max({ay, by, cy}) - 0.5)));
    if (lx > hx || ly > hy) continue;
    // Each edge p to q keeps the middles where (qx - px) * (y - py) - (qy - py) * (x - px) >= 0: a bound on x for the row,
    // x <= or >= px + (y - py) * (qx - px) / (qy - py) as qy - py is more or less than 0 (a level edge keeps a row whole
    // or none of it). The three bounds leave one run of the row, filled at once. The slopes are worked out once a triangle.
    const double px[3] = {ax, bx, cx}, py[3] = {ay, by, cy};
    double slope[3];
    int kind[3];  // 1 an upper bound, -1 a lower one, 0 level.
    for (int k = 0; k < 3; k += 1) {
      const double dx = px[(k + 1) % 3] - px[k], dy = py[(k + 1) % 3] - py[k];
      kind[k] = dy > 0 ? 1 : dy < 0 ? -1 : 0;
      slope[k] = kind[k] != 0 ? dx / dy : dx;
    }
    for (int y = ly; y <= hy; y += 1) {
      const double my = y + 0.5;
      double lo = lx + 0.5, hi = hx + 0.5;
      bool none = false;
      for (int k = 0; k < 3; k += 1) {
        if (kind[k] == 0) { none = none || slope[k] * (my - py[k]) < 0; continue; }
        const double at = px[k] + (my - py[k]) * slope[k];
        if (kind[k] > 0) hi = std::min(hi, at);
        else lo = std::max(lo, at);
      }
      if (none) continue;
      const int from = std::max(lx, int(std::ceil(lo - 0.5))), to = std::min(hx, int(std::floor(hi - 0.5)));
      if (from > to) continue;
      std::memset(data + std::size_t(y) * std::size_t(w) + std::size_t(from), 2, std::size_t(to - from + 1));
      x_lo = std::min(x_lo, from), x_hi = std::max(x_hi, to), y_lo = std::min(y_lo, y), y_hi = std::max(y_hi, y);
    }
  }
  box[0] = x_lo, box[1] = y_lo, box[2] = x_hi, box[3] = y_hi;
  if (was != nullptr) std::copy(box, box + 4, was);
  return box[2] >= 0;
}
/** A traced mask's pixels the frame shows the object at (2) and those something covers (1): the same pixel in the frame
    without the object's row (`without`) is one it doesn't show. Only the box is looked at. */
inline bool mark_covered(const std::vector<std::uint8_t>& full, const std::vector<std::uint8_t>& without, int w, int h, std::vector<std::uint8_t>& mask, const int box[4]) {
  const std::size_t n = std::size_t(w) * std::size_t(h) * 4;
  if (full.size() != n || without.size() != n || box[2] < 0) return false;
  for (int y = box[1]; y <= box[3]; y += 1) {
    for (int x = box[0]; x <= box[2]; x += 1) {
      const std::size_t p = std::size_t(y) * std::size_t(w) + std::size_t(x), i = p * 4;
      if (mask[p] != 0 && full[i] == without[i] && full[i + 1] == without[i + 1] && full[i + 2] == without[i + 2]) mask[p] = 1;
    }
  }
  return true;
}
/** Paints a ring in the editor's orange, its half pixels half orange. Gives how many it painted full, `faint` the half. */
inline int paint_ring(std::vector<std::uint8_t>& rgba, const Ring& ring, int* faint = nullptr) {
  for (const std::uint32_t i : ring.full) {
    std::uint8_t* p = &rgba[std::size_t(i) * 4];
    p[0] = 0xff, p[1] = 0x9a, p[2] = 0x1f;
  }
  for (const std::uint32_t i : ring.half) {
    std::uint8_t* p = &rgba[std::size_t(i) * 4];
    p[0] = std::uint8_t((p[0] + 0xff) / 2), p[1] = std::uint8_t((p[1] + 0x9a) / 2), p[2] = std::uint8_t((p[2] + 0x1f) / 2);
  }
  if (faint != nullptr) *faint = int(ring.half.size());
  return int(ring.full.size());
}

}  // namespace keel_editor
