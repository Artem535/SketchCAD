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

std::optional<SketchFrame> fixed_plane_frame(const FixedPlane& plane) {
  const auto finite = [](const WorldDirection& v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
  };
  if (!finite(plane.origin) || !finite(plane.normal) || !finite(plane.x_axis))
    return std::nullopt;
  const auto length = [](const WorldDirection& v) {
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  };
  const double normal_length = length(plane.normal);
  if (normal_length < 1e-9) return std::nullopt;
  SketchFrame frame;
  frame.origin = plane.origin;
  frame.normal = {plane.normal[0] / normal_length,
                  plane.normal[1] / normal_length,
                  plane.normal[2] / normal_length};
  const double projection = plane.x_axis[0] * frame.normal[0] +
                            plane.x_axis[1] * frame.normal[1] +
                            plane.x_axis[2] * frame.normal[2];
  WorldDirection u{plane.x_axis[0] - frame.normal[0] * projection,
                   plane.x_axis[1] - frame.normal[1] * projection,
                   plane.x_axis[2] - frame.normal[2] * projection};
  const double u_length = length(u);
  if (u_length < 1e-9) return std::nullopt;
  frame.u = {u[0] / u_length, u[1] / u_length, u[2] / u_length};
  frame.v = {frame.normal[1] * frame.u[2] - frame.normal[2] * frame.u[1],
             frame.normal[2] * frame.u[0] - frame.normal[0] * frame.u[2],
             frame.normal[0] * frame.u[1] - frame.normal[1] * frame.u[0]};
  if (!valid_frame(frame)) return std::nullopt;
  return frame;
}

std::optional<SketchFrame> canonical_plane_frame(
    const WorldPoint& origin, const WorldDirection& normal) {
  if (!finite(origin) || !finite(normal)) return std::nullopt;
  const double length = std::sqrt(normal[0] * normal[0] +
                                  normal[1] * normal[1] +
                                  normal[2] * normal[2]);
  if (length < kAxisTolerance) return std::nullopt;
  WorldDirection reference{1, 0, 0};
  // A face normal along X uses Y; the sign keeps the frame identical to the
  // semantic body faces (right: +Y, left: -Y).
  if (std::abs(normal[0] / length) > 0.999) {
    reference = {0, normal[0] >= 0 ? 1.0 : -1.0, 0};
  }
  return fixed_plane_frame(FixedPlane{origin, normal, reference});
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