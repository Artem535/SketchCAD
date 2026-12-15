#pragma once

#include <TopoDS_Shape.hxx>

#include <array>
#include <optional>
#include <variant>

#include "sketchcad/sketch.h"
#include "sketchcad/sketch_frame.h"

namespace sketchcad {

// Only the optional modeling target exposes OCCT; sketchcad_core stays independent.
struct Extrusion {
  TopoDS_Shape shape;
  double volume = 0;
  std::array<double, 6> bounds{};  // xmin, ymin, zmin, xmax, ymax, zmax (mm).
};

enum class ExtrusionError {
  kInvalidHeight,
  kUnsatisfiedConstraints,
  kInvalidProfile,
  kInvalidTaper,
  kMultipleProfiles,
  kKernelFailure,
  kInvalidSolid,
};

using ExtrusionResult = std::variant<Extrusion, ExtrusionError>;
// allow_multiple accepts several disjoint closed profiles and fuses their
// prisms. Public base extrusions keep rejecting multiple profiles.
ExtrusionResult extrude(const Sketch& sketch, double height,
                        bool allow_multiple = false);
// Extrudes a single solid profile with a uniformly scaled top section. The top
// is centred on the sketch origin; holes and multiple profiles are rejected.
ExtrusionResult extrude_tapered(const Sketch& sketch, double height,
                                double top_scale, bool reversed = false);

// Moves an extrusion built in the sketch's local XY onto its support frame:
// `world = origin + u * x + v * y`, swept along +normal. The returned bounds are
// recomputed in world coordinates. A non-finite or non-rigid frame is a
// kernel failure rather than a silently distorted body.
ExtrusionResult place_extrusion(Extrusion local, const SketchFrame& frame);

class ExtrudedPart {
 public:
  // Nullopt is success; a failure leaves every published parameter unchanged.
  std::optional<ExtrusionError> update(const Sketch& source, double height);
  const std::optional<Extrusion>& result() const { return result_; }
  const std::optional<Sketch>& source() const { return source_; }
  double height() const { return height_; }

 private:
  std::optional<Extrusion> result_;
  std::optional<Sketch> source_;
  double height_ = 0;
};

}  // namespace sketchcad
