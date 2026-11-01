// The generators: packages/lit/src/geometry (r180, MIT, see packages/lit/NOTICE), each as the TS's function; and what MOLTEN asks of
// generated results over them: named parts, one copy, plain save.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <stdexcept>

#include "keel/lit_geometry.hpp"
#include "keel/plain.hpp"

namespace keel::lit {
namespace {

using List = std::vector<double>;
void push(List& l, std::initializer_list<double> values) { l.insert(l.end(), values); }

GeneratedPtr generated(const char* type, std::vector<std::pair<std::string, double>> parameters) {
  auto g = std::make_shared<GeneratedGeometry>();
  g->type = type;
  g->parameters = std::move(parameters);
  return g;
}
AttributePtr f32(const List& l, int itemSize) { return std::make_shared<Attribute>(TypedArray(ArrayKind::f32, l), itemSize); }
void finish(Geometry& g, const List& indices, const List& vertices, const List& normals, const List& uvs) {
  g.setIndex(std::span<const double>(indices));
  g.setAttribute("position", f32(vertices, 3));
  g.setAttribute("normal", f32(normals, 3));
  g.setAttribute("uv", f32(uvs, 2));
}

enum Axis { X, Y, Z };
double& comp(Vector3& v, Axis a) { return a == X ? v.x : a == Y ? v.y : v.z; }

}  // namespace

GeneratedPtr box(double width, double height, double depth, double widthSegments, double heightSegments, double depthSegments) {
  GeneratedPtr scope = generated("box", {{"width", width}, {"height", height}, {"depth", depth}, {"widthSegments", widthSegments}, {"heightSegments", heightSegments}, {"depthSegments", depthSegments}});

  // (segments)
  widthSegments = std::floor(widthSegments);
  heightSegments = std::floor(heightSegments);
  depthSegments = std::floor(depthSegments);

  // (buffers)
  List indices, vertices, normals, uvs;
  double numberOfVertices = 0;
  double groupStart = 0;

  const auto buildPlane = [&](Axis u, Axis v, Axis w, double udir, double vdir, double width_, double height_, double depth_, double gridX, double gridY, int materialIndex) {
    const double segmentWidth = width_ / gridX;
    const double segmentHeight = height_ / gridY;
    const double widthHalf = width_ / 2;
    const double heightHalf = height_ / 2;
    const double depthHalf = depth_ / 2;
    const double gridX1 = gridX + 1;
    const double gridY1 = gridY + 1;
    double vertexCounter = 0;
    double groupCount = 0;
    Vector3 vector;

    // (vertices, normals and uvs)
    for (double iy = 0; iy < gridY1; iy++) {
      const double y = iy * segmentHeight - heightHalf;
      for (double ix = 0; ix < gridX1; ix++) {
        const double x = ix * segmentWidth - widthHalf;
        comp(vector, u) = x * udir;
        comp(vector, v) = y * vdir;
        comp(vector, w) = depthHalf;
        push(vertices, {vector.x, vector.y, vector.z});
        comp(vector, u) = 0;
        comp(vector, v) = 0;
        comp(vector, w) = depth_ > 0 ? 1 : -1;
        push(normals, {vector.x, vector.y, vector.z});
        uvs.push_back(ix / gridX);
        uvs.push_back(1 - (iy / gridY));
        vertexCounter += 1;
      }
    }

    // (two triangles a segment)
    for (double iy = 0; iy < gridY; iy++) {
      for (double ix = 0; ix < gridX; ix++) {
        const double a = numberOfVertices + ix + gridX1 * iy;
        const double b = numberOfVertices + ix + gridX1 * (iy + 1);
        const double c = numberOfVertices + (ix + 1) + gridX1 * (iy + 1);
        const double d = numberOfVertices + (ix + 1) + gridX1 * iy;
        push(indices, {a, b, d});
        push(indices, {b, c, d});
        groupCount += 6;
      }
    }

    // (a group a side, for multi-material)
    scope->addGroup(groupStart, groupCount, materialIndex);
    groupStart += groupCount;
    numberOfVertices += vertexCounter;
  };

  // (each side)
  buildPlane(Z, Y, X, -1, -1, depth, height, width, depthSegments, heightSegments, 0);    // px
  buildPlane(Z, Y, X, 1, -1, depth, height, -width, depthSegments, heightSegments, 1);    // nx
  buildPlane(X, Z, Y, 1, 1, width, depth, height, widthSegments, depthSegments, 2);       // py
  buildPlane(X, Z, Y, 1, -1, width, depth, -height, widthSegments, depthSegments, 3);     // ny
  buildPlane(X, Y, Z, 1, -1, width, height, depth, widthSegments, heightSegments, 4);     // pz
  buildPlane(X, Y, Z, -1, -1, width, height, -depth, widthSegments, heightSegments, 5);   // nz

  finish(*scope, indices, vertices, normals, uvs);
  return scope;
}

GeneratedPtr cylinder(double radiusTop, double radiusBottom, double height, double radialSegments, double heightSegments, bool openEnded, double thetaStart, double thetaLength) {
  GeneratedPtr scope = generated("cylinder", {{"radiusTop", radiusTop}, {"radiusBottom", radiusBottom}, {"height", height}, {"radialSegments", radialSegments}, {"heightSegments", heightSegments}, {"openEnded", openEnded ? 1 : 0}, {"thetaStart", thetaStart}, {"thetaLength", thetaLength}});

  radialSegments = std::floor(radialSegments);
  heightSegments = std::floor(heightSegments);

  // (buffers)
  List indices, vertices, normals, uvs;
  double index = 0;
  std::vector<List> indexArray;
  const double halfHeight = height / 2;
  double groupStart = 0;

  const auto generateTorso = [&] {
    Vector3 normal, vertex;
    double groupCount = 0;

    // (for the normal)
    const double slope = (radiusBottom - radiusTop) / height;

    // (vertices, normals and uvs)
    for (double y = 0; y <= heightSegments; y++) {
      List indexRow;
      const double v = y / heightSegments;
      // (this row's radius)
      const double radius = v * (radiusBottom - radiusTop) + radiusTop;
      for (double x = 0; x <= radialSegments; x++) {
        const double u = x / radialSegments;
        const double theta = u * thetaLength + thetaStart;
        const double sinTheta = jsmath::sin(theta);
        const double cosTheta = jsmath::cos(theta);
        vertex.x = radius * sinTheta;
        vertex.y = -v * height + halfHeight;
        vertex.z = radius * cosTheta;
        push(vertices, {vertex.x, vertex.y, vertex.z});
        normal.set(sinTheta, slope, cosTheta).normalize();
        push(normals, {normal.x, normal.y, normal.z});
        push(uvs, {u, 1 - v});
        indexRow.push_back(index++);
      }
      indexArray.push_back(std::move(indexRow));
    }

    // (indices)
    for (int x = 0; x < radialSegments; x++) {
      for (int y = 0; y < heightSegments; y++) {
        const double a = indexArray[y][x];
        const double b = indexArray[y + 1][x];
        const double c = indexArray[y + 1][x + 1];
        const double d = indexArray[y][x + 1];
        if (radiusTop > 0 || y != 0) {
          push(indices, {a, b, d});
          groupCount += 3;
        }
        if (radiusBottom > 0 || y != heightSegments - 1) {
          push(indices, {b, c, d});
          groupCount += 3;
        }
      }
    }
    scope->addGroup(groupStart, groupCount, 0);
    groupStart += groupCount;
  };

  const auto generateCap = [&](bool top) {
    // (the first centre vertex)
    const double centerIndexStart = index;
    Vector2 uv;
    Vector3 vertex;
    double groupCount = 0;
    const double radius = top == true ? radiusTop : radiusBottom;
    const double sign = top == true ? 1 : -1;

    // (a centre vertex per segment: one set of uvs per face)
    for (double x = 1; x <= radialSegments; x++) {
      push(vertices, {0, halfHeight * sign, 0});
      push(normals, {0, sign, 0});
      push(uvs, {0.5, 0.5});
      index++;
    }

    // (the last centre vertex)
    const double centerIndexEnd = index;

    // (then the rim)
    for (double x = 0; x <= radialSegments; x++) {
      const double u = x / radialSegments;
      const double theta = u * thetaLength + thetaStart;
      const double cosTheta = jsmath::cos(theta);
      const double sinTheta = jsmath::sin(theta);
      vertex.x = radius * sinTheta;
      vertex.y = halfHeight * sign;
      vertex.z = radius * cosTheta;
      push(vertices, {vertex.x, vertex.y, vertex.z});
      push(normals, {0, sign, 0});
      uv.x = (cosTheta * 0.5) + 0.5;
      uv.y = (sinTheta * 0.5 * sign) + 0.5;
      push(uvs, {uv.x, uv.y});
      index++;
    }

    // (indices)
    for (double x = 0; x < radialSegments; x++) {
      const double c = centerIndexStart + x;
      const double i = centerIndexEnd + x;
      if (top == true) {
        push(indices, {i, i + 1, c});
      } else {
        push(indices, {i + 1, i, c});
      }
      groupCount += 3;
    }
    scope->addGroup(groupStart, groupCount, top == true ? 1 : 2);
    groupStart += groupCount;
  };

  generateTorso();
  if (openEnded == false) {
    if (radiusTop > 0) generateCap(true);
    if (radiusBottom > 0) generateCap(false);
  }

  finish(*scope, indices, vertices, normals, uvs);
  return scope;
}

GeneratedPtr cone(double radius, double height, double radialSegments, double heightSegments, bool openEnded, double thetaStart, double thetaLength) {
  GeneratedPtr geometry = cylinder(0, radius, height, radialSegments, heightSegments, openEnded, thetaStart, thetaLength);
  geometry->type = "cone";
  geometry->parameters = {{"radius", radius}, {"height", height}, {"radialSegments", radialSegments}, {"heightSegments", heightSegments}, {"openEnded", openEnded ? 1 : 0}, {"thetaStart", thetaStart}, {"thetaLength", thetaLength}};
  return geometry;
}

GeneratedPtr plane(double width, double height, double widthSegments, double heightSegments) {
  GeneratedPtr geometry = generated("plane", {{"width", width}, {"height", height}, {"widthSegments", widthSegments}, {"heightSegments", heightSegments}});
  const double width_half = width / 2;
  const double height_half = height / 2;
  const double gridX = std::floor(widthSegments);
  const double gridY = std::floor(heightSegments);
  const double gridX1 = gridX + 1;
  const double gridY1 = gridY + 1;
  const double segment_width = width / gridX;
  const double segment_height = height / gridY;
  List indices, vertices, normals, uvs;
  for (double iy = 0; iy < gridY1; iy++) {
    const double y = iy * segment_height - height_half;
    for (double ix = 0; ix < gridX1; ix++) {
      const double x = ix * segment_width - width_half;
      push(vertices, {x, -y, 0});
      push(normals, {0, 0, 1});
      uvs.push_back(ix / gridX);
      uvs.push_back(1 - (iy / gridY));
    }
  }
  for (double iy = 0; iy < gridY; iy++) {
    for (double ix = 0; ix < gridX; ix++) {
      const double a = ix + gridX1 * iy;
      const double b = ix + gridX1 * (iy + 1);
      const double c = (ix + 1) + gridX1 * (iy + 1);
      const double d = (ix + 1) + gridX1 * iy;
      push(indices, {a, b, d});
      push(indices, {b, c, d});
    }
  }
  finish(*geometry, indices, vertices, normals, uvs);
  return geometry;
}

GeneratedPtr ring(double innerRadius, double outerRadius, double thetaSegments, double phiSegments, double thetaStart, double thetaLength) {
  GeneratedPtr geometry = generated("ring", {{"innerRadius", innerRadius}, {"outerRadius", outerRadius}, {"thetaSegments", thetaSegments}, {"phiSegments", phiSegments}, {"thetaStart", thetaStart}, {"thetaLength", thetaLength}});
  // (not floored: r180 doesn't)
  thetaSegments = js::max(3, thetaSegments);
  phiSegments = js::max(1, phiSegments);
  // (buffers)
  List indices, vertices, normals, uvs;
  double radius = innerRadius;
  const double radiusStep = ((outerRadius - innerRadius) / phiSegments);
  Vector3 vertex;
  Vector2 uv;
  // (vertices, normals and uvs, from the inside out)
  for (double j = 0; j <= phiSegments; j++) {
    for (double i = 0; i <= thetaSegments; i++) {
      const double segment = thetaStart + i / thetaSegments * thetaLength;
      vertex.x = radius * jsmath::cos(segment);
      vertex.y = radius * jsmath::sin(segment);
      push(vertices, {vertex.x, vertex.y, vertex.z});
      push(normals, {0, 0, 1});
      uv.x = (vertex.x / outerRadius + 1) / 2;
      uv.y = (vertex.y / outerRadius + 1) / 2;
      push(uvs, {uv.x, uv.y});
    }
    // (the next row out)
    radius += radiusStep;
  }
  // (indices)
  for (double j = 0; j < phiSegments; j++) {
    const double thetaSegmentLevel = j * (thetaSegments + 1);
    for (double i = 0; i < thetaSegments; i++) {
      const double segment = i + thetaSegmentLevel;
      const double a = segment;
      const double b = segment + thetaSegments + 1;
      const double c = segment + thetaSegments + 2;
      const double d = segment + 1;
      push(indices, {a, b, d});
      push(indices, {b, c, d});
    }
  }
  finish(*geometry, indices, vertices, normals, uvs);
  return geometry;
}

GeneratedPtr sphere(double radius, double widthSegments, double heightSegments, double phiStart, double phiLength, double thetaStart, double thetaLength) {
  GeneratedPtr geometry = generated("sphere", {{"radius", radius}, {"widthSegments", widthSegments}, {"heightSegments", heightSegments}, {"phiStart", phiStart}, {"phiLength", phiLength}, {"thetaStart", thetaStart}, {"thetaLength", thetaLength}});
  widthSegments = js::max(3, std::floor(widthSegments));
  heightSegments = js::max(2, std::floor(heightSegments));
  const double thetaEnd = js::min(thetaStart + thetaLength, kPI);
  double index = 0;
  std::vector<List> grid;
  Vector3 vertex, normal;
  // (buffers)
  List indices, vertices, normals, uvs;
  // (vertices, normals and uvs)
  for (double iy = 0; iy <= heightSegments; iy++) {
    List verticesRow;
    const double v = iy / heightSegments;
    // (the poles' uvs sit mid-segment)
    double uOffset = 0;
    if (iy == 0 && thetaStart == 0) {
      uOffset = 0.5 / widthSegments;
    } else if (iy == heightSegments && thetaEnd == kPI) {
      uOffset = -0.5 / widthSegments;
    }
    for (double ix = 0; ix <= widthSegments; ix++) {
      const double u = ix / widthSegments;
      vertex.x = -radius * jsmath::cos(phiStart + u * phiLength) * jsmath::sin(thetaStart + v * thetaLength);
      vertex.y = radius * jsmath::cos(thetaStart + v * thetaLength);
      vertex.z = radius * jsmath::sin(phiStart + u * phiLength) * jsmath::sin(thetaStart + v * thetaLength);
      push(vertices, {vertex.x, vertex.y, vertex.z});
      normal.copy(vertex).normalize();
      push(normals, {normal.x, normal.y, normal.z});
      push(uvs, {u + uOffset, 1 - v});
      verticesRow.push_back(index++);
    }
    grid.push_back(std::move(verticesRow));
  }
  // (indices)
  for (int iy = 0; iy < heightSegments; iy++) {
    for (int ix = 0; ix < widthSegments; ix++) {
      const double a = grid[iy][ix + 1];
      const double b = grid[iy][ix];
      const double c = grid[iy + 1][ix];
      const double d = grid[iy + 1][ix + 1];
      if (iy != 0 || thetaStart > 0) push(indices, {a, b, d});
      if (iy != heightSegments - 1 || thetaEnd < kPI) push(indices, {b, c, d});
    }
  }
  finish(*geometry, indices, vertices, normals, uvs);
  return geometry;
}

GeneratedPtr torus(double radius, double tube_, double radialSegments, double tubularSegments, double arc) {
  GeneratedPtr geometry = generated("torus", {{"radius", radius}, {"tube", tube_}, {"radialSegments", radialSegments}, {"tubularSegments", tubularSegments}, {"arc", arc}});
  radialSegments = std::floor(radialSegments);
  tubularSegments = std::floor(tubularSegments);
  // (buffers)
  List indices, vertices, normals, uvs;
  Vector3 center, vertex, normal;
  // (vertices, normals and uvs)
  for (double j = 0; j <= radialSegments; j++) {
    for (double i = 0; i <= tubularSegments; i++) {
      const double u = i / tubularSegments * arc;
      const double v = j / radialSegments * kPI * 2;
      vertex.x = (radius + tube_ * jsmath::cos(v)) * jsmath::cos(u);
      vertex.y = (radius + tube_ * jsmath::cos(v)) * jsmath::sin(u);
      vertex.z = tube_ * jsmath::sin(v);
      push(vertices, {vertex.x, vertex.y, vertex.z});
      center.x = radius * jsmath::cos(u);
      center.y = radius * jsmath::sin(u);
      normal.subVectors(vertex, center).normalize();
      push(normals, {normal.x, normal.y, normal.z});
      uvs.push_back(i / tubularSegments);
      uvs.push_back(j / radialSegments);
    }
  }
  // (indices)
  for (double j = 1; j <= radialSegments; j++) {
    for (double i = 1; i <= tubularSegments; i++) {
      const double a = (tubularSegments + 1) * j + i - 1;
      const double b = (tubularSegments + 1) * (j - 1) + i - 1;
      const double c = (tubularSegments + 1) * (j - 1) + i;
      const double d = (tubularSegments + 1) * j + i;
      push(indices, {a, b, d});
      push(indices, {b, c, d});
    }
  }
  finish(*geometry, indices, vertices, normals, uvs);
  return geometry;
}

std::shared_ptr<TubeGeometry> tube(Curve3Ptr path, int tubularSegments, double radius, int radialSegments, bool closed) {
  if (path == nullptr) path = std::make_shared<QuadraticBezierCurve3>(Vector3(-1, -1, 0), Vector3(-1, 1, 0), Vector3(1, 1, 0));
  auto geometry = std::make_shared<TubeGeometry>();
  geometry->type = "tube";
  geometry->parameters = {{"tubularSegments", tubularSegments}, {"radius", radius}, {"radialSegments", radialSegments}, {"closed", closed ? 1 : 0}};
  static_cast<FrenetFrames&>(*geometry) = computeFrenetFrames(*path, tubularSegments, closed);

  Vector3 vertex, normal;
  Vector2 uv;
  Vector3 P;
  // (buffers)
  List vertices, normals, uvs, indices;

  const auto generateSegment = [&](int i) {
    // (evenly spaced along the path)
    P = path->getPointAt(static_cast<double>(i) / tubularSegments);
    const Vector3& N = geometry->normals[i];
    const Vector3& B = geometry->binormals[i];
    for (int j = 0; j <= radialSegments; j++) {
      const double v = static_cast<double>(j) / radialSegments * kPI * 2;
      const double sin = jsmath::sin(v);
      const double cos = -jsmath::cos(v);
      normal.x = (cos * N.x + sin * B.x);
      normal.y = (cos * N.y + sin * B.y);
      normal.z = (cos * N.z + sin * B.z);
      normal.normalize();
      push(normals, {normal.x, normal.y, normal.z});
      vertex.x = P.x + radius * normal.x;
      vertex.y = P.y + radius * normal.y;
      vertex.z = P.z + radius * normal.z;
      push(vertices, {vertex.x, vertex.y, vertex.z});
    }
  };

  for (int i = 0; i < tubularSegments; i++) generateSegment(i);
  // (open: the last ring at the path's end; closed: the first ring again, with its own uvs)
  generateSegment((closed == false) ? tubularSegments : 0);
  // (uvs apart, so closed tubes get them right)
  for (int i = 0; i <= tubularSegments; i++) {
    for (int j = 0; j <= radialSegments; j++) {
      uv.x = static_cast<double>(i) / tubularSegments;
      uv.y = static_cast<double>(j) / radialSegments;
      push(uvs, {uv.x, uv.y});
    }
  }
  for (int j = 1; j <= tubularSegments; j++) {
    for (int i = 1; i <= radialSegments; i++) {
      const double a = (radialSegments + 1) * (j - 1) + (i - 1);
      const double b = (radialSegments + 1) * j + (i - 1);
      const double c = (radialSegments + 1) * j + i;
      const double d = (radialSegments + 1) * (j - 1) + i;
      push(indices, {a, b, d});
      push(indices, {b, c, d});
    }
  }

  finish(*geometry, indices, vertices, normals, uvs);
  return geometry;
}

GeneratedPtr lathe(std::span<const Vector2> points_, double segments, double phiStart, double phiLength) {
  static const std::array<Vector2, 3> kDefault{Vector2(0, -0.5), Vector2(0.5, 0), Vector2(0, 0.5)};
  const std::span<const Vector2> points = points_.empty() ? std::span<const Vector2>(kDefault) : points_;
  GeneratedPtr geometry = generated("lathe", {{"segments", segments}, {"phiStart", phiStart}, {"phiLength", phiLength}});
  segments = std::floor(segments);
  // (phiLength into [0, 2 PI])
  phiLength = clamp(phiLength, 0, kPI * 2);
  // (buffers)
  List indices, vertices, uvs, initNormals, normals;
  const double inverseSegments = 1.0 / segments;
  Vector3 vertex;
  Vector2 uv;
  Vector3 normal, curNormal, prevNormal;
  double dx = 0, dy = 0;
  const int n = static_cast<int>(points.size());

  // (the normals of the first meridian)
  for (int j = 0; j <= (n - 1); j++) {
    if (j == 0) {  // (the first vertex)
      dx = points[j + 1].x - points[j].x;
      dy = points[j + 1].y - points[j].y;
      normal.x = dy * 1.0;
      normal.y = -dx;
      normal.z = dy * 0.0;
      prevNormal.copy(normal);
      normal.normalize();
      push(initNormals, {normal.x, normal.y, normal.z});
    } else if (j == n - 1) {  // (the last)
      push(initNormals, {prevNormal.x, prevNormal.y, prevNormal.z});
    } else {  // (those between)
      dx = points[j + 1].x - points[j].x;
      dy = points[j + 1].y - points[j].y;
      normal.x = dy * 1.0;
      normal.y = -dx;
      normal.z = dy * 0.0;
      curNormal.copy(normal);
      normal.x += prevNormal.x;
      normal.y += prevNormal.y;
      normal.z += prevNormal.z;
      normal.normalize();
      push(initNormals, {normal.x, normal.y, normal.z});
      prevNormal.copy(curNormal);
    }
  }

  // (vertices, uvs and normals)
  for (double i = 0; i <= segments; i++) {
    const double phi = phiStart + i * inverseSegments * phiLength;
    const double sin = jsmath::sin(phi);
    const double cos = jsmath::cos(phi);
    for (int j = 0; j <= (n - 1); j++) {
      vertex.x = points[j].x * sin;
      vertex.y = points[j].y;
      vertex.z = points[j].x * cos;
      push(vertices, {vertex.x, vertex.y, vertex.z});
      uv.x = i / segments;
      uv.y = static_cast<double>(j) / (n - 1);
      push(uvs, {uv.x, uv.y});
      const double x = initNormals[3 * j + 0] * sin;
      const double y = initNormals[3 * j + 1];
      const double z = initNormals[3 * j + 0] * cos;
      push(normals, {x, y, z});
    }
  }

  // (indices)
  for (double i = 0; i < segments; i++) {
    for (int j = 0; j < (n - 1); j++) {
      const double base = j + i * n;
      const double a = base;
      const double b = base + n;
      const double c = base + n + 1;
      const double d = base + 1;
      push(indices, {a, b, d});
      push(indices, {c, d, b});
    }
  }

  geometry->setIndex(std::span<const double>(indices));
  geometry->setAttribute("position", f32(vertices, 3));
  geometry->setAttribute("uv", f32(uvs, 2));
  geometry->setAttribute("normal", f32(normals, 3));
  return geometry;
}

namespace {
// (the angle around y, counterclockwise from above)
double azimuth(const Vector3& vector) { return jsmath::atan2(vector.z, -vector.x); }
// (the angle above the xz plane)
double inclination(const Vector3& vector) { return jsmath::atan2(-vector.y, std::sqrt((vector.x * vector.x) + (vector.z * vector.z))); }
}  // namespace

GeneratedPtr polyhedron(std::span<const double> vertices, std::span<const double> indices, double radius, int detail) {
  GeneratedPtr geometry = generated("polyhedron", {{"radius", radius}, {"detail", detail}});

  // (buffers)
  List vertexBuffer, uvBuffer;

  const auto pushVertex = [&](const Vector3& vertex) { push(vertexBuffer, {vertex.x, vertex.y, vertex.z}); };
  const auto getVertexByIndex = [&](double index, Vector3& vertex) {
    const int stride = static_cast<int>(index) * 3;
    vertex.x = vertices[stride + 0];
    vertex.y = vertices[stride + 1];
    vertex.z = vertices[stride + 2];
  };
  const auto subdivideFace = [&](const Vector3& a, const Vector3& b, const Vector3& c) {
    const int cols = detail + 1;
    // (the subdivision's vertices, row by row)
    std::vector<std::vector<Vector3>> v(cols + 1);
    for (int i = 0; i <= cols; i++) {
      Vector3 aj = a.clone().lerp(c, static_cast<double>(i) / cols);
      Vector3 bj = b.clone().lerp(c, static_cast<double>(i) / cols);
      const int rows = cols - i;
      v[i].resize(rows + 1);
      for (int j = 0; j <= rows; j++) {
        if (j == 0 && i == cols) {
          v[i][j] = aj;
        } else {
          v[i][j] = aj.clone().lerp(bj, static_cast<double>(j) / rows);
        }
      }
    }
    // (then its faces)
    for (int i = 0; i < cols; i++) {
      for (int j = 0; j < 2 * (cols - i) - 1; j++) {
        const int k = j / 2;
        if (j % 2 == 0) {
          pushVertex(v[i][k + 1]);
          pushVertex(v[i + 1][k]);
          pushVertex(v[i][k]);
        } else {
          pushVertex(v[i][k + 1]);
          pushVertex(v[i + 1][k + 1]);
          pushVertex(v[i + 1][k]);
        }
      }
    }
  };

  // (the subdivision fills the vertex buffer)
  {
    Vector3 a, b, c;
    // (each face subdivided)
    for (std::size_t i = 0; i < indices.size(); i += 3) {
      getVertexByIndex(indices[i + 0], a);
      getVertexByIndex(indices[i + 1], b);
      getVertexByIndex(indices[i + 2], c);
      subdivideFace(a, b, c);
    }
  }

  // (every vertex onto the sphere)
  {
    Vector3 vertex;
    for (std::size_t i = 0; i < vertexBuffer.size(); i += 3) {
      vertex.x = vertexBuffer[i + 0];
      vertex.y = vertexBuffer[i + 1];
      vertex.z = vertexBuffer[i + 2];
      vertex.normalize().multiplyScalar(radius);
      vertexBuffer[i + 0] = vertex.x;
      vertexBuffer[i + 1] = vertex.y;
      vertexBuffer[i + 2] = vertex.z;
    }
  }

  // (then the uvs)
  {
    Vector3 vertex;
    for (std::size_t i = 0; i < vertexBuffer.size(); i += 3) {
      vertex.x = vertexBuffer[i + 0];
      vertex.y = vertexBuffer[i + 1];
      vertex.z = vertexBuffer[i + 2];
      const double u = azimuth(vertex) / 2 / kPI + 0.5;
      const double v = inclination(vertex) / kPI + 0.5;
      push(uvBuffer, {u, 1 - v});
    }

    // (correctUVs)
    const auto correctUV = [&](const Vector2& uv, std::size_t stride, const Vector3& vector, double azimuth_) {
      if ((azimuth_ < 0) && (uv.x == 1)) uvBuffer[stride] = uv.x - 1;
      if ((vector.x == 0) && (vector.z == 0)) uvBuffer[stride] = azimuth_ / 2 / kPI + 0.5;
    };
    Vector3 a, b, c, centroid;
    Vector2 uvA, uvB, uvC;
    for (std::size_t i = 0, j = 0; i < vertexBuffer.size(); i += 9, j += 6) {
      a.set(vertexBuffer[i + 0], vertexBuffer[i + 1], vertexBuffer[i + 2]);
      b.set(vertexBuffer[i + 3], vertexBuffer[i + 4], vertexBuffer[i + 5]);
      c.set(vertexBuffer[i + 6], vertexBuffer[i + 7], vertexBuffer[i + 8]);
      uvA.set(uvBuffer[j + 0], uvBuffer[j + 1]);
      uvB.set(uvBuffer[j + 2], uvBuffer[j + 3]);
      uvC.set(uvBuffer[j + 4], uvBuffer[j + 5]);
      centroid.copy(a).add(b).add(c).divideScalar(3);
      const double azi = azimuth(centroid);
      correctUV(uvA, j + 0, a, azi);
      correctUV(uvB, j + 2, b, azi);
      correctUV(uvC, j + 4, c, azi);
    }

    // (correctSeam: faces straddling the seam)
    for (std::size_t i = 0; i < uvBuffer.size(); i += 6) {
      const double x0 = uvBuffer[i + 0];
      const double x1 = uvBuffer[i + 2];
      const double x2 = uvBuffer[i + 4];
      const double max = js::max(x0, x1, x2);
      const double min = js::min(x0, x1, x2);
      // (0.9 is somewhat arbitrary)
      if (max > 0.9 && min < 0.1) {
        if (x0 < 0.2) uvBuffer[i + 0] += 1;
        if (x1 < 0.2) uvBuffer[i + 2] += 1;
        if (x2 < 0.2) uvBuffer[i + 4] += 1;
      }
    }
  }

  // (non-indexed)
  geometry->setAttribute("position", f32(vertexBuffer, 3));
  geometry->setAttribute("normal", f32(vertexBuffer, 3));
  geometry->setAttribute("uv", f32(uvBuffer, 2));
  if (detail == 0) {
    // (flat normals)
    geometry->computeVertexNormals();
  } else {
    // (smooth normals)
    geometry->normalizeNormals();
  }
  return geometry;
}

namespace {
GeneratedPtr platonic(const char* type, std::span<const double> vertices, std::span<const double> indices, double radius, int detail) {
  GeneratedPtr geometry = polyhedron(vertices, indices, radius, detail);
  geometry->type = type;
  geometry->parameters = {{"radius", radius}, {"detail", detail}};
  return geometry;
}
}  // namespace

GeneratedPtr icosahedron(double radius, int detail) {
  const double t = (1 + std::sqrt(5.0)) / 2;
  const double vertices[] = {-1, t, 0, 1, t, 0, -1, -t, 0, 1, -t, 0, 0, -1, t, 0, 1, t, 0, -1, -t, 0, 1, -t, t, 0, -1, t, 0, 1, -t, 0, -1, -t, 0, 1};
  const double indices[] = {0, 11, 5, 0, 5, 1, 0, 1, 7, 0, 7, 10, 0, 10, 11, 1, 5, 9, 5, 11, 4, 11, 10, 2, 10, 7, 6, 7, 1, 8, 3, 9, 4, 3, 4, 2, 3, 2, 6, 3, 6, 8, 3, 8, 9, 4, 9, 5, 2, 4, 11, 6, 2, 10, 8, 6, 7, 9, 8, 1};
  return platonic("icosahedron", vertices, indices, radius, detail);
}
GeneratedPtr octahedron(double radius, int detail) {
  const double vertices[] = {1, 0, 0, -1, 0, 0, 0, 1, 0, 0, -1, 0, 0, 0, 1, 0, 0, -1};
  const double indices[] = {0, 2, 4, 0, 4, 3, 0, 3, 5, 0, 5, 2, 1, 2, 5, 1, 5, 3, 1, 3, 4, 1, 4, 2};
  return platonic("octahedron", vertices, indices, radius, detail);
}
GeneratedPtr dodecahedron(double radius, int detail) {
  const double t = (1 + std::sqrt(5.0)) / 2;
  const double r = 1 / t;
  const double vertices[] = {-1, -1, -1, -1, -1, 1, -1, 1, -1, -1, 1, 1, 1, -1, -1, 1, -1, 1, 1, 1, -1, 1, 1, 1, 0, -r, -t, 0, -r, t, 0, r, -t, 0, r, t, -r, -t, 0, -r, t, 0, r, -t, 0, r, t, 0, -t, 0, -r, t, 0, -r, -t, 0, r, t, 0, r};
  const double indices[] = {3, 11, 7, 3, 7, 15, 3, 15, 13, 7, 19, 17, 7, 17, 6, 7, 6, 15, 17, 4, 8, 17, 8, 10, 17, 10, 6, 8, 0, 16, 8, 16, 2, 8, 2, 10, 0, 12, 1, 0, 1, 18, 0, 18, 16, 6, 10, 2, 6, 2, 13, 6, 13, 15, 2, 16, 18, 2, 18, 3, 2, 3, 13, 18, 1, 9, 18, 9, 11, 18, 11, 3, 4, 14, 12, 4, 12, 0, 4, 0, 8, 11, 9, 5, 11, 5, 19, 11, 19, 7, 19, 5, 14, 19, 14, 4, 19, 4, 17, 1, 12, 14, 1, 14, 5, 1, 5, 9};
  return platonic("dodecahedron", vertices, indices, radius, detail);
}
GeneratedPtr tetrahedron(double radius, int detail) {
  const double vertices[] = {1, 1, 1, -1, -1, 1, -1, 1, -1, 1, -1, -1};
  const double indices[] = {2, 1, 0, 0, 3, 2, 1, 3, 0, 2, 3, 1};
  return platonic("tetrahedron", vertices, indices, radius, detail);
}

namespace {
ShapePtr defaultShape(std::initializer_list<Vector2> points) {
  const std::vector<Vector2> p(points);
  return std::make_shared<Shape>(std::span<const Vector2>(p));
}
}  // namespace

GeneratedPtr shape(const ShapeList& shapes, double curveSegments) {
  GeneratedPtr geometry = generated("shape", {{"curveSegments", curveSegments}});
  // (buffers)
  List indices, vertices, normals, uvs;
  double groupStart = 0, groupCount = 0;

  const auto addShape = [&](Shape& shape_) {
    const double indexOffset = static_cast<double>(vertices.size()) / 3;
    ShapePoints points = shape_.extractPoints(static_cast<int>(curveSegments));
    std::vector<Vector2>& shapeVertices = points.shape;
    std::vector<std::vector<Vector2>>& shapeHoles = points.holes;

    // (the outline clockwise, the holes not)
    if (shapeUtils::isClockWise(shapeVertices) == false) std::reverse(shapeVertices.begin(), shapeVertices.end());
    for (auto& shapeHole : shapeHoles) {
      if (shapeUtils::isClockWise(shapeHole) == true) std::reverse(shapeHole.begin(), shapeHole.end());
    }
    const auto faces = shapeUtils::triangulateShape(shapeVertices, shapeHoles);

    // (outline and holes into one list)
    for (const auto& shapeHole : shapeHoles) shapeVertices.insert(shapeVertices.end(), shapeHole.begin(), shapeHole.end());

    // (vertices, normals, uvs)
    for (const Vector2& vertex : shapeVertices) {
      push(vertices, {vertex.x, vertex.y, 0});
      push(normals, {0, 0, 1});
      // (world uvs)
      push(uvs, {vertex.x, vertex.y});
    }

    // (indices)
    for (const auto& face : faces) {
      const double a = face[0] + indexOffset;
      const double b = face[1] + indexOffset;
      const double c = face[2] + indexOffset;
      push(indices, {a, b, c});
      groupCount += 3;
    }
  };

  // (one shape or a list)
  if (const ShapePtr* one = std::get_if<ShapePtr>(&shapes)) {
    addShape(*one ? **one : *defaultShape({Vector2(0, 0.5), Vector2(-0.5, -0.5), Vector2(0.5, -0.5)}));
  } else {
    const auto& list = std::get<std::vector<ShapePtr>>(shapes);
    for (std::size_t i = 0; i < list.size(); i++) {
      addShape(*list[i]);
      // (multi-material)
      geometry->addGroup(groupStart, groupCount, static_cast<int>(i));
      groupStart += groupCount;
      groupCount = 0;
    }
  }
  finish(*geometry, indices, vertices, normals, uvs);
  return geometry;
}

GeneratedPtr generate(std::string_view kind, std::span<const double> a) {
  const auto arg = [&](std::size_t i, double fallback) { return i < a.size() ? a[i] : fallback; };
  if (kind == "box") return box(arg(0, 1), arg(1, 1), arg(2, 1), arg(3, 1), arg(4, 1), arg(5, 1));
  if (kind == "cylinder") return cylinder(arg(0, 1), arg(1, 1), arg(2, 1), arg(3, 32), arg(4, 1), arg(5, 0) != 0, arg(6, 0), arg(7, kPI * 2));
  if (kind == "cone") return cone(arg(0, 1), arg(1, 1), arg(2, 32), arg(3, 1), arg(4, 0) != 0, arg(5, 0), arg(6, kPI * 2));
  if (kind == "sphere") return sphere(arg(0, 1), arg(1, 32), arg(2, 16), arg(3, 0), arg(4, kPI * 2), arg(5, 0), arg(6, kPI));
  if (kind == "plane") return plane(arg(0, 1), arg(1, 1), arg(2, 1), arg(3, 1));
  if (kind == "ring") return ring(arg(0, 0.5), arg(1, 1), arg(2, 32), arg(3, 1), arg(4, 0), arg(5, kPI * 2));
  if (kind == "torus") return torus(arg(0, 1), arg(1, 0.4), arg(2, 12), arg(3, 48), arg(4, kPI * 2));
  if (kind == "icosahedron") return icosahedron(arg(0, 1), static_cast<int>(arg(1, 0)));
  if (kind == "octahedron") return octahedron(arg(0, 1), static_cast<int>(arg(1, 0)));
  if (kind == "dodecahedron") return dodecahedron(arg(0, 1), static_cast<int>(arg(1, 0)));
  if (kind == "tetrahedron") return tetrahedron(arg(0, 1), static_cast<int>(arg(1, 0)));
  throw std::invalid_argument("no generator " + std::string(kind));
}

std::shared_ptr<const GeneratedGeometry> shared_geometry(std::string_view kind, std::span<const double> args) {
  static std::mutex mutex;
  static std::map<std::pair<std::string, std::vector<std::uint64_t>>, std::weak_ptr<const GeneratedGeometry>> held;
  std::vector<std::uint64_t> bits(args.size());
  std::memcpy(bits.data(), args.data(), args.size() * sizeof(double));
  std::pair<std::string, std::vector<std::uint64_t>> key(kind, std::move(bits));
  const std::lock_guard<std::mutex> lock(mutex);
  if (auto live = held[key].lock()) return live;
  std::shared_ptr<const GeneratedGeometry> made = generate(kind, args);
  held[key] = made;
  return made;
}

std::span<const char* const> part_names(std::string_view type) {
  static const char* const kBox[] = {"px", "nx", "py", "ny", "pz", "nz"};
  static const char* const kCylinder[] = {"side", "top", "bottom"};
  static const char* const kExtrude[] = {"caps", "walls"};
  if (type == "box") return kBox;
  if (type == "cylinder" || type == "cone") return kCylinder;
  if (type == "extrude") return kExtrude;
  return {};
}

std::vector<GeometryPart> geometry_parts(const Geometry& geometry) {
  const std::span<const char* const> names = part_names(geometry.type);
  std::vector<GeometryPart> parts;
  for (const GeometryGroup& group : geometry.groups) {
    const std::size_t id = static_cast<std::size_t>(group.materialIndex);
    parts.push_back({id < names.size() ? names[id] : "group" + std::to_string(id), group.materialIndex, group.start, group.count});
  }
  return parts;
}

GeometryPtr geometry_part(const Geometry& whole, std::string_view name) {
  for (const GeometryPart& part : geometry_parts(whole)) {
    if (part.name != name) continue;
    auto g = std::make_shared<Geometry>();
    g->type = whole.type;
    g->name = part.name;
    for (const std::string& attribute : whole.attributeOrder) g->setAttribute(attribute, whole.attributes.at(attribute));
    if (whole.index != nullptr) {
      g->index = whole.index;
    }
    g->addGroup(part.start, part.count, part.id);
    g->setDrawRange(part.start, part.count);
    return g;
  }
  throw std::invalid_argument("no part " + std::string(name) + " in a " + whole.type);
}

namespace {
void save_attribute(PlainWriter& w, const Attribute& a) {
  w.value(static_cast<std::int32_t>(a.array.kind));
  w.value(static_cast<std::int32_t>(a.itemSize));
  w.value(static_cast<std::uint8_t>(a.normalized));
  w.array(a.array.bytes);
}
AttributePtr load_attribute(PlainReader& r) {
  TypedArray array;
  array.kind = static_cast<ArrayKind>(r.value<std::int32_t>());
  const int itemSize = r.value<std::int32_t>();
  const bool normalized = r.value<std::uint8_t>() != 0;
  array.bytes = r.array<std::uint8_t>();
  return std::make_shared<Attribute>(std::move(array), itemSize, normalized);
}
}  // namespace

std::vector<std::uint8_t> save_geometry(const Geometry& g) {
  PlainWriter w;
  w.text(g.type);
  w.value(static_cast<std::uint8_t>(g.index != nullptr));
  if (g.index != nullptr) save_attribute(w, *g.index);
  w.value(static_cast<std::uint32_t>(g.attributeOrder.size()));
  for (const std::string& name : g.attributeOrder) {
    w.text(name);
    save_attribute(w, *g.attributes.at(name));
  }
  w.array(g.groups);
  w.value(g.drawRange);
  const auto* made = dynamic_cast<const GeneratedGeometry*>(&g);
  w.value(static_cast<std::uint32_t>(made ? made->parameters.size() : 0));
  if (made) {
    for (const auto& [name, value] : made->parameters) {
      w.text(name);
      w.value(value);
    }
  }
  return w.take();
}

GeneratedPtr load_geometry(std::span<const std::uint8_t> bytes) {
  PlainReader r(bytes);
  auto g = std::make_shared<GeneratedGeometry>();
  g->type = r.text();
  if (r.value<std::uint8_t>() != 0) g->index = load_attribute(r);
  const auto count = r.value<std::uint32_t>();
  for (std::uint32_t i = 0; i < count; i++) {
    std::string name = r.text();
    g->setAttribute(name, load_attribute(r));
  }
  g->groups = r.array<GeometryGroup>();
  g->drawRange = r.value<DrawRange>();
  const auto parameters = r.value<std::uint32_t>();
  for (std::uint32_t i = 0; i < parameters; i++) {
    std::string name = r.text();
    const double value = r.value<double>();
    g->parameters.emplace_back(std::move(name), value);
  }
  return g;
}

}  // namespace keel::lit
