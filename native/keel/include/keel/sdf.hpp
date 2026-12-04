// Signed distances: packages/core/src/sdf.ts, primitive for primitive. Plain arithmetic except sd_ellipsoid, whose `**` is
// keel::jsmath's, and sd_hex_prism's hypot, which is V8's algorithm in keel::dhypot.
#pragma once

#include <cstddef>
#include <span>
#include <utility>
#include <vector>

namespace keel {

/** A lathe's outline: its radii and heights, and its extent. */
struct Profile {
  std::vector<double> xs, ys;
  double rmax = 0, ymin = 0, ymax = 0;
};

double sd_sphere(double x, double y, double z, double r);
double sd_box(double x, double y, double z, double bx, double by, double bz, double round = 0);
double sd_torus(double x, double y, double z, double R, double r);
double sd_cylinder(double x, double y, double z, double r, double h, double round = 0);
double sd_capsule(double x, double y, double z, double ax, double ay, double az, double bx, double by, double bz, double r);
double sd_hex_prism(double x, double y, double z, double r, double h);
double sd_ellipsoid(double x, double y, double z, double rx, double ry, double rz);
double smin(double a, double b, double k);
double sd_polygon(double px, double py, std::span<const double> xs, std::span<const double> ys);
Profile profile(std::span<const std::pair<double, double>> points);
double sd_lathe(double x, double y, double z, const Profile& prof, double round = 0);
double sd_planes(double x, double y, double z, std::span<const double> planes);

}  // namespace keel
