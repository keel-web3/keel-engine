// packages/worldgen/src/dungeon.ts.
#include <algorithm>
#include <cmath>
#include <limits>
#include <mutex>
#include <stdexcept>

#include "keel/colour.hpp"
#include "keel/dmath.hpp"
#include "keel/js_math.hpp"
#include "keel/worldgen_dungeon.hpp"
#include "worldgen_private.hpp"

namespace keel::worldgen {

using detail::at;
using terrain::kBlocked;
using terrain::kWaterNone;

namespace {

constexpr double kInf = std::numeric_limits<double>::infinity();
bool is_open(int c) { return c != kWall && c != kPit; }
bool walks(int c) { return c != kWall && c != kPit && c != kWaterCell; }
int whole(double v) { return static_cast<int>(v); }

using Cells = std::vector<std::uint8_t>;
struct Base {
  Cells cells;
  std::vector<Room> rooms;
};
struct Stitched : Base {
  std::vector<DungeonProp> props;
  std::vector<std::array<int, 3>> lights;
  std::map<char, Cellat> marks;
};

void carve_rect(Cells& c, int w, const Room& room) {
  for (int j = room.y; j < room.y + room.h; ++j)
    for (int i = room.x; i < room.x + room.w; ++i) c[at(j * w + i)] = kFloor;
}
void carve_l(Cells& c, int w, Cellat a, Cellat b, Rng& R) {
  const auto [ax, ay] = a;
  const auto [bx, by] = b;
  const bool horiz_first = R.chance(0.5);
  const auto put = [&c, w](int i, int j) {
    if (c[at(j * w + i)] == kWall) c[at(j * w + i)] = kCorridor;
  };
  if (horiz_first) {
    for (int i = std::min(ax, bx); i <= std::max(ax, bx); ++i) put(i, ay);
    for (int j = std::min(ay, by); j <= std::max(ay, by); ++j) put(bx, j);
  } else {
    for (int j = std::min(ay, by); j <= std::max(ay, by); ++j) put(ax, j);
    for (int i = std::min(ax, bx); i <= std::max(ax, bx); ++i) put(i, by);
  }
}

Cellat centre(const Room& r) { return {r.x + (r.w >> 1), r.y + (r.h >> 1)}; }

struct BspNode {
  int x, y, w, h;
  std::unique_ptr<BspNode> a, b;
  int room = -1;
};
struct Bsp {
  int w, d;
  double min;
  Rng& R;
  Cells cells;
  std::vector<Room> rooms;

  void split(BspNode& n, int depth) {
    const bool can_h = n.h >= min * 2, can_v = n.w >= min * 2;
    if ((!can_h && !can_v) || depth > 7) {
      const double rw = R.int_(std::max(4, whole(std::floor(n.w * 0.45))), std::max(4, n.w - 2));
      const double rh = R.int_(std::max(4, whole(std::floor(n.h * 0.45))), std::max(4, n.h - 2));
      const double rx = n.x + R.int_(1, js::max(1, n.w - rw - 1));
      const double ry = n.y + R.int_(1, js::max(1, n.h - rh - 1));
      Room room;
      room.id = static_cast<int>(rooms.size());
      room.x = whole(rx);
      room.y = whole(ry);
      room.w = whole(js::min(rw, n.x + n.w - 1 - rx));
      room.h = whole(js::min(rh, n.y + n.h - 1 - ry));
      room.kind = "room";
      if (room.w >= 3 && room.h >= 3) {
        carve_rect(cells, w, room);
        n.room = room.id;
        rooms.push_back(std::move(room));
      }
      return;
    }
    const bool vertical = can_v && (!can_h || n.w > n.h * 1.2 || (n.w * 1.2 >= n.h && R.chance(0.5)));
    n.a = std::make_unique<BspNode>();
    n.b = std::make_unique<BspNode>();
    if (vertical) {
      const int cut = whole(R.int_(min, n.w - min));
      *n.a = BspNode{n.x, n.y, cut, n.h, nullptr, nullptr, -1};
      *n.b = BspNode{n.x + cut, n.y, n.w - cut, n.h, nullptr, nullptr, -1};
    } else {
      const int cut = whole(R.int_(min, n.h - min));
      *n.a = BspNode{n.x, n.y, n.w, cut, nullptr, nullptr, -1};
      *n.b = BspNode{n.x, n.y + cut, n.w, n.h - cut, nullptr, nullptr, -1};
    }
    split(*n.a, depth + 1);
    split(*n.b, depth + 1);
  }
  void rooms_of(const BspNode& n, std::vector<int>& out) const {
    if (n.room >= 0) {
      out.push_back(n.room);
      return;
    }
    if (n.a) rooms_of(*n.a, out);
    if (n.b) rooms_of(*n.b, out);
  }
  void join(const BspNode& n) {
    if (!n.a || !n.b) return;
    join(*n.a);
    join(*n.b);
    std::vector<int> A, B;
    rooms_of(*n.a, A);
    rooms_of(*n.b, B);
    if (A.empty() || B.empty()) return;
    int best_a = A[0], best_b = B[0];
    double bd = kInf;
    for (const int a : A)
      for (const int b : B) {
        const Cellat p = centre(rooms[at(a)]), q = centre(rooms[at(b)]);
        const int dd = std::abs(p[0] - q[0]) + std::abs(p[1] - q[1]);
        if (dd < bd) {
          bd = dd;
          best_a = a;
          best_b = b;
        }
      }
    carve_l(cells, w, centre(rooms[at(best_a)]), centre(rooms[at(best_b)]), R);
  }
};

Base bsp(int w, int d, Rng& R, const DungeonParams& P) {
  Bsp b{w, d, P.min_leaf.value_or(9), R, Cells(at(w * d)), {}};
  BspNode root{1, 1, w - 2, d - 2, nullptr, nullptr, -1};
  b.split(root, 0);
  b.join(root);
  const double extra = js_round(static_cast<double>(b.rooms.size()) * P.loops.value_or(0.25));
  for (double n = 0; n < extra && b.rooms.size() > 2; n += 1) {
    const int a = static_cast<int>(R.pick_index(b.rooms.size()));
    const Room& ra = b.rooms[at(a)];
    std::vector<int> near;
    for (const Room& r : b.rooms)
      if (r.id != a) near.push_back(r.id);
    std::stable_sort(near.begin(), near.end(), [&](int p, int q) {
      const Room& rp = b.rooms[at(p)];
      const Room& rq = b.rooms[at(q)];
      return dhypot(rp.x - ra.x, rp.y - ra.y) - dhypot(rq.x - ra.x, rq.y - ra.y) < 0;
    });
    const int pick = near[static_cast<std::size_t>(R.int_(0, 1))];
    carve_l(b.cells, w, centre(ra), centre(b.rooms[at(pick)]), R);
  }
  return {std::move(b.cells), std::move(b.rooms)};
}

Base cave(int w, int d, const DungeonParams& P, int s) {
  Cells cur(at(w * d)), next(at(w * d));
  const double fill = P.fill.value_or(0.45);
  for (int j = 0; j < d; ++j)
    for (int i = 0; i < w; ++i) {
      const bool edge = i == 0 || j == 0 || i == w - 1 || j == d - 1;
      cur[at(j * w + i)] = !edge && hash2(i, j, s) > fill + (vnoise2(i * 0.08, j * 0.08, wrap(s, 1)) - 0.5) * 0.18 ? 1 : 0;
    }
  const double steps = P.steps.value_or(5);
  for (int step = 0; step < steps; ++step) {
    for (int j = 0; j < d; ++j)
      for (int i = 0; i < w; ++i) {
        const int k = j * w + i;
        if (i == 0 || j == 0 || i == w - 1 || j == d - 1) {
          next[at(k)] = 0;
          continue;
        }
        int walls = 0;
        for (int dj = -1; dj <= 1; ++dj)
          for (int di = -1; di <= 1; ++di)
            if ((di || dj) && !cur[at((j + dj) * w + i + di)]) walls += 1;
        next[at(k)] = cur[at(k)] ? (walls >= 5 ? 0 : 1) : (walls >= 4 ? 0 : 1);
      }
    cur.swap(next);
  }
  Cells cells(at(w * d));
  for (int k = 0; k < w * d; ++k) cells[at(k)] = cur[at(k)] ? kFloor : kWall;
  for (int j = 1; j < d - 1; ++j)
    for (int i = 1; i < w - 1; ++i) {
      const int k = j * w + i;
      if (cells[at(k)] != kFloor) continue;
      if (vnoise2(i * 0.12, j * 0.12, wrap(s, 5)) < 0.16) cells[at(k)] = kWaterCell;
    }
  return {std::move(cells), {}};
}

Base drunkard(int w, int d, Rng& R, const DungeonParams& P) {
  Cells cells(at(w * d));
  const double goal = std::floor((w - 2) * (d - 2) * P.coverage.value_or(0.36));
  double open = 0;
  std::vector<std::array<int, 3>> walkers{{w >> 1, d >> 1, whole(R.int_(0, 3))}};
  static constexpr std::array<int, 4> DX{0, 1, 0, -1}, DY{1, 0, -1, 0};
  int guard = 0;
  while (open < goal && guard++ < w * d * 40) {
    for (auto& wk : walkers) {
      const int k = wk[1] * w + wk[0];
      if (cells[at(k)] == kWall) {
        cells[at(k)] = kFloor;
        open += 1;
      }
      if (R.chance(0.08)) {
        static constexpr std::array<std::array<int, 2>, 3> blot{{{1, 0}, {0, 1}, {1, 1}}};
        for (const auto& [a, b] : blot) {
          const int q = (wk[1] + b) * w + wk[0] + a;
          if (wk[0] + a < w - 1 && wk[1] + b < d - 1 && cells[at(q)] == kWall) {
            cells[at(q)] = kFloor;
            open += 1;
          }
        }
      }
      if (R.chance(0.35)) wk[2] = whole(R.int_(0, 3));
      const int nx = wk[0] + DX[at(wk[2])], ny = wk[1] + DY[at(wk[2])];
      if (nx > 1 && ny > 1 && nx < w - 2 && ny < d - 2) {
        wk[0] = nx;
        wk[1] = ny;
      } else {
        wk[2] = (wk[2] + 2) & 3;
      }
    }
    if (walkers.size() < 5 && R.chance(0.02)) {
      const std::array<int, 3> src = R.pick(walkers);
      walkers.push_back({src[0], src[1], whole(R.int_(0, 3))});
    }
  }
  return {std::move(cells), {}};
}

struct Anchor {
  int room, x, y, dir;
  bool used;
};

struct Stitcher {
  int w, d;
  Rng& R;
  const std::vector<RoomTemplate>& templates;
  Stitched out;
  Cells used;
  std::vector<Anchor> anchors;
  static constexpr std::array<int, 4> DX{0, 1, 0, -1}, DY{1, 0, -1, 0};

  static int width(const RoomTemplate& t) { return static_cast<int>(t.rows[0].size()); }
  static int height(const RoomTemplate& t) { return static_cast<int>(t.rows.size()); }
  static int dir_of(const RoomTemplate& t, int x, int y) { return y == height(t) - 1 ? 0 : x == width(t) - 1 ? 1 : y == 0 ? 2 : 3; }
  bool fits(const RoomTemplate& t, int ox, int oy) const {
    const int tw = width(t), th = height(t);
    if (ox < 1 || oy < 1 || ox + tw > w - 1 || oy + th > d - 1) return false;
    for (int y = -1; y <= th; ++y)
      for (int x = -1; x <= tw; ++x)
        if (used[at((oy + y) * w + ox + x)]) return false;
    return true;
  }
  int place(const RoomTemplate& t, int ox, int oy, const std::string& kind, const std::optional<Cellat>& entry) {
    const int tw = width(t), th = height(t), id = static_cast<int>(out.rooms.size());
    out.rooms.push_back({id, ox, oy, tw, th, kind, t.id});
    for (int y = 0; y < th; ++y)
      for (int x = 0; x < tw; ++x) {
        const char ch = t.rows[at(y)][at(x)];
        const int k = (oy + y) * w + ox + x;
        used[at(k)] = 1;
        if (ch == '#' || ch == 'P') continue;
        if (ch == 'D') {
          if (entry && (*entry)[0] == x && (*entry)[1] == y) {
            out.cells[at(k)] = kDoor;
            continue;
          }
          anchors.push_back({id, ox + x, oy + y, dir_of(t, x, y), false});
          continue;
        }
        out.cells[at(k)] = ch == '~' ? kWaterCell : ch == 'o' ? kPit : kFloor;
        if (ch == 'T') out.lights.push_back({ox + x, oy + y, 6});
        if (ch == 'C') out.props.push_back({ox + x, oy + y, "chest"});
        if (ch == 'r') out.props.push_back({ox + x, oy + y, "rubble"});
        const std::string_view furniture = template_prop(ch);
        if (!furniture.empty()) out.props.push_back({ox + x, oy + y, std::string(furniture)});
        if (ch == 'S' || ch == 'E' || ch == 'K' || ch == 'B') out.marks[ch] = {ox + x, oy + y};
      }
    return id;
  }
  const RoomTemplate& pick_t(const std::string& kind) {
    std::vector<const RoomTemplate*> list;
    for (const RoomTemplate& t : templates)
      if (std::find(t.roles.begin(), t.roles.end(), kind) != t.roles.end()) list.push_back(&t);
    if (list.empty()) throw std::range_error("No room template for " + kind);
    return *R.weighted(list, [](const RoomTemplate* t) { return t->weight.value_or(1); });
  }
  int attach(const std::vector<int>& from, const std::string& kind, bool lock_it = false) {
    for (int tries = 0; tries < 80; ++tries) {
      std::vector<std::size_t> free;
      for (std::size_t i = 0; i < anchors.size(); ++i)
        if (!anchors[i].used && std::find(from.begin(), from.end(), anchors[i].room) != from.end()) free.push_back(i);
      if (free.empty()) return -1;
      const std::size_t which = R.pick(free);
      const Anchor a = anchors[which];
      const RoomTemplate& t = pick_t(kind);
      const int back = (a.dir + 2) & 3;
      std::vector<Cellat> cand;
      for (int y = 0; y < height(t); ++y)
        for (int x = 0; x < static_cast<int>(t.rows[at(y)].size()); ++x)
          if (t.rows[at(y)][at(x)] == 'D' && dir_of(t, x, y) == back) cand.push_back({x, y});
      if (cand.empty()) continue;
      const Cellat b = R.pick(cand);
      const int len = whole(R.int_(2, 5));
      const int ex = a.x + DX[at(a.dir)] * (len + 1), ey = a.y + DY[at(a.dir)] * (len + 1);
      const int ox = ex - b[0], oy = ey - b[1];
      bool clear = true;
      const int sx0 = DY[at(a.dir)], sy0 = DX[at(a.dir)];
      for (int s = 1; s <= len && clear; ++s) {
        const int cx = a.x + DX[at(a.dir)] * s, cy = a.y + DY[at(a.dir)] * s;
        for (const int side : {0, 1, -1}) {
          const int qx = cx + sx0 * side, qy = cy + sy0 * side;
          if (qx < 1 || qy < 1 || qx >= w - 1 || qy >= d - 1 || used[at(qy * w + qx)]) {
            clear = false;
            break;
          }
        }
      }
      if (!clear || !fits(t, ox, oy)) continue;
      anchors[which].used = true;
      out.cells[at(a.y * w + a.x)] = lock_it ? kLocked : kDoor;
      for (int s = 1; s <= len; ++s) {
        const int cx = a.x + DX[at(a.dir)] * s, cy = a.y + DY[at(a.dir)] * s;
        out.cells[at(cy * w + cx)] = kCorridor;
        for (const int side : {0, 1, -1}) used[at((cy + sy0 * side) * w + cx + sx0 * side)] = 1;
      }
      return place(t, ox, oy, kind, b);
    }
    return -1;
  }
};

std::optional<Stitched> stitched(int w, int d, Rng& R, const DungeonParams& P) {
  Stitcher S{w, d, R, P.templates ? *P.templates : room_templates(), {}, Cells(at(w * d)), {}};
  S.out.cells.assign(at(w * d), 0);
  const RoomTemplate& start_t = S.pick_t("start");
  const int sx = (w >> 1) - (Stitcher::width(start_t) >> 1), sy = 2 + whole(R.int_(0, std::max(0, d >> 2)));
  S.place(start_t, sx, sy, "start", std::nullopt);
  std::vector<int> main_path{0};
  const double target = js::max(3, P.rooms.value_or(9));
  const double main_len = js::max(2, js_round(target * 0.6));
  for (double n = 0; n < main_len; n += 1) {
    const int id = S.attach({main_path.back()}, "room");
    if (id < 0) {
      const int alt = S.attach(main_path, "room");
      if (alt < 0) break;
      main_path.push_back(alt);
    } else {
      main_path.push_back(id);
    }
  }
  const std::vector<int> early(main_path.begin(), main_path.begin() + std::max<std::ptrdiff_t>(1, static_cast<std::ptrdiff_t>(main_path.size()) - 1));
  const int key_room = S.attach(early, "key");
  for (double n = static_cast<double>(S.out.rooms.size()); n < target; n += 1) {
    std::vector<int> from;
    for (const Room& r : S.out.rooms)
      if (r.kind != "boss") from.push_back(r.id);
    S.attach(from, R.chance(0.3) ? "treasure" : "room");
  }
  int boss = -1;
  const bool wants_boss = P.boss.value_or(true);
  if (wants_boss)
    for (int back = static_cast<int>(main_path.size()) - 1; back >= 0 && boss < 0; --back) boss = S.attach({main_path[at(back)]}, "boss", true);
  const std::vector<int> exit_from = boss >= 0 ? std::vector<int>{boss} : std::vector<int>{main_path.back()};
  const int exit = S.attach(exit_from, "exit");
  if (exit < 0 || (wants_boss && (boss < 0 || key_room < 0))) return std::nullopt;
  return std::move(S.out);
}

struct Regions {
  std::vector<std::int32_t> label;
  int count = 0;
  std::vector<int> sizes;
};
template <class Pass>
Regions regions_of(const Cells& cells, int w, int d, const Pass& pass) {
  Regions r;
  r.label.assign(at(w * d), -1);
  std::vector<int> stack;
  for (int k = 0; k < w * d; ++k) {
    if (r.label[at(k)] >= 0 || !pass(cells[at(k)])) continue;
    int size = 0;
    r.label[at(k)] = r.count;
    stack.push_back(k);
    while (!stack.empty()) {
      const int q = stack.back();
      stack.pop_back();
      size += 1;
      const int x = q % w, y = (q - x) / w;
      const std::array<Cellat, 4> around{{{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}}};
      for (const auto& [nx, ny] : around) {
        if (nx < 0 || ny < 0 || nx >= w || ny >= d) continue;
        const int n = ny * w + nx;
        if (r.label[at(n)] < 0 && pass(cells[at(n)])) {
          r.label[at(n)] = r.count;
          stack.push_back(n);
        }
      }
    }
    r.sizes.push_back(size);
    r.count += 1;
  }
  return r;
}

int connect(Cells& cells, int w, int d, const Cells* forbid = nullptr, int home = -1) {
  int tunnels = 0;
  const auto walk = [](int c) { return c != kWall && c != kPit && c != kWaterCell && c != kLocked; };
  const int size = w * d;
  std::vector<std::int32_t> cost(at(size)), prev(at(size)), dq(at(size * 4));
  const auto put = [&dq](int i, int v) {
    if (i >= 0 && at(i) < dq.size()) dq[at(i)] = v;
  };
  for (int guard = 0; guard < 400; ++guard) {
    const Regions reg = regions_of(cells, w, d, walk);
    if (reg.count <= 1) break;
    int main_region = home >= 0 && reg.label[at(home)] >= 0 ? reg.label[at(home)] : 0;
    if (home < 0)
      for (std::size_t i = 0; i < reg.sizes.size(); ++i)
        if (reg.sizes[i] > reg.sizes[at(main_region)]) main_region = static_cast<int>(i);
    const auto other = [&](int k) { return reg.label[at(k)] >= 0 && reg.label[at(k)] != main_region && !(forbid && (*forbid)[at(k)]); };
    int others = 0;
    for (int k = 0; k < size; ++k)
      if (other(k)) {
        others += 1;
        break;
      }
    if (!others) break;
    std::fill(cost.begin(), cost.end(), 1 << 30);
    std::fill(prev.begin(), prev.end(), -1);
    int head = size * 2, tail = head;
    for (int k = 0; k < size; ++k)
      if (reg.label[at(k)] == main_region) {
        cost[at(k)] = 0;
        put(tail++, k);
      }
    int hit = -1;
    while (head < tail) {
      const int k = dq[at(head++)];
      if (other(k)) {
        hit = k;
        break;
      }
      const int x = k % w, y = (k - x) / w;
      for (int q = 0; q < 4; ++q) {
        const int nx = x + (q == 0 ? 1 : q == 1 ? -1 : 0), ny = y + (q == 2 ? 1 : q == 3 ? -1 : 0);
        if (nx < 1 || ny < 1 || nx >= w - 1 || ny >= d - 1) continue;
        const int n = ny * w + nx;
        if (forbid && (*forbid)[at(n)]) continue;
        const int c = walk(cells[at(n)]) ? 0 : 1;
        if (cost[at(k)] + c < cost[at(n)]) {
          cost[at(n)] = cost[at(k)] + c;
          prev[at(n)] = k;
          if (c) put(tail++, n);
          else put(--head, n);
        }
      }
    }
    if (hit < 0) break;
    for (int k = hit; k >= 0 && reg.label[at(k)] != main_region; k = prev[at(k)])
      if (!walk(cells[at(k)])) {
        cells[at(k)] = kCorridor;
        tunnels += 1;
      }
  }
  return tunnels;
}

void assign_roles(Dungeon& D, Rng& R, bool boss) {
  Cells& cells = D.cells;
  const int w = D.w, d = D.d, size = w * d;
  const auto cell_at = [w](int k) { return Cellat{k % w, k / w}; };
  const CellTest walk = walks;
  const auto open = [&] {
    std::vector<int> o;
    for (int k = 0; k < size; ++k)
      if (walks(cells[at(k)])) o.push_back(k);
    return o;
  };
  std::vector<int> cells_open = open();
  if (cells_open.empty()) {
    cells[at((d >> 1) * w + (w >> 1))] = kFloor;
    cells_open = open();
  }
  int far = cells_open[R.pick_index(cells_open.size())];
  for (int sweep = 0; sweep < 2; ++sweep) {
    const std::vector<std::int32_t> dist = distances(cells, w, d, cell_at(far), walk);
    int best = far;
    for (const int k : cells_open)
      if (dist[at(k)] > dist[at(best)]) best = k;
    if (sweep == 0) D.start = cell_at(best);
    far = best;
  }
  const std::vector<std::int32_t> from_start = distances(cells, w, d, D.start, walk);
  Cells pocket(at(size));
  const auto middle = [&](const Room& r) { return from_start[at((r.y + (r.h >> 1)) * w + r.x + (r.w >> 1))]; };
  Room* room = nullptr;
  for (Room& r : D.rooms)
    if (!room || middle(r) > middle(*room)) room = &r;
  if (room && middle(*room) > 8) {
    D.exit = {room->x + (room->w >> 1), room->y + (room->h >> 1)};
    for (int y = room->y; y < room->y + room->h; ++y)
      for (int x = room->x; x < room->x + room->w; ++x)
        if (walks(cells[at(y * w + x)])) pocket[at(y * w + x)] = 1;
    room->kind = "boss";
  } else {
    D.exit = cell_at(far);
    const std::vector<std::int32_t> from_exit = distances(cells, w, d, D.exit, walk);
    for (int k = 0; k < size; ++k)
      if (from_exit[at(k)] >= 0 && from_exit[at(k)] <= 5) pocket[at(k)] = 1;
  }
  if (!boss) return;
  int door = -1;
  for (int k = D.exit[1] * w + D.exit[0], guard = 0; k >= 0 && guard < size; ++guard) {
    if (!pocket[at(k)]) {
      door = k;
      break;
    }
    const int x = k % w, y = (k - x) / w;
    int next = -1;
    const std::array<Cellat, 4> around{{{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}}};
    for (const auto& [nx, ny] : around) {
      const int n = ny * w + nx;
      if (nx >= 0 && ny >= 0 && nx < w && ny < d && from_start[at(n)] >= 0 && from_start[at(n)] == from_start[at(k)] - 1) {
        next = n;
        break;
      }
    }
    k = next;
  }
  if (door < 0) return;
  for (int k = 0; k < size; ++k) {
    if (!pocket[at(k)]) continue;
    const int x = k % w, y = (k - x) / w;
    const std::array<Cellat, 4> around{{{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}}};
    for (const auto& [nx, ny] : around) {
      if (nx < 0 || ny < 0 || nx >= w || ny >= d) continue;
      const int n = ny * w + nx;
      if (!pocket[at(n)] && n != door && cells[at(n)] != kWall) cells[at(n)] = kWall;
    }
  }
  cells[at(door)] = kLocked;
  Cells forbid = pocket;
  forbid[at(door)] = 1;
  const Value* had = D.stats.find("tunnels");
  const double before = had ? had->as_number() : 0;
  const int tunnels = connect(cells, w, d, &forbid, D.start[1] * w + D.start[0]);
  D.stats.set("tunnels", before + tunnels);
  double sx = 0, sy = 0, n = 0;
  for (int k = 0; k < size; ++k)
    if (pocket[at(k)]) {
      sx += k % w;
      sy += k / w;
      n += 1;
    }
  int bk = -1;
  double bd = kInf;
  for (int k = 0; k < size; ++k) {
    if (!pocket[at(k)] || !walks(cells[at(k)]) || (k % w == D.exit[0] && k / w == D.exit[1])) continue;
    const double dd = dhypot(k % w - sx / n, k / w - sy / n);
    if (dd < bd) {
      bd = dd;
      bk = k;
    }
  }
  D.boss = bk >= 0 ? cell_at(bk) : D.exit;
  const std::vector<std::int32_t> no_door = distances(cells, w, d, D.start, [](int c) { return walks(c) && c != kLocked; });
  int key = -1;
  for (int k = 0; k < size; ++k)
    if (no_door[at(k)] > 0 && !pocket[at(k)] && (key < 0 || no_door[at(k)] > no_door[at(key)])) key = k;
  D.key = key >= 0 ? cell_at(key) : D.start;
}

void torches(Dungeon& D, int every = 7) {
  const int w = D.w, d = D.d;
  const Cells& cells = D.cells;
  for (int j = 1; j < d - 1; ++j)
    for (int i = 1; i < w - 1; ++i) {
      const int k = j * w + i;
      if (cells[at(k)] != kFloor) continue;
      if (cells[at(k - w)] != kWall && cells[at(k + w)] != kWall && cells[at(k - 1)] != kWall && cells[at(k + 1)] != kWall) continue;
      if (hash2(i, j, 0x7031) < 1 / (every * 1.6)) {
        bool near = false;
        for (const auto& l : D.lights)
          if (std::abs(l[0] - i) + std::abs(l[1] - j) < every) {
            near = true;
            break;
          }
        if (!near) D.lights.push_back({i, j, 6});
      }
    }
}

Dungeon generate_once(const std::string& seed, int w, int d, const DungeonParams& params) {
  const std::string algorithm = params.algorithm.value_or("rooms");
  const int s = seed_of(seed, "dungeon:" + algorithm);
  const bool boss = params.boss.value_or(true);
  Dungeon D;
  D.w = w;
  D.d = d;
  D.algorithm = algorithm;
  D.seed = seed;
  if (algorithm == "rooms") {
    bool made = false;
    for (int attempt = 0; attempt < 12 && !made; ++attempt) {
      Rng R(wrap(s, static_cast<int>(static_cast<std::uint32_t>(attempt) * 7919u)));
      std::optional<Stitched> r = stitched(w, d, R, params);
      if (!r) continue;
      const auto mark = [&r](char c) { const auto it = r->marks.find(c); return it == r->marks.end() ? std::nullopt : std::optional<Cellat>(it->second); };
      D.start = mark('S').value_or(Cellat{r->rooms[0].x + 1, r->rooms[0].y + 1});
      D.exit = mark('E').value_or(Cellat{0, 0});
      D.key = mark('K');
      D.boss = mark('B');
      D.cells = std::move(r->cells);
      D.rooms = std::move(r->rooms);
      D.props = std::move(r->props);
      D.lights = std::move(r->lights);
      D.stats.set("attempts", attempt + 1);
      made = true;
      const auto key_room = std::find_if(D.rooms.begin(), D.rooms.end(), [](const Room& room) { return room.kind == "key"; });
      if (key_room != D.rooms.end()) {
        const Room& K = *key_room;
        for (int y = K.y; y < K.y + K.h; ++y)
          for (int x = K.x; x < K.x + K.w; ++x)
            if (D.cells[at(y * w + x)] == kFloor && x == K.x + (K.w >> 1)) D.key = Cellat{x, y};
        if (!(D.key && (*D.key)[0] >= K.x && (*D.key)[0] < K.x + K.w && (*D.key)[1] >= K.y && (*D.key)[1] < K.y + K.h)) D.key = Cellat{K.x + (K.w >> 1), K.y + (K.h >> 1)};
      }
    }
    if (!made) {
      DungeonParams next = params;
      next.algorithm = "bsp";
      return generate_once(seed, w, d, next);
    }
  } else {
    Rng R(s);
    Base base;
    if (algorithm == "bsp") base = bsp(w, d, R, params);
    else if (algorithm == "cave") base = cave(w, d, params, s);
    else if (algorithm == "drunkard") base = drunkard(w, d, R, params);
    else base = {wfc_dungeon_cells(seed, w, d, params.wfc_steps), {}};
    D.cells = std::move(base.cells);
    D.rooms = std::move(base.rooms);
    D.stats.set("tunnels", connect(D.cells, w, d));
    assign_roles(D, R, boss);
    torches(D);
    Rng P2(wrap(s, 1));
    for (int j = 1; j < d - 1; ++j)
      for (int i = 1; i < w - 1; ++i) {
        const int k = j * w + i;
        if (D.cells[at(k)] != kFloor) continue;
        int walls = 0;
        for (const int q : {k - 1, k + 1, k - w, k + w})
          if (D.cells[at(q)] == kWall) walls += 1;
        if (walls >= 2 && P2.chance(0.12)) D.props.push_back({i, j, algorithm == "cave" ? (P2.chance(0.5) ? "crystal" : "mushroom") : P2.chance(0.6) ? "rubble" : "bones"});
      }
  }
  if (algorithm == "rooms") {
    D.stats.set("tunnels", 0);
    torches(D, 9);
  }
  return D;
}

constexpr std::array<std::pair<char, std::string_view>, 20> kTemplateProps{{{'b', "bookshelf"}, {'s', "sarcophagus"}, {'a', "altar"}, {'t', "table"}, {'w', "weapon-rack"}, {'c', "cage"}, {'u', "urn"}, {'x', "crate"}, {'y', "barrel"}, {'h', "throne"}, {'i', "statue"}, {'z', "brazier"}, {'l', "candelabra"}, {'q', "bones"}, {'k', "skull-pile"}, {'n', "banner"}, {'m', "chains"}, {'g', "tombstone"}, {'f', "anvil"}, {'v', "crystals"}}};

}  // namespace

std::string_view template_prop(char letter) {
  for (const auto& [c, name] : kTemplateProps)
    if (c == letter) return name;
  return {};
}
bool is_template_prop(std::string_view name) {
  for (const auto& [c, n] : kTemplateProps)
    if (n == name) return true;
  return false;
}

double wrap_yaw(double yaw) {
  const double t = kPi * 2;
  double y = std::fmod(std::fmod(yaw, t) + t, t);
  if (y > kPi) y -= t;
  return y;
}

const std::vector<RoomTemplate>& room_templates() {
  using S = std::vector<std::string>;
  static const std::vector<RoomTemplate> list{
      {"stairs-up", {"start"}, S{"###D###", "#T...T#", "D..S..D", "#.....#", "###D###"}, std::nullopt},
      {"chamber", {"room", "treasure", "key"}, S{"####D####", "#T.....T#", "#.......#", "D...K...D", "#.......#", "#.r...r.#", "####D####"}, 3},
      {"hall-pillars", {"room"}, S{"#####D#####", "#T.......T#", "#..P...P..#", "D.........D", "#..P...P..#", "#.........#", "#####D#####"}, 2},
      {"cross", {"room", "key"}, S{"###D###", "###.###", "#T...T#", "D..K..D", "#.....#", "###.###", "###D###"}, 2},
      {"pool", {"room", "treasure"}, S{"####D####", "#.......#", "#..~~~..#", "D..~~~..D", "#..~~~..#", "#T.....T#", "####D####"}, 1},
      {"vault", {"treasure", "key"}, S{"##D##", "#...#", "D.C.D", "#.K.#", "#####"}, 1},
      {"crypt-row", {"room"}, S{"###D#####", "#.......#", "#r.r.r..D", "#.......#", "D.r.r.r.#", "#T.....T#", "#####D###"}, 2},
      {"arena", {"boss"}, S{"######D######", "#T.........T#", "#...P...P...#", "#...........#", "D.....B.....D", "#...........#", "#...P...P...#", "#T.........T#", "######D######"}, std::nullopt},
      {"pit-room", {"room"}, S{"####D####", "#T.....T#", "#..ooo..#", "D..ooo..D", "#.......#", "####D####"}, 1},
      {"stairs-down", {"exit"}, S{"###D###", "#T...T#", "D..E..D", "#.....#", "###D###"}, std::nullopt},
  };
  return list;
}

RoomTemplate room_template_of(const Value& v) { return {v["id"].as_string(), detail::strings_of(v["roles"]), detail::strings_of(v["rows"]), detail::opt_number(&v, "weight")}; }
Value to_json(const RoomTemplate& t) {
  Value v(json::Object{});
  v.set("id", t.id);
  v.set("roles", detail::strings_json(t.roles));
  v.set("rows", detail::strings_json(t.rows));
  if (t.weight) v.set("weight", *t.weight);
  return v;
}

DungeonParams dungeon_params_of(const Value& v) {
  DungeonParams p;
  p.algorithm = detail::opt_string(v, "algorithm");
  p.rooms = detail::opt_number(&v, "rooms");
  p.min_leaf = detail::opt_number(&v, "minLeaf");
  p.loops = detail::opt_number(&v, "loops");
  p.fill = detail::opt_number(&v, "fill");
  p.steps = detail::opt_number(&v, "steps");
  p.coverage = detail::opt_number(&v, "coverage");
  if (const Value* x = v.find("boss"); x && !x->is_null()) p.boss = x->as_bool();
  if (const Value* x = v.find("templates"); x && !x->is_null()) {
    std::vector<RoomTemplate> list;
    for (const Value& t : x->as_array()) list.push_back(room_template_of(t));
    p.templates = std::move(list);
  }
  if (const auto x = detail::opt_number(&v, "wfcSteps")) p.wfc_steps = static_cast<int>(*x);
  if (const auto x = detail::opt_number(&v, "tries")) p.tries = static_cast<int>(*x);
  return p;
}

std::vector<std::int32_t> distances(std::span<const std::uint8_t> cells, int w, int d, Cellat from, const CellTest& pass) {
  std::vector<std::int32_t> dist(at(w * d), -1);
  std::vector<int> q{from[1] * w + from[0]};
  dist[at(q[0])] = 0;
  for (std::size_t h = 0; h < q.size(); ++h) {
    const int k = q[h], x = k % w, y = (k - x) / w;
    const std::array<Cellat, 4> around{{{x + 1, y}, {x - 1, y}, {x, y + 1}, {x, y - 1}}};
    for (const auto& [nx, ny] : around) {
      if (nx < 0 || ny < 0 || nx >= w || ny >= d) continue;
      const int n = ny * w + nx;
      if (dist[at(n)] < 0 && (pass ? pass(cells[at(n)]) : is_open(cells[at(n)]))) {
        dist[at(n)] = dist[at(k)] + 1;
        q.push_back(n);
      }
    }
  }
  return dist;
}

DungeonCheck check_dungeon(const Dungeon& D, int min_path) {
  DungeonCheck c;
  const Cells& cells = D.cells;
  const int w = D.w, d = D.d;
  const CellTest walk = walks;
  const std::vector<std::int32_t> all = distances(cells, w, d, D.start, walk);
  int open = 0, unreached = 0;
  for (int k = 0; k < w * d; ++k)
    if (walks(cells[at(k)])) {
      open += 1;
      if (all[at(k)] < 0) unreached += 1;
    }
  if (unreached) c.problems.push_back(std::to_string(unreached) + " open cells can't be reached from the start");
  const int ek = D.exit[1] * w + D.exit[0];
  const int start_to_exit = all[at(ek)];
  if (start_to_exit < 0) c.problems.emplace_back("the exit can't be reached");
  else if (start_to_exit < min_path) c.problems.push_back("the exit is only " + std::to_string(start_to_exit) + " steps from the start");
  int start_to_key = -1;
  if (D.boss) {
    const std::vector<std::int32_t> no_door = distances(cells, w, d, D.start, [](int x) { return walks(x) && x != kLocked; });
    if (no_door[at(ek)] >= 0) c.problems.emplace_back("the exit can be reached without the locked door");
    if (!D.key) {
      c.problems.emplace_back("a boss but no key");
    } else {
      start_to_key = no_door[at((*D.key)[1] * w + (*D.key)[0])];
      if (start_to_key < 0) c.problems.emplace_back("the key is behind the locked door (or unreachable)");
    }
    const int bk = (*D.boss)[1] * w + (*D.boss)[0];
    if (no_door[at(bk)] >= 0) c.problems.emplace_back("the boss can be reached without the locked door");
    if (all[at(bk)] < 0) c.problems.emplace_back("the boss can't be reached");
  }
  if (!walks(cells[at(D.start[1] * w + D.start[0])])) c.problems.emplace_back("the start isn't open");
  c.pass = c.problems.empty();
  c.start_to_exit = start_to_exit;
  c.start_to_key = start_to_key;
  c.open = open;
  return c;
}

Value to_json(const DungeonCheck& c) {
  Value v(json::Object{});
  v.set("pass", c.pass);
  v.set("problems", detail::strings_json(c.problems));
  v.set("startToExit", c.start_to_exit);
  v.set("startToKey", c.start_to_key);
  v.set("open", c.open);
  return v;
}

DungeonSteps::DungeonSteps(std::string seed, int w, int d, DungeonParams params) : seed_(std::move(seed)), w_(w), d_(d), tries_(params.tries.value_or(6)), params_(std::move(params)) {
  if (tries_ <= 0) done_ = true;
}

void DungeonSteps::next() {
  if (done_) return;
  const int attempt = attempt_;
  D_ = generate_once(attempt ? seed_ + "#" + std::to_string(attempt) : seed_, w_, d_, params_);
  D_->stats.set("attempt", attempt);
  attempt_ += 1;
  if (check_dungeon(*D_, std::min(12, (w_ + d_) / 8)).pass || attempt_ >= tries_) done_ = true;
}

Dungeon DungeonSteps::take() {
  while (!done_) next();
  return std::move(*D_);
}

Dungeon generate_dungeon(std::string seed, int w, int d, DungeonParams params) { return DungeonSteps(std::move(seed), w, d, std::move(params)).take(); }

std::shared_ptr<const Dungeon> shared_dungeon(const std::string& seed, int w, int d, const Value& params) {
  static std::mutex lock;
  static std::map<std::string, std::weak_ptr<const Dungeon>> kept;
  const std::string key = seed + '|' + std::to_string(w) + '|' + std::to_string(d) + '|' + json::canonical(params);
  const std::lock_guard<std::mutex> guard(lock);
  std::weak_ptr<const Dungeon>& slot = kept[key];
  if (std::shared_ptr<const Dungeon> have = slot.lock()) return have;
  auto made = std::make_shared<const Dungeon>(generate_dungeon(seed, w, d, dungeon_params_of(params)));
  slot = made;
  return made;
}

Value to_json(const Dungeon& D) {
  const auto cell = [](const Cellat& c) { return Value(json::Array{c[0], c[1]}); };
  json::Array cells, rooms, props, lights;
  for (const std::uint8_t c : D.cells) cells.emplace_back(static_cast<int>(c));
  for (const Room& r : D.rooms) {
    Value v(json::Object{});
    v.set("id", r.id);
    v.set("x", r.x);
    v.set("y", r.y);
    v.set("w", r.w);
    v.set("h", r.h);
    v.set("kind", r.kind);
    v.set("template", r.template_id ? Value(*r.template_id) : Value());
    rooms.push_back(std::move(v));
  }
  for (const DungeonProp& p : D.props) {
    Value v(json::Object{});
    v.set("x", p.x);
    v.set("y", p.y);
    v.set("kind", p.kind);
    props.push_back(std::move(v));
  }
  for (const auto& l : D.lights) lights.emplace_back(json::Array{l[0], l[1], l[2]});
  Value v(json::Object{});
  v.set("w", D.w);
  v.set("d", D.d);
  v.set("cells", Value(std::move(cells)));
  v.set("rooms", Value(std::move(rooms)));
  v.set("start", cell(D.start));
  v.set("exit", cell(D.exit));
  v.set("key", D.key ? cell(*D.key) : Value());
  v.set("boss", D.boss ? cell(*D.boss) : Value());
  v.set("props", Value(std::move(props)));
  v.set("lights", Value(std::move(lights)));
  v.set("algorithm", D.algorithm);
  v.set("seed", D.seed);
  v.set("stats", D.stats);
  return v;
}

Dungeon dungeon_of(const Value& v) {
  const auto cell = [](const Value& c) { return Cellat{static_cast<int>(c[std::size_t{0}].as_number()), static_cast<int>(c[std::size_t{1}].as_number())}; };
  Dungeon D;
  D.w = static_cast<int>(v["w"].as_number());
  D.d = static_cast<int>(v["d"].as_number());
  for (const Value& c : v["cells"].as_array()) D.cells.push_back(static_cast<std::uint8_t>(c.as_number()));
  for (const Value& r : v["rooms"].as_array())
    D.rooms.push_back({static_cast<int>(r["id"].as_number()), static_cast<int>(r["x"].as_number()), static_cast<int>(r["y"].as_number()), static_cast<int>(r["w"].as_number()), static_cast<int>(r["h"].as_number()), r["kind"].as_string(), detail::opt_string(r, "template")});
  D.start = cell(v["start"]);
  D.exit = cell(v["exit"]);
  if (!v["key"].is_null()) D.key = cell(v["key"]);
  if (!v["boss"].is_null()) D.boss = cell(v["boss"]);
  for (const Value& p : v["props"].as_array()) D.props.push_back({static_cast<int>(p["x"].as_number()), static_cast<int>(p["y"].as_number()), p["kind"].as_string()});
  for (const Value& l : v["lights"].as_array()) D.lights.push_back({static_cast<int>(l[std::size_t{0}].as_number()), static_cast<int>(l[std::size_t{1}].as_number()), static_cast<int>(l[std::size_t{2}].as_number())});
  D.algorithm = v["algorithm"].as_string();
  D.seed = v["seed"].as_string();
  D.stats = v["stats"];
  return D;
}

const std::map<std::string, DungeonTheme, std::less<>>& themes() {
  using Props = std::map<std::string, ThemeProp, std::less<>>;
  const auto props = [](const char* bones, double bones_scale, double crystal, const char* mushroom, double mushroom_scale) {
    return Props{{"rubble", {"packs/foliage", "rock", 0.45}}, {"bones", {"packs/foliage", bones, bones_scale}}, {"chest", {"packs/buildings", "path-stones", 0.5}}, {"crystal", {"packs/foliage", "crystal", crystal}}, {"mushroom", {"packs/foliage", mushroom, mushroom_scale}}};
  };
  static const std::map<std::string, DungeonTheme, std::less<>> list{
      {"crypt", {"crypt", "flagstone", "gravel", "brick", "gravel", "water", 1, 120, props("log", 0.35, 0.5, "mushroom", 0.3), "crypt"}},
      {"tomb", {"tomb", "sandstone", "sand", "sandstone", "sand", "water", 1, 140, props("dead-tree", 0.25, 0.5, "cactus", 0.3), "tomb"}},
      {"ice", {"ice", "ice", "snow", "rock", "snow", "water", 1, 150, props("log", 0.3, 0.6, "crystal", 0.35), "ice-cave"}},
      {"hell", {"hell", "ash", "ash", "rock", "ash", "lava", 1, 120, props("dead-tree", 0.25, 0.6, "mushroom", 0.3), "abyss"}},
  };
  return list;
}

const DungeonTheme& theme_named(std::string_view id) {
  const auto it = themes().find(id);
  if (it == themes().end()) throw std::range_error("No theme \"" + std::string(id) + "\".");
  return it->second;
}

Value to_json(const DungeonTheme& t) {
  Value props(json::Object{});
  for (const auto& [kind, p] : t.props) {
    Value x(json::Object{});
    x.set("pack", p.pack);
    x.set("object", p.object);
    if (p.scale) x.set("scale", *p.scale);
    props.set(kind, std::move(x));
  }
  Value v(json::Object{});
  v.set("id", t.id);
  v.set("floor", t.floor);
  v.set("corridor", t.corridor);
  v.set("wall", t.wall);
  v.set("cave", t.cave);
  v.set("liquid", t.liquid);
  v.set("wallHeight", t.wall_height);
  v.set("ambient", t.ambient);
  v.set("biome", t.biome);
  v.set("props", std::move(props));
  return v;
}

DungeonLayers dungeon_layers(const Dungeon& D, const TerrainTable& types, const LayerOptions& o) {
  const DungeonTheme& theme = o.theme ? *o.theme : theme_named("crypt");
  const int level = o.level, wall_top = level + static_cast<int>(theme.wall_height);
  DungeonLayers out;
  TileLayers& L = out.layers;
  L = create_layers(o.i0, o.j0, D.w, D.d, types, theme.wall, wall_top);
  const auto ty = [&types](const std::string& n) { return static_cast<std::uint8_t>(types.has(n) ? types.id(n) : types.id("rock")); };
  const std::uint8_t floor = ty(theme.floor), corridor = ty(theme.corridor), cave_type = ty(theme.cave), wall = ty(theme.wall);
  const bool caveish = D.algorithm == "cave" || D.algorithm == "drunkard", lava = theme.liquid == "lava";
  const int size = D.w * D.d;
  for (int k = 0; k < size; ++k) {
    const int c = D.cells[at(k)];
    L.biome[at(k)] = static_cast<std::uint8_t>(o.biome);
    if (c == kWall) {
      L.type[at(k)] = wall;
      L.height[at(k)] = static_cast<std::int16_t>(wall_top + (caveish ? static_cast<int>(std::floor(hash2(k % D.w, k / D.w, 91) * 2)) : 0));
      L.flags[at(k)] = kBlocked;
      continue;
    }
    L.height[at(k)] = static_cast<std::int16_t>(level);
    L.type[at(k)] = c == kCorridor ? corridor : caveish ? cave_type : floor;
    if (c == kWaterCell) {
      L.height[at(k)] = static_cast<std::int16_t>(level - 1);
      L.water[at(k)] = static_cast<std::int16_t>(lava ? kWaterNone : level);
      L.type[at(k)] = lava ? ty("lava") : cave_type;
    }
    if (c == kPit) {
      L.height[at(k)] = static_cast<std::int16_t>(level - 4);
      L.type[at(k)] = wall;
      L.flags[at(k)] = kBlocked;
    }
    if (c == kDoor || c == kLocked) L.type[at(k)] = floor;
    L.zone[at(k)] = 1;
  }
  std::vector<float> light(at(size), static_cast<float>(theme.ambient));
  for (const auto& [x, y, r] : D.lights)
    for (int j = std::max(0, y - r); j <= std::min(D.d - 1, y + r); ++j)
      for (int i = std::max(0, x - r); i <= std::min(D.w - 1, x + r); ++i) {
        const double q = dhypot(i - x, j - y) / r;
        const std::size_t k = at(j * D.w + i);
        if (q < 1) light[k] = static_cast<float>(js::max(light[k], theme.ambient + (255 - theme.ambient) * (1 - q * q)));
      }
  for (int k = 0; k < size; ++k) {
    const double l = light[at(k)];
    L.light[at(k)] = static_cast<std::uint8_t>(static_cast<int>(js_round(D.cells[at(k)] == kWall ? js::min(l * 0.08, 12) : l)));
  }
  std::vector<WorldThing>& things = out.things;
  const auto add = [&](std::string id, std::string kind, int x, int y) -> WorldThing& {
    WorldThing t;
    t.id = std::move(id);
    t.kind = std::move(kind);
    t.pos = {(o.i0 + x + 0.5) * o.tile_size, static_cast<double>(level), (o.j0 + y + 0.5) * o.tile_size};
    things.push_back(std::move(t));
    return things.back();
  };
  for (std::size_t n = 0; n < D.props.size(); ++n) {
    const DungeonProp& p = D.props[n];
    std::optional<ThemeProp> pr;
    const auto it = theme.props.find(p.kind);
    if (it != theme.props.end()) pr = it->second;
    else if (is_template_prop(p.kind)) pr = ThemeProp{"packs/dungeon", p.kind, std::nullopt};
    if (!pr) continue;
    WorldThing& t = add("prop-" + std::to_string(n), "prop", p.x, p.y);
    t.pack = pr->pack;
    t.object = pr->object;
    t.scale = pr->scale.value_or(1);
    t.yaw = wrap_yaw(hash2(p.x, p.y, 5) * 6.28);
    t.tags = {p.kind};
  }
  for (std::size_t n = 0; n < D.lights.size(); ++n) add("torch-" + std::to_string(n), "light", D.lights[n][0], D.lights[n][1]).tags = {"torch"};
  for (int k = 0; k < size; ++k)
    if (D.cells[at(k)] == kDoor || D.cells[at(k)] == kLocked) {
      WorldThing& t = add("door-" + std::to_string(k), "door", k % D.w, k / D.w);
      if (D.cells[at(k)] == kLocked) t.tags = {"locked"};
    }
  add("start", "start", D.start[0], D.start[1]);
  add("exit", "exit", D.exit[0], D.exit[1]);
  if (D.key) add("key", "key", (*D.key)[0], (*D.key)[1]);
  if (D.boss) add("boss", "boss", (*D.boss)[0], (*D.boss)[1]);
  return out;
}

TileLayers room_alone(const Dungeon& D, const TerrainTable& types, int room, const LayerOptions& o) {
  for (const Room& r : D.rooms)
    if (r.id == room) return crop_layers(dungeon_layers(D, types, o).layers, o.i0 + r.x, o.j0 + r.y, r.w, r.h, types);
  throw std::range_error("No room " + std::to_string(room) + ".");
}

}  // namespace keel::worldgen
