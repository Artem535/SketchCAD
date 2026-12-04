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

// Origin is the body bounding box center projected onto the named face, so a
// profile centered on the local origin stays centered after a resize.
std::optional<SketchFrame> body_frame(const std::array<double, 6>& bounds,
                                      BodyFace face);

}  // namespace sketchcad