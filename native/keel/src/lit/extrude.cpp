// extrude: packages/lit/src/geometry/extrude.ts (r180, MIT, see packages/lit/NOTICE).
#include <algorithm>
#include <cmath>

#include "keel/lit_geometry.hpp"

namespace keel::lit {
namespace {

struct WorldUVGenerator final : UVGenerator {
  std::vector<Vector2> generateTopUV(const Geometry&, std::span<const double> vertices, int indexA, int indexB, int indexC) const override {
    const double a_x = vertices[indexA * 3];
    const double a_y = vertices[indexA * 3 + 1];
    const double b_x = vertices[indexB * 3];
    const double b_y = vertices[indexB * 3 + 1];
    const double c_x = vertices[indexC * 3];
    const double c_y = vertices[indexC * 3 + 1];
    return {Vector2(a_x, a_y), Vector2(b_x, b_y), Vector2(c_x, c_y)};
  }
  std::vector<Vector2> generateSideWallUV(const Geometry&, std::span<const double> vertices, int indexA, int indexB, int indexC, int indexD) const override {
    const double a_x = vertices[indexA * 3];
    const double a_y = vertices[indexA * 3 + 1];
    const double a_z = vertices[indexA * 3 + 2];
    const double b_x = vertices[indexB * 3];
    const double b_y = vertices[indexB * 3 + 1];
    const double b_z = vertices[indexB * 3 + 2];
    const double c_x = vertices[indexC * 3];
    const double c_y = vertices[indexC * 3 + 1];
    const double c_z = vertices[indexC * 3 + 2];
    const double d_x = vertices[indexD * 3];
    const double d_y = vertices[indexD * 3 + 1];
    const double d_z = vertices[indexD * 3 + 2];
    if (std::fabs(a_y - b_y) < std::fabs(a_x - b_x)) return {Vector2(a_x, 1 - a_z), Vector2(b_x, 1 - b_z), Vector2(c_x, 1 - c_z), Vector2(d_x, 1 - d_z)};
    return {Vector2(a_y, 1 - a_z), Vector2(b_y, 1 - b_z), Vector2(c_y, 1 - c_z), Vector2(d_y, 1 - d_z)};
  }
};

// (Math.sign compared with ===: NaN equals nothing, and -0 equals +0)
double js_sign(double x) { return x > 0 ? 1 : x < 0 ? -1 : x; }

// (points closer than a threshold, scaled to their size, merged)
void mergeOverlappingPoints(std::vector<Vector2>& points) {
  if (points.empty()) return;
  const double THRESHOLD = 1e-10;
  const double THRESHOLD_SQ = THRESHOLD * THRESHOLD;
  Vector2 prevPos = points[0];
  for (int i = 1; i <= static_cast<int>(points.size()); i++) {
    const int currentIndex = i % static_cast<int>(points.size());
    const Vector2 currentPos = points[currentIndex];
    const double dx = currentPos.x - prevPos.x;
    const double dy = currentPos.y - prevPos.y;
    const double distSq = dx * dx + dy * dy;
    const double scalingFactorSqrt = js::max(js::max(std::fabs(currentPos.x), std::fabs(currentPos.y), std::fabs(prevPos.x)), std::fabs(prevPos.y));
    const double thresholdSqScaled = THRESHOLD_SQ * scalingFactorSqrt * scalingFactorSqrt;
    if (distSq <= thresholdSqScaled) {
      points.erase(points.begin() + currentIndex);
      i--;
      continue;
    }
    prevPos = currentPos;
  }
}

Vector2 scalePt2(const Vector2& pt, const Vector2& vec, double size) { return pt.clone().addScaledVector(vec, size); }

// (where a point moves to bevel: inward along the bisector of its two edges)
Vector2 getBevelVec(const Vector2& inPt, const Vector2& inPrev, const Vector2& inNext) {
  // (the translation, and how much to shrink it)
  double v_trans_x, v_trans_y, shrink_by;
  // (the edges in and out; their cross product tells collinear)
  const double v_prev_x = inPt.x - inPrev.x, v_prev_y = inPt.y - inPrev.y;
  const double v_next_x = inNext.x - inPt.x, v_next_y = inNext.y - inPt.y;
  const double v_prev_lensq = (v_prev_x * v_prev_x + v_prev_y * v_prev_y);
  const double collinear0 = (v_prev_x * v_next_y - v_prev_y * v_next_x);
  if (std::fabs(collinear0) > kEpsilon) {
    // (not collinear: the edges, shifted left, meet at the new point)
    const double v_prev_len = std::sqrt(v_prev_lensq);
    const double v_next_len = std::sqrt(v_next_x * v_next_x + v_next_y * v_next_y);
    const double ptPrevShift_x = (inPrev.x - v_prev_y / v_prev_len);
    const double ptPrevShift_y = (inPrev.y + v_prev_x / v_prev_len);
    const double ptNextShift_x = (inNext.x - v_next_y / v_next_len);
    const double ptNextShift_y = (inNext.y + v_next_x / v_next_len);
    const double sf = ((ptNextShift_x - ptPrevShift_x) * v_next_y - (ptNextShift_y - ptPrevShift_y) * v_next_x) / (v_prev_x * v_next_y - v_prev_y * v_next_x);
    v_trans_x = (ptPrevShift_x + v_prev_x * sf - inPt.x);
    v_trans_y = (ptPrevShift_y + v_prev_y * sf - inPt.y);
    // (short enough: not normalized)
    const double v_trans_lensq = (v_trans_x * v_trans_x + v_trans_y * v_trans_y);
    if (v_trans_lensq <= 2) return Vector2(v_trans_x, v_trans_y);
    shrink_by = std::sqrt(v_trans_lensq / 2);
  } else {
    // (collinear or folded back)
    bool direction_eq = false;  // (assume opposite)
    if (v_prev_x > kEpsilon) {
      if (v_next_x > kEpsilon) direction_eq = true;
    } else {
      if (v_prev_x < -kEpsilon) {
        if (v_next_x < -kEpsilon) direction_eq = true;
      } else {
        if (js_sign(v_prev_y) == js_sign(v_next_y)) direction_eq = true;
      }
    }
    if (direction_eq) {
      // (same direction: perpendicular to it)
      v_trans_x = -v_prev_y;
      v_trans_y = v_prev_x;
      shrink_by = std::sqrt(v_prev_lensq);
    } else {
      // (opposite: along it)
      v_trans_x = v_prev_x;
      v_trans_y = v_prev_y;
      shrink_by = std::sqrt(v_prev_lensq / 2);
    }
  }
  return Vector2(v_trans_x / shrink_by, v_trans_y / shrink_by);
}

std::vector<Vector2> movementsOf(const std::vector<Vector2>& ring) {
  std::vector<Vector2> movements(ring.size());
  for (int i = 0, il = static_cast<int>(ring.size()), j = il - 1, k = i + 1; i < il; i++, j++, k++) {
    if (j == il) j = 0;
    if (k == il) k = 0;
    movements[i] = getBevelVec(ring[i], ring[j], ring[k]);
  }
  return movements;
}

void addShape(GeneratedGeometry& scope, Shape& shape_, const ExtrudeOptions& options, std::vector<double>& verticesArray, std::vector<double>& uvArray) {
  std::vector<double> placeholder;

  // (options)
  const int curveSegments = static_cast<int>(options.curveSegments.value_or(12));
  const int steps = static_cast<int>(options.steps.value_or(1));
  const double depth = options.depth.value_or(1);
  bool bevelEnabled = options.bevelEnabled.value_or(true);
  double bevelThickness = options.bevelThickness.value_or(0.2);
  double bevelSize = options.bevelSize ? *options.bevelSize : bevelThickness - 0.1;
  double bevelOffset = options.bevelOffset.value_or(0);
  int bevelSegments = static_cast<int>(options.bevelSegments.value_or(3));
  const Curve3Ptr& extrudePath = options.extrudePath;
  const UVGenerator& uvgen = options.uvGenerator ? *options.uvGenerator : worldUVGenerator();

  std::vector<Vector3> extrudePts;
  bool extrudeByPath = false;
  FrenetFrames splineTube;
  Vector3 binormal, normal, position2;
  if (extrudePath) {
    extrudePts = extrudePath->getSpacedPoints(steps);
    extrudeByPath = true;
    // (no bevels along a path)
    bevelEnabled = false;
    // (the path's frames: tangents, normals, binormals)
    splineTube = computeFrenetFrames(*extrudePath, steps, false);
  }

  // (no bevel: none of its parameters)
  if (!bevelEnabled) {
    bevelSegments = 0;
    bevelThickness = 0;
    bevelSize = 0;
    bevelOffset = 0;
  }

  // (the shape's points)
  ShapePoints shapePoints = shape_.extractPoints(curveSegments);
  std::vector<Vector2>& contour = shapePoints.shape;
  std::vector<std::vector<Vector2>>& holes = shapePoints.holes;
  const bool reverse = !shapeUtils::isClockWise(contour);
  if (reverse) {
    std::reverse(contour.begin(), contour.end());
    // (holes the other way round from the outline)
    for (auto& ahole : holes) {
      if (shapeUtils::isClockWise(ahole)) std::reverse(ahole.begin(), ahole.end());
    }
  }
  mergeOverlappingPoints(contour);
  for (auto& hole : holes) mergeOverlappingPoints(hole);
  const int numHoles = static_cast<int>(holes.size());

  // (vertices holds every point, contour only the outline's. With no holes in the TS they are one array, and triangulating drops a
  // repeated end from both; merging has already removed any, so a copy can't differ)
  std::vector<Vector2> vertices = contour;
  for (const auto& ahole : holes) vertices.insert(vertices.end(), ahole.begin(), ahole.end());
  const int vlen = static_cast<int>(vertices.size());

  const std::vector<Vector2> contourMovements = movementsOf(contour);
  std::vector<std::vector<Vector2>> holesMovements;
  std::vector<Vector2> verticesMovements = contourMovements;
  for (const auto& ahole : holes) {
    std::vector<Vector2> oneHoleMovements = movementsOf(ahole);
    verticesMovements.insert(verticesMovements.end(), oneHoleMovements.begin(), oneHoleMovements.end());
    holesMovements.push_back(std::move(oneHoleMovements));
  }

  const auto v = [&](double x, double y, double z) {
    placeholder.push_back(x);
    placeholder.push_back(y);
    placeholder.push_back(z);
  };
  const auto addVertex = [&](int index) {
    verticesArray.push_back(placeholder[index * 3 + 0]);
    verticesArray.push_back(placeholder[index * 3 + 1]);
    verticesArray.push_back(placeholder[index * 3 + 2]);
  };
  const auto addUV = [&](const Vector2& vector2) {
    uvArray.push_back(vector2.x);
    uvArray.push_back(vector2.y);
  };
  const auto f3 = [&](int a, int b, int c) {
    addVertex(a);
    addVertex(b);
    addVertex(c);
    const int nextIndex = static_cast<int>(verticesArray.size()) / 3;
    const auto uvs = uvgen.generateTopUV(scope, verticesArray, nextIndex - 3, nextIndex - 2, nextIndex - 1);
    addUV(uvs[0]);
    addUV(uvs[1]);
    addUV(uvs[2]);
  };
  const auto f4 = [&](int a, int b, int c, int d) {
    addVertex(a);
    addVertex(b);
    addVertex(d);
    addVertex(b);
    addVertex(c);
    addVertex(d);
    const int nextIndex = static_cast<int>(verticesArray.size()) / 3;
    const auto uvs = uvgen.generateSideWallUV(scope, verticesArray, nextIndex - 6, nextIndex - 3, nextIndex - 2, nextIndex - 1);
    addUV(uvs[0]);
    addUV(uvs[1]);
    addUV(uvs[3]);
    addUV(uvs[1]);
    addUV(uvs[2]);
    addUV(uvs[3]);
  };

  std::vector<std::array<double, 3>> faces;
  if (bevelSegments == 0) {
    faces = shapeUtils::triangulateShape(contour, holes);
  } else {
    std::vector<Vector2> contractedContourVertices;
    std::vector<std::vector<Vector2>> expandedHoleVertices;
    // (the front bevel's layers, and the cap triangulated from its first)
    for (int b = 0; b < bevelSegments; b++) {
      const double t = static_cast<double>(b) / bevelSegments;
      const double z = bevelThickness * jsmath::cos(t * kPI / 2);
      const double bs = bevelSize * jsmath::sin(t * kPI / 2) + bevelOffset;
      // (the outline contracted)
      for (std::size_t i = 0; i < contour.size(); i++) {
        const Vector2 vert = scalePt2(contour[i], contourMovements[i], bs);
        v(vert.x, vert.y, -z);
        if (t == 0) contractedContourVertices.push_back(vert);
      }
      // (the holes expanded)
      for (int h = 0; h < numHoles; h++) {
        const auto& ahole = holes[h];
        const auto& oneHoleMovements = holesMovements[h];
        std::vector<Vector2> oneHoleVertices;
        for (std::size_t i = 0; i < ahole.size(); i++) {
          const Vector2 vert = scalePt2(ahole[i], oneHoleMovements[i], bs);
          v(vert.x, vert.y, -z);
          if (t == 0) oneHoleVertices.push_back(vert);
        }
        if (t == 0) expandedHoleVertices.push_back(std::move(oneHoleVertices));
      }
    }
    faces = shapeUtils::triangulateShape(contractedContourVertices, expandedHoleVertices);
  }

  const int flen = static_cast<int>(faces.size());
  const double bs = bevelSize + bevelOffset;

  // (the back cap's layer)
  for (int i = 0; i < vlen; i++) {
    const Vector2 vert = bevelEnabled ? scalePt2(vertices[i], verticesMovements[i], bs) : vertices[i];
    if (!extrudeByPath) {
      v(vert.x, vert.y, 0);
    } else {
      normal.copy(splineTube.normals[0]).multiplyScalar(vert.x);
      binormal.copy(splineTube.binormals[0]).multiplyScalar(vert.y);
      position2.copy(extrudePts[0]).add(normal).add(binormal);
      v(position2.x, position2.y, position2.z);
    }
  }

  // (the steps' layers)
  for (int s = 1; s <= steps; s++) {
    for (int i = 0; i < vlen; i++) {
      const Vector2 vert = bevelEnabled ? scalePt2(vertices[i], verticesMovements[i], bs) : vertices[i];
      if (!extrudeByPath) {
        v(vert.x, vert.y, depth / steps * s);
      } else {
        normal.copy(splineTube.normals[s]).multiplyScalar(vert.x);
        binormal.copy(splineTube.binormals[s]).multiplyScalar(vert.y);
        position2.copy(extrudePts[s]).add(normal).add(binormal);
        v(position2.x, position2.y, position2.z);
      }
    }
  }

  // (the far bevel's layers)
  for (int b = bevelSegments - 1; b >= 0; b--) {
    const double t = static_cast<double>(b) / bevelSegments;
    const double z = bevelThickness * jsmath::cos(t * kPI / 2);
    const double bs2 = bevelSize * jsmath::sin(t * kPI / 2) + bevelOffset;
    // (the outline contracted)
    for (std::size_t i = 0; i < contour.size(); i++) {
      const Vector2 vert = scalePt2(contour[i], contourMovements[i], bs2);
      v(vert.x, vert.y, depth + z);
    }
    // (the holes expanded)
    for (std::size_t h = 0; h < holes.size(); h++) {
      const auto& ahole = holes[h];
      const auto& oneHoleMovements = holesMovements[h];
      for (std::size_t i = 0; i < ahole.size(); i++) {
        const Vector2 vert = scalePt2(ahole[i], oneHoleMovements[i], bs2);
        if (!extrudeByPath) {
          v(vert.x, vert.y, depth + z);
        } else {
          v(vert.x, vert.y + extrudePts[steps - 1].y, extrudePts[steps - 1].x + z);
        }
      }
    }
  }

  // (faces: the lids)
  {
    const double start = static_cast<double>(verticesArray.size()) / 3;
    if (bevelEnabled) {
      // (the bottom layer, then the top: steps + bevelSegments * 2 up)
      int layer = 0;
      int offset = vlen * layer;
      for (int i = 0; i < flen; i++) {
        const auto& face = faces[i];
        f3(static_cast<int>(face[2]) + offset, static_cast<int>(face[1]) + offset, static_cast<int>(face[0]) + offset);
      }
      layer = steps + bevelSegments * 2;
      offset = vlen * layer;
      for (int i = 0; i < flen; i++) {
        const auto& face = faces[i];
        f3(static_cast<int>(face[0]) + offset, static_cast<int>(face[1]) + offset, static_cast<int>(face[2]) + offset);
      }
    } else {
      // (the bottom)
      for (int i = 0; i < flen; i++) {
        const auto& face = faces[i];
        f3(static_cast<int>(face[2]), static_cast<int>(face[1]), static_cast<int>(face[0]));
      }
      // (the top)
      for (int i = 0; i < flen; i++) {
        const auto& face = faces[i];
        f3(static_cast<int>(face[0]) + vlen * steps, static_cast<int>(face[1]) + vlen * steps, static_cast<int>(face[2]) + vlen * steps);
      }
    }
    scope.addGroup(start, static_cast<double>(verticesArray.size()) / 3 - start, 0);
  }

  // (the walls: the outline's and each hole's)
  const auto sidewalls = [&](const std::vector<Vector2>& ring, int layeroffset) {
    int i = static_cast<int>(ring.size());
    while (--i >= 0) {
      const int j = i;
      int k = i - 1;
      if (k < 0) k = static_cast<int>(ring.size()) - 1;
      for (int s = 0, sl = (steps + bevelSegments * 2); s < sl; s++) {
        const int slen1 = vlen * s;
        const int slen2 = vlen * (s + 1);
        const int a = layeroffset + j + slen1, b = layeroffset + k + slen1, c = layeroffset + k + slen2, d = layeroffset + j + slen2;
        f4(a, b, c, d);
      }
    }
  };
  {
    const double start = static_cast<double>(verticesArray.size()) / 3;
    int layeroffset = 0;
    sidewalls(contour, layeroffset);
    layeroffset += static_cast<int>(contour.size());
    for (const auto& ahole : holes) {
      sidewalls(ahole, layeroffset);
      layeroffset += static_cast<int>(ahole.size());
    }
    scope.addGroup(start, static_cast<double>(verticesArray.size()) / 3 - start, 1);
  }
}

}  // namespace

const UVGenerator& worldUVGenerator() {
  static const WorldUVGenerator g;
  return g;
}

GeneratedPtr extrude(const ShapeList& shapes, const ExtrudeOptions& options) {
  auto scope = std::make_shared<GeneratedGeometry>();
  scope->type = "extrude";
  std::vector<ShapePtr> list;
  if (const ShapePtr* one = std::get_if<ShapePtr>(&shapes)) {
    if (*one) {
      list.push_back(*one);
    } else {
      const Vector2 square[] = {Vector2(0.5, 0.5), Vector2(-0.5, 0.5), Vector2(-0.5, -0.5), Vector2(0.5, -0.5)};
      list.push_back(std::make_shared<Shape>(std::span<const Vector2>(square)));
    }
  } else {
    list = std::get<std::vector<ShapePtr>>(shapes);
  }
  std::vector<double> verticesArray, uvArray;
  for (const ShapePtr& shape_ : list) addShape(*scope, *shape_, options, verticesArray, uvArray);
  scope->setAttribute("position", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, verticesArray), 3));
  scope->setAttribute("uv", std::make_shared<Attribute>(TypedArray(ArrayKind::f32, uvArray), 2));
  scope->computeVertexNormals();
  return scope;
}

}  // namespace keel::lit
