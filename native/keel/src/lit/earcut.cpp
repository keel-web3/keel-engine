// earcut: packages/lit/src/geometry/earcut.ts and shapeUtils.ts, r180's vendored mapbox/earcut 3.0.1 (ISC) line for line (MIT, see
// packages/lit/NOTICE). Nodes live in one arena for the call.
#include <algorithm>
#include <cmath>
#include <deque>

#include "keel/lit_geometry.hpp"

namespace keel::lit {
namespace {

struct EarNode {
  // (the vertex's index in the coordinates array, and where it is)
  int i;
  double x, y;
  // (previous and next in the polygon ring)
  EarNode* prev = nullptr;
  EarNode* next = nullptr;
  // (z-order curve value, and previous and next in z-order)
  std::int32_t z = 0;
  EarNode* prevZ = nullptr;
  EarNode* nextZ = nullptr;
  // (a steiner point)
  bool steiner = false;
};

using Data = std::span<const double>;
using Triangles = std::vector<double>;
thread_local std::deque<EarNode>* arena_ = nullptr;

bool truthy(double x) { return x != 0 && x == x; }

double signedArea(Data data, int start, int end, int dim);
EarNode* insertNode(int i, double x, double y, EarNode* last);
void removeNode(EarNode* p);
EarNode* createNode(int i, double x, double y);
double area(const EarNode* p, const EarNode* q, const EarNode* r);
bool equals(const EarNode* p1, const EarNode* p2);
EarNode* filterPoints(EarNode* start, EarNode* end = nullptr);
void earcutLinked(EarNode* start, Triangles& triangles, int dim, double minX, double minY, double invSize, int pass);
bool isEar(const EarNode* ear);
bool isEarHashed(const EarNode* ear, double minX, double minY, double invSize);
EarNode* cureLocalIntersections(EarNode* start, Triangles& triangles);
void splitEarcut(EarNode* start, Triangles& triangles, int dim, double minX, double minY, double invSize);
EarNode* eliminateHoles(Data data, Data holeIndices, EarNode* outerNode, int dim);
EarNode* eliminateHole(EarNode* hole, EarNode* outerNode);
EarNode* findHoleBridge(EarNode* hole, EarNode* outerNode);
void indexCurve(EarNode* start, double minX, double minY, double invSize);
EarNode* sortLinked(EarNode* list);
std::int32_t zOrder(double x, double y, double minX, double minY, double invSize);
EarNode* getLeftmost(EarNode* start);
bool pointInTriangle(double ax, double ay, double bx, double by, double cx, double cy, double px, double py);
bool pointInTriangleExceptFirst(double ax, double ay, double bx, double by, double cx, double cy, double px, double py);
bool isValidDiagonal(const EarNode* a, const EarNode* b);
bool intersects(const EarNode* p1, const EarNode* q1, const EarNode* p2, const EarNode* q2);
bool onSegment(const EarNode* p, const EarNode* q, const EarNode* r);
int sign(double num);
bool intersectsPolygon(const EarNode* a, const EarNode* b);
bool locallyInside(const EarNode* a, const EarNode* b);
bool middleInside(const EarNode* a, const EarNode* b);
EarNode* splitPolygon(EarNode* a, EarNode* b);
bool sectorContainsSector(const EarNode* m, const EarNode* p);

// (a circular doubly linked list from the points, in the given winding)
EarNode* linkedList(Data data, int start, int end, int dim, bool clockwise) {
  EarNode* last = nullptr;
  if (clockwise == (signedArea(data, start, end, dim) > 0)) {
    for (int i = start; i < end; i += dim) last = insertNode(i / dim, data[i], data[i + 1], last);
  } else {
    for (int i = end - dim; i >= start; i -= dim) last = insertNode(i / dim, data[i], data[i + 1], last);
  }
  if (last && equals(last, last->next)) {
    removeNode(last);
    last = last->next;
  }
  return last;
}

// (collinear or duplicate points removed)
EarNode* filterPoints(EarNode* start, EarNode* end) {
  if (!start) return start;
  if (!end) end = start;
  EarNode* p = start;
  bool again;
  do {
    again = false;
    if (!p->steiner && (equals(p, p->next) || area(p->prev, p, p->next) == 0)) {
      removeNode(p);
      p = end = p->prev;
      if (p == p->next) break;
      again = true;
    } else {
      p = p->next;
    }
  } while (again || p != end);
  return end;
}

// (the ear slicing loop)
void earcutLinked(EarNode* start, Triangles& triangles, int dim, double minX, double minY, double invSize, int pass) {
  if (!start) return;
  EarNode* ear = start;
  // (nodes interlinked in z-order)
  if (!pass && truthy(invSize)) indexCurve(ear, minX, minY, invSize);
  EarNode* stop = ear;
  // (ears sliced one by one)
  while (ear->prev != ear->next) {
    EarNode* const prev = ear->prev;
    EarNode* const next = ear->next;
    if (truthy(invSize) ? isEarHashed(ear, minX, minY, invSize) : isEar(ear)) {
      triangles.push_back(prev->i);
      triangles.push_back(ear->i);
      triangles.push_back(next->i);
      removeNode(ear);
      // (skipping the next vertex leaves fewer slivers)
      ear = next->next;
      stop = next->next;
      continue;
    }
    ear = next;
    // (round the whole polygon without an ear)
    if (ear == stop) {
      // (filter the points and try again)
      if (!pass) {
        earcutLinked(filterPoints(ear), triangles, dim, minX, minY, invSize, 1);
        // (then cure small self-intersections locally)
      } else if (pass == 1) {
        earcutLinked(cureLocalIntersections(filterPoints(ear), triangles), triangles, dim, minX, minY, invSize, 2);
        // (and last, split the polygon in two)
      } else if (pass == 2) {
        splitEarcut(ear, triangles, dim, minX, minY, invSize);
      }
      break;
    }
  }
}

bool isEar(const EarNode* ear) {
  const EarNode* a = ear->prev;
  const EarNode* b = ear;
  const EarNode* c = ear->next;
  // (reflex: not an ear)
  if (area(a, b, c) >= 0) return false;
  // (and no other point inside it)
  const double ax = a->x, bx = b->x, cx = c->x, ay = a->y, by = b->y, cy = c->y;
  const double x0 = js::min(ax, bx, cx), y0 = js::min(ay, by, cy), x1 = js::max(ax, bx, cx), y1 = js::max(ay, by, cy);
  const EarNode* p = c->next;
  while (p != a) {
    if (p->x >= x0 && p->x <= x1 && p->y >= y0 && p->y <= y1 && pointInTriangleExceptFirst(ax, ay, bx, by, cx, cy, p->x, p->y) && area(p->prev, p, p->next) >= 0) return false;
    p = p->next;
  }
  return true;
}

bool isEarHashed(const EarNode* ear, double minX, double minY, double invSize) {
  const EarNode* a = ear->prev;
  const EarNode* b = ear;
  const EarNode* c = ear->next;
  if (area(a, b, c) >= 0) return false;
  const double ax = a->x, bx = b->x, cx = c->x, ay = a->y, by = b->y, cy = c->y;
  const double x0 = js::min(ax, bx, cx), y0 = js::min(ay, by, cy), x1 = js::max(ax, bx, cx), y1 = js::max(ay, by, cy);
  // (the z-order range of the triangle's bounds)
  const std::int32_t minZ = zOrder(x0, y0, minX, minY, invSize), maxZ = zOrder(x1, y1, minX, minY, invSize);
  const EarNode* p = ear->prevZ;
  const EarNode* n = ear->nextZ;
  // (points inside, looked for both ways)
  while (p && p->z >= minZ && n && n->z <= maxZ) {
    if (p->x >= x0 && p->x <= x1 && p->y >= y0 && p->y <= y1 && p != a && p != c && pointInTriangleExceptFirst(ax, ay, bx, by, cx, cy, p->x, p->y) && area(p->prev, p, p->next) >= 0) return false;
    p = p->prevZ;
    if (n->x >= x0 && n->x <= x1 && n->y >= y0 && n->y <= y1 && n != a && n != c && pointInTriangleExceptFirst(ax, ay, bx, by, cx, cy, n->x, n->y) && area(n->prev, n, n->next) >= 0) return false;
    n = n->nextZ;
  }
  // (the rest in decreasing z-order)
  while (p && p->z >= minZ) {
    if (p->x >= x0 && p->x <= x1 && p->y >= y0 && p->y <= y1 && p != a && p != c && pointInTriangleExceptFirst(ax, ay, bx, by, cx, cy, p->x, p->y) && area(p->prev, p, p->next) >= 0) return false;
    p = p->prevZ;
  }
  // (and in increasing z-order)
  while (n && n->z <= maxZ) {
    if (n->x >= x0 && n->x <= x1 && n->y >= y0 && n->y <= y1 && n != a && n != c && pointInTriangleExceptFirst(ax, ay, bx, by, cx, cy, n->x, n->y) && area(n->prev, n, n->next) >= 0) return false;
    n = n->nextZ;
  }
  return true;
}

// (small local self-intersections cured)
EarNode* cureLocalIntersections(EarNode* start, Triangles& triangles) {
  EarNode* p = start;
  do {
    EarNode* const a = p->prev;
    EarNode* const b = p->next->next;
    if (!equals(a, b) && intersects(a, p, p->next, b) && locallyInside(a, b) && locallyInside(b, a)) {
      triangles.push_back(a->i);
      triangles.push_back(p->i);
      triangles.push_back(b->i);
      // (the two nodes removed)
      removeNode(p);
      removeNode(p->next);
      p = start = b;
    }
    p = p->next;
  } while (p != start);
  return filterPoints(p);
}

// (split by a valid diagonal, and each half triangulated)
void splitEarcut(EarNode* start, Triangles& triangles, int dim, double minX, double minY, double invSize) {
  EarNode* a = start;
  do {
    EarNode* b = a->next->next;
    while (b != a->prev) {
      if (a->i != b->i && isValidDiagonal(a, b)) {
        EarNode* c = splitPolygon(a, b);
        // (collinear points around the cuts filtered)
        EarNode* a2 = filterPoints(a, a->next);
        c = filterPoints(c, c->next);
        earcutLinked(a2, triangles, dim, minX, minY, invSize, 0);
        earcutLinked(c, triangles, dim, minX, minY, invSize, 0);
        return;
      }
      b = b->next;
    }
    a = a->next;
  } while (a != start);
}

double compareXYSlope(const EarNode* a, const EarNode* b) {
  double result = a->x - b->x;
  // (holes whose leftmost points meet go counterclockwise, so the bridge found to the outer shell is the point they meet at)
  if (result == 0) {
    result = a->y - b->y;
    if (result == 0) {
      const double aSlope = (a->next->y - a->y) / (a->next->x - a->x);
      const double bSlope = (b->next->y - b->y) / (b->next->x - b->x);
      result = aSlope - bSlope;
    }
  }
  return result;
}

// (every hole linked into the outer ring: one ring, no holes)
EarNode* eliminateHoles(Data data, Data holeIndices, EarNode* outerNode, int dim) {
  std::vector<EarNode*> queue;
  for (std::size_t i = 0, len = holeIndices.size(); i < len; i++) {
    const int start = static_cast<int>(holeIndices[i]) * dim;
    const int end = i < len - 1 ? static_cast<int>(holeIndices[i + 1]) * dim : static_cast<int>(data.size());
    EarNode* list = linkedList(data, start, end, dim, false);
    if (list == list->next) list->steiner = true;
    queue.push_back(getLeftmost(list));
  }
  std::stable_sort(queue.begin(), queue.end(), [](const EarNode* a, const EarNode* b) { return compareXYSlope(a, b) < 0; });
  // (left to right)
  for (EarNode* hole : queue) outerNode = eliminateHole(hole, outerNode);
  return outerNode;
}

// (a bridge from the hole to the outer ring, linked)
EarNode* eliminateHole(EarNode* hole, EarNode* outerNode) {
  EarNode* bridge = findHoleBridge(hole, outerNode);
  if (!bridge) return outerNode;
  EarNode* bridgeReverse = splitPolygon(bridge, hole);
  // (collinear points around the cuts filtered)
  filterPoints(bridgeReverse, bridgeReverse->next);
  return filterPoints(bridge, bridge->next);
}

// (David Eberly's hole bridge)
EarNode* findHoleBridge(EarNode* hole, EarNode* outerNode) {
  EarNode* p = outerNode;
  const double hx = hole->x;
  const double hy = hole->y;
  double qx = -kInf;
  EarNode* m = nullptr;
  // (a segment hit by a ray left from the hole's leftmost point; its endpoint with the lesser x is the candidate, unless the ray
  // meets a vertex)
  if (equals(hole, p)) return p;
  do {
    if (equals(hole, p->next)) return p->next;
    else if (hy <= p->y && hy >= p->next->y && p->next->y != p->y) {
      const double x = p->x + (hy - p->y) * (p->next->x - p->x) / (p->next->y - p->y);
      if (x <= hx && x > qx) {
        qx = x;
        m = p->x < p->next->x ? p : p->next;
        // (the hole touches the segment: its leftmost endpoint)
        if (x == hx) return m;
      }
    }
    p = p->next;
  } while (p != outerNode);
  if (!m) return nullptr;
  // (no points inside the triangle of hole point, hit and endpoint: a valid bridge; else the point at the least angle to the ray)
  const EarNode* stop = m;
  const double mx = m->x;
  const double my = m->y;
  double tanMin = kInf;
  p = m;
  do {
    if (hx >= p->x && p->x >= mx && hx != p->x && pointInTriangle(hy < my ? hx : qx, hy, mx, my, hy < my ? qx : hx, hy, p->x, p->y)) {
      const double tan = std::fabs(hy - p->y) / (hx - p->x);
      if (locallyInside(p, hole) && (tan < tanMin || (tan == tanMin && (p->x > m->x || (p->x == m->x && sectorContainsSector(m, p)))))) {
        m = p;
        tanMin = tan;
      }
    }
    p = p->next;
  } while (p != stop);
  return m;
}

// (whether m's sector holds p's)
bool sectorContainsSector(const EarNode* m, const EarNode* p) { return area(m->prev, m, p->prev) < 0 && area(p->next, m, m->next) < 0; }

// (nodes interlinked in z-order)
void indexCurve(EarNode* start, double minX, double minY, double invSize) {
  EarNode* p = start;
  do {
    if (p->z == 0) p->z = zOrder(p->x, p->y, minX, minY, invSize);
    p->prevZ = p->prev;
    p->nextZ = p->next;
    p = p->next;
  } while (p != start);
  p->prevZ->nextZ = nullptr;
  p->prevZ = nullptr;
  sortLinked(p);
}

// (Simon Tatham's linked list merge sort)
EarNode* sortLinked(EarNode* list) {
  int numMerges;
  int inSize = 1;
  do {
    EarNode* p = list;
    EarNode* e;
    list = nullptr;
    EarNode* tail = nullptr;
    numMerges = 0;
    while (p) {
      numMerges++;
      EarNode* q = p;
      int pSize = 0;
      for (int i = 0; i < inSize; i++) {
        pSize++;
        q = q->nextZ;
        if (!q) break;
      }
      int qSize = inSize;
      while (pSize > 0 || (qSize > 0 && q)) {
        if (pSize != 0 && (qSize == 0 || !q || p->z <= q->z)) {
          e = p;
          p = p->nextZ;
          pSize--;
        } else {
          e = q;
          q = q->nextZ;
          qSize--;
        }
        if (tail) tail->nextZ = e;
        else list = e;
        e->prevZ = tail;
        tail = e;
      }
      p = q;
    }
    tail->nextZ = nullptr;
    inSize *= 2;
  } while (numMerges > 1);
  return list;
}

// (a JS `<<`: on 32 bits, wrapping)
std::int32_t shl(std::int32_t x, int n) { return static_cast<std::int32_t>(static_cast<std::uint32_t>(x) << n); }

// (the z-order of a point, from its offset over the bounds' longer side)
std::int32_t zOrder(double x_, double y_, double minX, double minY, double invSize) {
  // (into non-negative 15-bit integers)
  std::int32_t x = to_int32((x_ - minX) * invSize);
  std::int32_t y = to_int32((y_ - minY) * invSize);
  x = (x | shl(x, 8)) & 0x00FF00FF;
  x = (x | shl(x, 4)) & 0x0F0F0F0F;
  x = (x | shl(x, 2)) & 0x33333333;
  x = (x | shl(x, 1)) & 0x55555555;
  y = (y | shl(y, 8)) & 0x00FF00FF;
  y = (y | shl(y, 4)) & 0x0F0F0F0F;
  y = (y | shl(y, 2)) & 0x33333333;
  y = (y | shl(y, 1)) & 0x55555555;
  return x | shl(y, 1);
}

// (a ring's leftmost node)
EarNode* getLeftmost(EarNode* start) {
  EarNode* p = start;
  EarNode* leftmost = start;
  do {
    if (p->x < leftmost->x || (p->x == leftmost->x && p->y < leftmost->y)) leftmost = p;
    p = p->next;
  } while (p != start);
  return leftmost;
}

// (whether a point lies in a convex triangle)
bool pointInTriangle(double ax, double ay, double bx, double by, double cx, double cy, double px, double py) {
  return (cx - px) * (ay - py) >= (ax - px) * (cy - py) && (ax - px) * (by - py) >= (bx - px) * (ay - py) && (bx - px) * (cy - py) >= (cx - px) * (by - py);
}
// (the same, but false at the triangle's first point)
bool pointInTriangleExceptFirst(double ax, double ay, double bx, double by, double cx, double cy, double px, double py) { return !(ax == px && ay == py) && pointInTriangle(ax, ay, bx, by, cx, cy, px, py); }

// (whether a diagonal lies inside the polygon)
bool isValidDiagonal(const EarNode* a, const EarNode* b) {
  return a->next->i != b->i && a->prev->i != b->i && !intersectsPolygon(a, b) &&  // (crosses no other edge)
         ((locallyInside(a, b) && locallyInside(b, a) && middleInside(a, b) &&    // (locally visible)
           (truthy(area(a->prev, a, b->prev)) || truthy(area(a, b->prev, b)))) ||  // (no opposite-facing sectors)
          (equals(a, b) && area(a->prev, a, a->next) > 0 && area(b->prev, b, b->next) > 0));  // (the zero-length case)
}

// (a triangle's signed area)
double area(const EarNode* p, const EarNode* q, const EarNode* r) { return (q->y - p->y) * (r->x - q->x) - (q->x - p->x) * (r->y - q->y); }
bool equals(const EarNode* p1, const EarNode* p2) { return p1->x == p2->x && p1->y == p2->y; }

// (whether two segments cross)
bool intersects(const EarNode* p1, const EarNode* q1, const EarNode* p2, const EarNode* q2) {
  const int o1 = sign(area(p1, q1, p2));
  const int o2 = sign(area(p1, q1, q2));
  const int o3 = sign(area(p2, q2, p1));
  const int o4 = sign(area(p2, q2, q1));
  // (the general case)
  if (o1 != o2 && o3 != o4) return true;
  if (o1 == 0 && onSegment(p1, p2, q1)) return true;  // (p2 on p1q1)
  if (o2 == 0 && onSegment(p1, q2, q1)) return true;  // (q2 on p1q1)
  if (o3 == 0 && onSegment(p2, p1, q2)) return true;  // (p1 on p2q2)
  if (o4 == 0 && onSegment(p2, q1, q2)) return true;  // (q1 on p2q2)
  return false;
}
// (for collinear p, q, r: whether q lies on pr)
bool onSegment(const EarNode* p, const EarNode* q, const EarNode* r) { return q->x <= js::max(p->x, r->x) && q->x >= js::min(p->x, r->x) && q->y <= js::max(p->y, r->y) && q->y >= js::min(p->y, r->y); }
int sign(double num) { return num > 0 ? 1 : num < 0 ? -1 : 0; }

// (whether a diagonal crosses any of the polygon's edges)
bool intersectsPolygon(const EarNode* a, const EarNode* b) {
  const EarNode* p = a;
  do {
    if (p->i != a->i && p->next->i != a->i && p->i != b->i && p->next->i != b->i && intersects(p, p->next, a, b)) return true;
    p = p->next;
  } while (p != a);
  return false;
}
// (whether a diagonal is locally inside)
bool locallyInside(const EarNode* a, const EarNode* b) { return area(a->prev, a, a->next) < 0 ? area(a, b, a->next) >= 0 && area(a, a->prev, b) >= 0 : area(a, b, a->prev) < 0 || area(a, a->next, b) < 0; }
// (whether a diagonal's midpoint is inside)
bool middleInside(const EarNode* a, const EarNode* b) {
  const EarNode* p = a;
  bool inside = false;
  const double px = (a->x + b->x) / 2;
  const double py = (a->y + b->y) / 2;
  do {
    if (((p->y > py) != (p->next->y > py)) && p->next->y != p->y && (px < (p->next->x - p->x) * (py - p->y) / (p->next->y - p->y) + p->x)) inside = !inside;
    p = p->next;
  } while (p != a);
  return inside;
}

// (a bridge between two vertices: one ring split in two, or a hole merged into the outer ring)
EarNode* splitPolygon(EarNode* a, EarNode* b) {
  EarNode* a2 = createNode(a->i, a->x, a->y);
  EarNode* b2 = createNode(b->i, b->x, b->y);
  EarNode* an = a->next;
  EarNode* bp = b->prev;
  a->next = b;
  b->prev = a;
  a2->next = an;
  an->prev = a2;
  b2->next = a2;
  a2->prev = b2;
  bp->next = b2;
  b2->prev = bp;
  return b2;
}
// (a node, linked after last if there is one)
EarNode* insertNode(int i, double x, double y, EarNode* last) {
  EarNode* p = createNode(i, x, y);
  if (!last) {
    p->prev = p;
    p->next = p;
  } else {
    p->next = last->next;
    p->prev = last;
    last->next->prev = p;
    last->next = p;
  }
  return p;
}
void removeNode(EarNode* p) {
  p->next->prev = p->prev;
  p->prev->next = p->next;
  if (p->prevZ) p->prevZ->nextZ = p->nextZ;
  if (p->nextZ) p->nextZ->prevZ = p->prevZ;
}
EarNode* createNode(int i, double x, double y) {
  arena_->push_back(EarNode{i, x, y});
  return &arena_->back();
}
double signedArea(Data data, int start, int end, int dim) {
  double sum = 0;
  for (int i = start, j = end - dim; i < end; i += dim) {
    sum += (data[j] - data[i]) * (data[i + 1] + data[j + 1]);
    j = i;
  }
  return sum;
}

void removeDupEndPts(std::vector<Vector2>& points) {
  const std::size_t l = points.size();
  if (l > 2 && points[l - 1].equals(points[0])) points.pop_back();
}
void addContour(std::vector<double>& vertices, std::span<const Vector2> contour) {
  for (const Vector2& p : contour) {
    vertices.push_back(p.x);
    vertices.push_back(p.y);
  }
}

}  // namespace

std::vector<double> earcut(std::span<const double> data, std::span<const double> holeIndices, int dim) {
  std::deque<EarNode> arena;
  arena_ = &arena;
  const bool hasHoles = !holeIndices.empty();
  const int outerLen = hasHoles ? static_cast<int>(holeIndices[0]) * dim : static_cast<int>(data.size());
  EarNode* outerNode = linkedList(data, 0, outerLen, dim, true);
  std::vector<double> triangles;
  if (!outerNode || outerNode->next == outerNode->prev) return triangles;
  // (invSize 0 is earcut's undefined: no z-order hashing)
  double minX = 0, minY = 0, invSize = 0;
  if (hasHoles) outerNode = eliminateHoles(data, holeIndices, outerNode, dim);
  // (not too simple: hash by z-order later, over the polygon's bounds)
  if (static_cast<int>(data.size()) > 80 * dim) {
    minX = kInf;
    minY = kInf;
    double maxX = -kInf;
    double maxY = -kInf;
    for (int i = dim; i < outerLen; i += dim) {
      const double x = data[i];
      const double y = data[i + 1];
      if (x < minX) minX = x;
      if (y < minY) minY = y;
      if (x > maxX) maxX = x;
      if (y > maxY) maxY = y;
    }
    // (minX, minY and invSize turn coordinates into integers for the z-order)
    invSize = js::max(maxX - minX, maxY - minY);
    invSize = invSize != 0 ? 32767 / invSize : 0;
  }
  earcutLinked(outerNode, triangles, dim, minX, minY, invSize, 0);
  return triangles;
}

double earcutDeviation(std::span<const double> data, std::span<const double> holeIndices, int dim, std::span<const double> triangles) {
  const bool hasHoles = !holeIndices.empty();
  const int outerLen = hasHoles ? static_cast<int>(holeIndices[0]) * dim : static_cast<int>(data.size());
  double polygonArea = std::fabs(signedArea(data, 0, outerLen, dim));
  if (hasHoles) {
    for (std::size_t i = 0, len = holeIndices.size(); i < len; i++) {
      const int start = static_cast<int>(holeIndices[i]) * dim;
      const int end = i < len - 1 ? static_cast<int>(holeIndices[i + 1]) * dim : static_cast<int>(data.size());
      polygonArea -= std::fabs(signedArea(data, start, end, dim));
    }
  }
  double trianglesArea = 0;
  for (std::size_t i = 0; i < triangles.size(); i += 3) {
    const int a = static_cast<int>(triangles[i]) * dim;
    const int b = static_cast<int>(triangles[i + 1]) * dim;
    const int c = static_cast<int>(triangles[i + 2]) * dim;
    trianglesArea += std::fabs((data[a] - data[c]) * (data[b + 1] - data[a + 1]) - (data[a] - data[b]) * (data[c + 1] - data[a + 1]));
  }
  return polygonArea == 0 && trianglesArea == 0 ? 0 : std::fabs((trianglesArea - polygonArea) / polygonArea);
}

namespace shapeUtils {
double area(std::span<const Vector2> contour) {
  const int n = static_cast<int>(contour.size());
  double a = 0.0;
  for (int p = n - 1, q = 0; q < n; p = q++) a += contour[p].x * contour[q].y - contour[q].x * contour[p].y;
  return a * 0.5;
}
bool isClockWise(std::span<const Vector2> pts) { return area(pts) < 0; }
std::vector<std::array<double, 3>> triangulateShape(std::vector<Vector2>& contour, std::vector<std::vector<Vector2>>& holes) {
  // (flat [x0, y0, x1, y1, ...], where each hole starts, and the triangles)
  std::vector<double> vertices, holeIndices;
  std::vector<std::array<double, 3>> faces;
  removeDupEndPts(contour);
  addContour(vertices, contour);
  std::size_t holeIndex = contour.size();
  for (auto& hole : holes) removeDupEndPts(hole);
  for (const auto& hole : holes) {
    holeIndices.push_back(static_cast<double>(holeIndex));
    holeIndex += hole.size();
    addContour(vertices, hole);
  }
  const std::vector<double> triangles = earcut(vertices, holeIndices);
  for (std::size_t i = 0; i + 2 < triangles.size(); i += 3) faces.push_back({triangles[i], triangles[i + 1], triangles[i + 2]});
  return faces;
}
}  // namespace shapeUtils

}  // namespace keel::lit
