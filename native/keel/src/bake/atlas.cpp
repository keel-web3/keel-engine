// packages/bake/src/atlas.ts: a skyline packer, tallest first; shelf.ts: a live atlas of size-class rows.
#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <stdexcept>

#include "keel/sprite_store.hpp"

namespace keel {
namespace {

struct Segment {
  int x = 0, y = 0, w = 0;
};

// The next power of two, in integers.
int up_pow2(int n) {
  int p = 1;
  while (p < n) p *= 2;
  return p;
}

}  // namespace

Atlas pack_atlas(std::span<const AtlasRect> rects, const PackOptions& o) {
  const int size = o.size, pad = o.pad;
  for (const AtlasRect& r : rects) {
    if (r.w + pad > size || r.h + pad > size) throw std::range_error("A " + std::to_string(r.w) + "x" + std::to_string(r.h) + " sprite doesn't fit a " + std::to_string(size) + " page.");
  }
  std::vector<int> order(rects.size());
  std::iota(order.begin(), order.end(), 0);
  std::sort(order.begin(), order.end(), [&](int a, int b) {
    if (rects[b].h != rects[a].h) return rects[b].h < rects[a].h;
    if (rects[b].w != rects[a].w) return rects[b].w < rects[a].w;
    return a < b;
  });
  Atlas out;
  out.places.resize(rects.size());
  std::vector<AtlasSize> pages;
  std::vector<Segment> skyline;
  int page = -1;
  double area = 0;
  const auto open = [&] {
    page += 1;
    pages.push_back({});
    skyline.assign(1, Segment{0, 0, size});
  };
  open();
  // Where a w-wide box would sit starting at segment i: the highest skyline under it, or -1 off the page.
  const auto fit_at = [&](std::size_t i, int w) {
    const int x = skyline[i].x;
    if (x + w > size) return -1;
    int y = 0, left = w;
    for (std::size_t j = i; left > 0; j += 1) {
      if (j >= skyline.size()) return -1;
      y = std::max(y, skyline[j].y);
      left -= skyline[j].w;
    }
    return y;
  };
  for (const int i : order) {
    const int w = rects[static_cast<std::size_t>(i)].w + pad, h = rects[static_cast<std::size_t>(i)].h + pad;
    for (int attempt = 0; attempt < 2; attempt += 1) {
      int best = -1, best_y = std::numeric_limits<int>::max(), best_w = std::numeric_limits<int>::max();
      for (std::size_t s = 0; s < skyline.size(); s += 1) {
        const int y = fit_at(s, w);
        if (y < 0 || y + h > size) continue;
        if (y < best_y || (y == best_y && skyline[s].w < best_w)) {
          best = static_cast<int>(s);
          best_y = y;
          best_w = skyline[s].w;
        }
      }
      if (best < 0) {
        if (attempt == 0) { open(); continue; }
        throw std::logic_error("unreachable: an empty page always fits");
      }
      const int x = skyline[static_cast<std::size_t>(best)].x;
      out.places[static_cast<std::size_t>(i)] = {page, x, best_y};
      area += static_cast<double>(rects[static_cast<std::size_t>(i)].w) * rects[static_cast<std::size_t>(i)].h;
      AtlasSize& pg = pages[static_cast<std::size_t>(page)];
      pg.w = std::max(pg.w, x + w);
      pg.h = std::max(pg.h, best_y + h);
      std::vector<Segment> next;
      for (const Segment& s : skyline) {
        const int s1 = s.x + s.w;
        if (s1 <= x || s.x >= x + w) { next.push_back(s); continue; }
        if (s.x < x) next.push_back({s.x, s.y, x - s.x});
        if (s1 > x + w) next.push_back({x + w, s.y, s1 - (x + w)});
      }
      next.push_back({x, best_y + h, w});
      std::stable_sort(next.begin(), next.end(), [](const Segment& a, const Segment& b) { return a.x < b.x; });
      skyline.clear();
      for (const Segment& s : next) {
        if (!skyline.empty() && skyline.back().y == s.y && skyline.back().x + skyline.back().w == s.x) skyline.back().w += s.w;
        else skyline.push_back(s);
      }
      break;
    }
  }
  double total = 0;
  for (const AtlasSize& p : pages) {
    const int w = std::min(size, o.pow2 ? up_pow2(p.w) : p.w), h = std::min(size, o.pow2 ? up_pow2(p.h) : p.h);
    out.pages.push_back({w, h});
    total += static_cast<double>(w) * h;
  }
  out.fill = total != 0 ? area / total : 0;
  return out;
}

ShelfAtlas::ShelfAtlas(const ShelfAtlasOptions& o) : size_(o.size), max_pages_(o.pages), pad_(o.pad) {
  if (!(size_ >= 16 && max_pages_ >= 1)) throw std::range_error("A shelf atlas needs a size of 16 or more and at least one page.");
}

int ShelfAtlas::class_of(int h) const { return (h + pad_ + 7) / 8 * 8; }

std::optional<ShelfRect> ShelfAtlas::find(int w, int ch, bool commit) {
  for (std::size_t p = 0; p < pages_.size(); p += 1) {
    for (Shelf& s : pages_[p].shelves) {
      if (s.h != ch) continue;
      for (std::size_t i = 0; i < s.spans.size(); i += 2) {
        const int x0 = s.spans[i], x1 = s.spans[i + 1];
        if (x1 - x0 < w) continue;
        if (!commit) return ShelfRect{static_cast<int>(p), 0, s.y, 0, 0};
        if (x1 - x0 == w) s.spans.erase(s.spans.begin() + static_cast<std::ptrdiff_t>(i), s.spans.begin() + static_cast<std::ptrdiff_t>(i) + 2);
        else s.spans[i] = x0 + w;
        return ShelfRect{static_cast<int>(p), x0, s.y, w, ch};
      }
    }
  }
  // A new shelf on the first page with room, or a new page.
  for (int p = 0; p <= static_cast<int>(pages_.size()) && p < max_pages_; p += 1) {
    const bool open = p < static_cast<int>(pages_.size());
    if (open && pages_[static_cast<std::size_t>(p)].top + ch > size_) continue;
    if (!commit) return ShelfRect{p, 0, 0, 0, 0};
    if (!open) pages_.emplace_back();
    Page& page = pages_[static_cast<std::size_t>(p)];
    Shelf s{page.top, ch, {w, size_}};
    if (w == size_) s.spans.clear();
    const int y = s.y;
    page.shelves.push_back(std::move(s));
    page.top += ch;
    return ShelfRect{p, 0, y, w, ch};
  }
  return std::nullopt;
}

std::optional<ShelfRect> ShelfAtlas::alloc(int w, int h) {
  const int W = w + pad_;
  if (W > size_ || h + pad_ > size_) throw std::range_error("A " + std::to_string(w) + "x" + std::to_string(h) + " sprite doesn't fit a " + std::to_string(size_) + " page.");
  const std::optional<ShelfRect> got = find(W, class_of(h), true);
  if (!got) return std::nullopt;
  used_ += static_cast<double>(w) * h * 4;
  return ShelfRect{got->page, got->x, got->y, w, h};
}

bool ShelfAtlas::fits(int w, int h) { return find(w + pad_, class_of(h), false).has_value(); }

void ShelfAtlas::free(const ShelfRect& r) {
  const int ch = class_of(r.h);
  Page* page = r.page >= 0 && r.page < pages() ? &pages_[static_cast<std::size_t>(r.page)] : nullptr;
  Shelf* s = nullptr;
  if (page) for (Shelf& q : page->shelves) if (q.y == r.y && q.h == ch) { s = &q; break; }
  if (!page || !s) throw std::range_error("Nothing was placed at page " + std::to_string(r.page) + ", row " + std::to_string(r.y) + ".");
  used_ -= static_cast<double>(r.w) * r.h * 4;
  const int x0 = r.x, x1 = r.x + r.w + pad_;
  std::vector<int>& spans = s->spans;
  std::size_t i = 0;
  while (i < spans.size() && spans[i] < x0) i += 2;
  spans.insert(spans.begin() + static_cast<std::ptrdiff_t>(i), {x0, x1});
  if (i + 2 < spans.size() && spans[i + 1] == spans[i + 2]) {
    spans[i + 1] = spans[i + 3];
    spans.erase(spans.begin() + static_cast<std::ptrdiff_t>(i) + 2, spans.begin() + static_cast<std::ptrdiff_t>(i) + 4);
  }
  if (i > 0 && spans[i - 1] == spans[i]) {
    spans[i - 1] = spans[i + 1];
    spans.erase(spans.begin() + static_cast<std::ptrdiff_t>(i), spans.begin() + static_cast<std::ptrdiff_t>(i) + 2);
  }
  while (!page->shelves.empty()) {
    const Shelf& last = page->shelves.back();
    if (!(last.spans.size() == 2 && last.spans[0] == 0 && last.spans[1] == size_)) break;
    page->top = last.y;
    page->shelves.pop_back();
  }
}

void ShelfAtlas::clear() {
  for (Page& p : pages_) {
    p.shelves.clear();
    p.top = 0;
  }
  used_ = 0;
}

}  // namespace keel
