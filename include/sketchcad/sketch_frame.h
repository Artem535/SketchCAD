#pragma once

#include <array>
#include <cmath>
#include <optional>

namespace sketchcad {

// Millimetres in world space. Sketch model coordinates stay local 2D XY; the
// solver never sees world coordinates.
using WorldPoint = std::array<double, 3>;
using WorldDirection = std::array<double, 3>;

// Fixed model datum planes. They do not depend on any body.
enum class SketchPlane { kXy, kXz, kYz };

// A planar support fixed in world space, e.g. picked from an arbitrary planar
// face. It is not bound to a topological face: editing the body does not move
// it (stable topological naming is a separate decision).
struct FixedPlane {
  WorldPoint origin{0, 0, 0};
  WorldDirection normal{0, 0, 1};
  WorldDirection x_axis{1, 0, 0};
  bool operator==(const FixedPlane&) const = default;
};

// Semantic planar supports of the current solid. These are bounding-box planes,
// not persistent names of arbitrary OCCT faces.
enum class BodyFace { kTop, kBottom, kFront, kBack, kRight, kLeft };

// Orthonormal right-handed frame: world = origin + u * x + v * y, and every
// sweep along the sketch normal follows +normal.
struct SketchFrame {
  WorldPoint origin{0, 0, 0};
  WorldDirection u{1, 0, 0};
  WorldDirection v{0, 1, 0};
  WorldDirection normal{0, 0, 1};

  WorldPoint to_world(const std::array<double, 2>& local) const {
    return {origin[0] + u[0] * local[0] + v[0] * local[1],
            origin[1] + u[1] * local[0] + v[1] * local[1],
            origin[2] + u[2] * local[0] + v[2] * local[1]};
  }
  WorldDirection direction() const { return normal; }
  bool operator==(const SketchFrame&) const = default;
};

// Orthonormal, right-handed and finite. Anything else is rejected rather than
// silently normalized, so a stored frame never drifts from its origin.
bool valid_frame(const SketchFrame& frame);

// Global XY is the only frame that is not persisted as a chosen plane.
std::optional<SketchFrame> plane_frame(SketchPlane plane);

// Orthonormalizes a fixed plane: n = normalize(normal),
// u = normalize(x_axis - n*(x_axis . n)), v = n x u. Degenerate, non-finite or
// parallel data is rejected instead of being silently corrected.
std::optional<SketchFrame> fixed_plane_frame(const FixedPlane& plane);

// Deterministic frame for a chosen planar face: the origin is supplied by the
// caller (normally the face bounding-box centre) and the X axis follows the
// normal. Axis-aligned normals reproduce body_frame orientations.
std::optional<SketchFrame> canonical_plane_frame(const WorldPoint& origin,
                                                 const WorldDirection& normal);

// Origin is the body bounding box center projected onto the named face, so a
// profile centered on the local origin stays centered after a resize.
std::optional<SketchFrame> body_frame(const std::array<double, 6>& bounds,
                                      BodyFace face);

}  // namespace sketchcad