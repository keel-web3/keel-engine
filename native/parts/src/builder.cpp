// keel/builder: greedy box merging over a label grid. Whole numbers only, so nothing here needs math.
#include "kp.hpp"

namespace {
inline void keep(const void* p) { __asm__ volatile("" : : "r"(p) : "memory"); }

const int ORDERS[6][3] = {{0, 2, 1}, {0, 1, 2}, {2, 0, 1}, {2, 1, 0}, {1, 0, 2}, {1, 2, 0}};

/** Seven ints a box, in grid coordinates: lo x y z, size x y z, label. */
void greedy(const int32_t* labels, const int* size, const int* order, std::vector<int32_t>& out, std::vector<uint8_t>& used) {
  const int sx = size[0], sy = size[1], sz = size[2];
  const std::size_t total = static_cast<std::size_t>(sx) * sy * sz;
  used.assign(total, 0);
  out.clear();
  const auto idx = [&](int x, int y, int z) { return static_cast<std::size_t>(x) + static_cast<std::size_t>(sx) * (y + static_cast<std::size_t>(sy) * z); };
  for (int z = 0; z < sz; z += 1) for (int y = 0; y < sy; y += 1) for (int x = 0; x < sx; x += 1) {
    const std::size_t i0 = idx(x, y, z);
    const int32_t L = labels[i0];
    if (!L || used[i0]) continue;
    const int lo[3] = {x, y, z};
    int ext[3] = {1, 1, 1};
    const auto fits = [&](int a, int n) {
      int f[3] = {ext[0], ext[1], ext[2]};
      f[a] = 1;
      int base[3] = {lo[0], lo[1], lo[2]};
      base[a] = lo[a] + n;
      if (base[a] >= size[a]) return false;
      for (int k = 0; k < f[2]; k += 1) for (int j = 0; j < f[1]; j += 1) for (int i = 0; i < f[0]; i += 1) {
        const std::size_t q = idx(base[0] + i, base[1] + j, base[2] + k);
        if (labels[q] != L || used[q]) return false;
      }
      return true;
    };
    for (int o = 0; o < 3; o += 1) { const int a = order[o]; while (fits(a, ext[a])) ext[a] += 1; }
    for (int k = 0; k < ext[2]; k += 1) for (int j = 0; j < ext[1]; j += 1) for (int i = 0; i < ext[0]; i += 1) used[idx(lo[0] + i, lo[1] + j, lo[2] + k)] = 1;
    for (const int32_t v : {lo[0], lo[1], lo[2], ext[0], ext[1], ext[2], L}) out.push_back(v);
  }
}

/** The six orders, keeping the first with the fewest boxes. */
void best(const int32_t* labels, const int* size, std::vector<int32_t>& top, std::vector<int32_t>& now, std::vector<uint8_t>& used) {
  bool any = false;
  for (const auto& o : ORDERS) {
    greedy(labels, size, o, now, used);
    if (!any || now.size() < top.size()) { top.swap(now); any = true; }
  }
}

std::vector<int32_t> heldLabels;
int heldSize[3];
}  // namespace

KP_EXPORT int kp_greedy(const int32_t* labels, int sx, int sy, int sz, int o0, int o1, int o2) {
  KP_GUARD(
      const int size[3] = {sx, sy, sz};
      const int order[3] = {o0, o1, o2};
      std::vector<int32_t> out;
      std::vector<uint8_t> used;
      greedy(labels, size, order, out, used);
      kp::out(out);)
}
KP_EXPORT int kp_greedy_best(const int32_t* labels, int sx, int sy, int sz) {
  KP_GUARD(
      const int size[3] = {sx, sy, sz};
      std::vector<int32_t> top, now;
      std::vector<uint8_t> used;
      best(labels, size, top, now, used);
      kp::out(top);)
}

KP_EXPORT void kp_greedy_prepare(const int32_t* labels, int sx, int sy, int sz) {
  heldLabels.assign(labels, labels + static_cast<std::size_t>(sx) * sy * sz);
  heldSize[0] = sx; heldSize[1] = sy; heldSize[2] = sz;
}
KP_EXPORT int kp_greedy_repeat(int n) {
  std::vector<int32_t> top, now;
  std::vector<uint8_t> used;
  long sum = 0;
  for (int i = 0; i < n; i += 1) {
    keep(heldLabels.data());
    best(heldLabels.data(), heldSize, top, now, used);
    sum += static_cast<long>(top.size());
  }
  return static_cast<int>(sum);
}
