#include "sketchcad/sketch_frame.h"

#include <algorithm>

namespace sketchcad {
namespace {

constexpr double kAxisTolerance = 1e-9;

double length(const WorldDirection& a) {
  return std::sqrt(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
}

WorldDirection cross(const WorldDirection& a, const WorldDirection& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
          a[0] * b[1] - a[1] * b[0]};
}

bool finite(const WorldDirection& a) {
  return std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]);
}

// Bounds enter as xmin, ymin, zmin, xmax, ymax, zmax.
bool valid_bounds(const std::array<double, 6>& bounds) {
  for (double value : bounds)
    if (!std::isfinite(value)) return false;
  return bounds[0] < bounds[3] && bounds[1] < bounds[4] && bounds[2] < bounds[5];
}

}  // namespace

bool valid_frame(const SketchFrame& frame) {
  if (!finite(frame.origin) || !finite(frame.u) || !finite(frame.v) ||
      !finite(frame.normal))
    return false;
  if (std::abs(length(frame.u) - 1) > kAxisTolerance ||
      std::abs(length(frame.v) - 1) > kAxisTolerance ||
      std::abs(length(frame.normal) - 1) > kAxisTolerance)
    return false;
  const double uv = frame.u[0] * frame.v[0] + frame.u[1] * frame.v[1] +
                    frame.u[2] * frame.v[2];
  if (std::abs(uv) > kAxisTolerance) return false;
  const auto handedness = cross(frame.u, frame.v);
  for (int i = 0; i < 3; ++i)
    if (std::abs(handedness[i] - frame.normal[i]) > kAxisTolerance) return false;
  return true;
}

std::optional<SketchFrame> plane_frame(SketchPlane plane) {
  SketchFrame frame;
  frame.origin = {0, 0, 0};
  switch (plane) {
    case SketchPlane::kXy:
      frame.u = {1, 0, 0};
      frame.v = {0, 1, 0};
      frame.normal = {0, 0, 1};
      break;
    case SketchPlane::kXz:
      frame.u = {1, 0, 0};
      frame.v = {0, 0, 1};
      frame.normal = {0, -1, 0};
      break;
    case SketchPlane::kYz:
      frame.u = {0, 1, 0};
      frame.v = {0, 0, 1};
      frame.normal = {1, 0, 0};
      break;
    default:
      return std::nullopt;
  }
  if (!valid_frame(frame)) return std::nullopt;
  return frame;
}

std::optional<SketchFrame> body_frame(const std::array<double, 6>& bounds,
                                      BodyFace face) {
  if (!valid_bounds(bounds)) return std::nullopt;
  const double cx = (bounds[0] + bounds[3]) / 2;
  const double cy = (bounds[1] + bounds[4]) / 2;
  const double cz = (bounds[2] + bounds[5]) / 2;
  SketchFrame frame;
  switch (face) {
    case BodyFace::kTop:
      frame = {{cx, cy, bounds[5]}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
      break;
    case BodyFace::kBottom:
      frame = {{cx, cy, bounds[2]}, {1, 0, 0}, {0, -1, 0}, {0, 0, -1}};
      break;
    case BodyFace::kFront:
      frame = {{cx, bounds[1], cz}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}};
      break;
    case BodyFace::kBack:
      frame = {{cx, bounds[4], cz}, {1, 0, 0}, {0, 0, -1}, {0, 1, 0}};
      break;
    case BodyFace::kRight:
      frame = {{bounds[3], cy, cz}, {0, 1, 0}, {0, 0, 1}, {1, 0, 0}};
      break;
    case BodyFace::kLeft:
      frame = {{bounds[0], cy, cz}, {0, -1, 0}, {0, 0, 1}, {-1, 0, 0}};
      break;
    default:
      return std::nullopt;
  }
  if (!valid_frame(frame)) return std::nullopt;
  return frame;
}

}  // namespace sketchcad