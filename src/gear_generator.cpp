#include "sketchcad/gear_generator.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>
#include <utility>
#include <vector>

#include "sketchcad/sketch_profile.h"

namespace sketchcad {
namespace {

constexpr double kPressureAngle = 20.0 * std::numbers::pi_v<double> / 180.0;
constexpr int kFlankSegments = 8;
constexpr int kTipSegments = 4;
constexpr int kRootSegments = 4;

double involute(double angle) { return std::tan(angle) - angle; }

struct GeneratedProfile {
  Sketch sketch;
  double root_radius = 0;
  double tip_radius = 0;
  double center_x = 0;
  double center_y = 0;
};

std::optional<Sketch> circle_sketch(Position center, double radius) {
  Sketch sketch;
  const auto point = sketch.create_point(center);
  if (!point || !std::isfinite(radius) || radius <= 0) return std::nullopt;
  if (!sketch.create_circle(*point, radius)) return std::nullopt;
  return sketch;
}

std::optional<Sketch> ring_sketch(Position center, double inner, double outer) {
  Sketch sketch;
  const auto point = sketch.create_point(center);
  if (!point || !std::isfinite(inner) || inner <= 0 || !std::isfinite(outer) ||
      outer <= inner)
    return std::nullopt;
  if (!sketch.create_circle(*point, outer) ||
      !sketch.create_circle(*point, inner))
    return std::nullopt;
  return sketch;
}

std::optional<GeneratedProfile> gear_profile(const GearParameters& parameters) {
  const double pitch_radius = parameters.module * parameters.teeth / 2.0;
  const double base_radius = pitch_radius * std::cos(kPressureAngle);
  const double tip_radius = pitch_radius + parameters.module;
  const double root_radius = pitch_radius - 1.25 * parameters.module;
  const double step = 2.0 * std::numbers::pi_v<double> / parameters.teeth;
  if (!std::isfinite(pitch_radius) || !std::isfinite(base_radius) ||
      !std::isfinite(tip_radius) || !std::isfinite(root_radius) ||
      root_radius <= 0 || base_radius <= 0 || tip_radius <= root_radius)
    return std::nullopt;

  const double start_radius = std::max(root_radius, base_radius);
  if (start_radius >= tip_radius) return std::nullopt;

  const auto half_angle = [&](double radius) {
    const double alpha = std::acos(std::clamp(base_radius / radius, -1.0, 1.0));
    return std::numbers::pi_v<double> / (2.0 * parameters.teeth) +
           involute(kPressureAngle) - involute(alpha);
  };
  const double start_half = half_angle(start_radius);
  const double tip_half = half_angle(tip_radius);
  if (!std::isfinite(start_half) || !std::isfinite(tip_half) ||
      start_half >= step / 2.0 || tip_half <= 0.0)
    return std::nullopt;

  std::vector<Position> positions;
  positions.reserve(
      static_cast<std::size_t>(parameters.teeth) *
      (2 * (kFlankSegments + 1) + kTipSegments + kRootSegments + 4));
  const auto append = [&](double radius, double angle) {
    const Position point{radius * std::cos(angle), radius * std::sin(angle)};
    if (!positions.empty()) {
      const Position& previous = positions.back();
      if (std::hypot(point.x - previous.x, point.y - previous.y) < 1e-9) return;
    }
    positions.push_back(point);
  };

  for (int tooth = 0; tooth < parameters.teeth; ++tooth) {
    const double phi = tooth * step;
    append(root_radius, phi - start_half);
    if (root_radius < base_radius) append(base_radius, phi - start_half);
    for (int index = 1; index <= kFlankSegments; ++index) {
      const double radius =
          start_radius + (tip_radius - start_radius) * index / kFlankSegments;
      append(radius, phi - half_angle(radius));
    }
    for (int index = 1; index <= kTipSegments; ++index) {
      const double angle =
          phi - tip_half + 2.0 * tip_half * index / kTipSegments;
      append(tip_radius, angle);
    }
    for (int index = kFlankSegments - 1; index >= 0; --index) {
      const double radius =
          start_radius + (tip_radius - start_radius) * index / kFlankSegments;
      append(radius, phi + half_angle(radius));
    }
    if (root_radius < base_radius) append(root_radius, phi + start_half);
    for (int index = 1; index < kRootSegments; ++index) {
      const double angle =
          phi + start_half + (step - 2.0 * start_half) * index / kRootSegments;
      append(root_radius, angle);
    }
  }

  if (positions.size() < 3) return std::nullopt;
  Sketch sketch;
  if (!sketch.create_polyline(positions, true)) return std::nullopt;
  const auto analysis = analyze_profiles(sketch);
  if (!analysis.ready_for_extrude() || analysis.faces.size() != 1)
    return std::nullopt;

  GeneratedProfile profile;
  profile.root_radius = root_radius;
  profile.tip_radius = tip_radius;
  double min_x = std::numeric_limits<double>::infinity();
  double min_y = std::numeric_limits<double>::infinity();
  double max_x = -std::numeric_limits<double>::infinity();
  double max_y = -std::numeric_limits<double>::infinity();
  for (const auto& point : positions) {
    min_x = std::min(min_x, point.x);
    max_x = std::max(max_x, point.x);
    min_y = std::min(min_y, point.y);
    max_y = std::max(max_y, point.y);
  }
  if (!std::isfinite(min_x) || !std::isfinite(min_y) || !std::isfinite(max_x) ||
      !std::isfinite(max_y))
    return std::nullopt;
  profile.center_x = (min_x + max_x) / 2.0;
  profile.center_y = (min_y + max_y) / 2.0;
  profile.sketch = std::move(sketch);
  return profile;
}

}  // namespace

GearError validate_gear_parameters(const GearParameters& parameters) {
  if (parameters.teeth < 8 || parameters.teeth > 120) return GearError::kTeeth;
  if (!std::isfinite(parameters.module) || parameters.module <= 0)
    return GearError::kModule;
  if (!std::isfinite(parameters.face_width) || parameters.face_width <= 0)
    return GearError::kFaceWidth;
  const double pitch_radius = parameters.module * parameters.teeth / 2.0;
  const double root_radius = pitch_radius - 1.25 * parameters.module;
  if (!std::isfinite(root_radius) || root_radius <= 0)
    return GearError::kModule;
  if (!std::isfinite(parameters.bore_diameter) ||
      parameters.bore_diameter < 0.0 ||
      (parameters.bore_diameter > 0.0 &&
       parameters.bore_diameter >= 2.0 * root_radius))
    return GearError::kBore;
  if (!std::isfinite(parameters.hub_protrusion) ||
      parameters.hub_protrusion < 0.0)
    return GearError::kHubProtrusion;
  if (parameters.hub_protrusion > 0.0) {
    if (!std::isfinite(parameters.hub_diameter) ||
        parameters.hub_diameter <= parameters.bore_diameter ||
        parameters.hub_diameter >= 2.0 * root_radius)
      return GearError::kHubDiameter;
  }
  return GearError::kNone;
}

std::optional<PartDefinition> make_gear_part(const GearParameters& parameters) {
  if (validate_gear_parameters(parameters) != GearError::kNone)
    return std::nullopt;
  auto generated = gear_profile(parameters);
  if (!generated) return std::nullopt;

  PartDefinition definition;
  FeatureId next = 1;
  const auto add = [&](auto operation) {
    const FeatureId id = next++;
    definition.features.push_back({id, std::move(operation)});
    return id;
  };

  const auto base_sketch = add(PartSketch{
      std::move(generated->sketch), SketchSupport::plane(SketchPlane::kXy)});
  const double height = parameters.face_width + 2.0 * parameters.hub_protrusion;
  const auto body = add(PartExtrusion{base_sketch, height});
  const Position top_center{-generated->center_x, -generated->center_y};
  const Position bottom_center{-generated->center_x, generated->center_y};
  FeatureId tip = body;

  if (parameters.hub_protrusion > 0.0) {
    const double ring_outer = generated->tip_radius + 2.0;
    const auto top_ring =
        ring_sketch(top_center, parameters.hub_diameter / 2.0, ring_outer);
    if (!top_ring) return std::nullopt;
    const auto top_sketch = add(PartSketch{
        std::move(*top_ring), SketchSupport::body(tip, BodyFace::kTop)});
    const auto top_cut =
        add(PartBoundedCut{top_sketch, tip, parameters.hub_protrusion});
    tip = top_cut;

    const auto bottom_ring =
        ring_sketch(bottom_center, parameters.hub_diameter / 2.0, ring_outer);
    if (!bottom_ring) return std::nullopt;
    const auto bottom_sketch = add(PartSketch{
        std::move(*bottom_ring), SketchSupport::body(tip, BodyFace::kBottom)});
    const auto bottom_cut =
        add(PartBoundedCut{bottom_sketch, tip, parameters.hub_protrusion});
    tip = bottom_cut;
  }

  if (parameters.bore_diameter > 0.0) {
    const auto bore = circle_sketch(top_center, parameters.bore_diameter / 2.0);
    if (!bore) return std::nullopt;
    const auto bore_sketch = add(
        PartSketch{std::move(*bore), SketchSupport::body(tip, BodyFace::kTop)});
    tip = add(PartThroughCut{bore_sketch, tip});
  }

  (void)tip;
  if (!valid_part_definition(definition)) return std::nullopt;
  return definition;
}

}  // namespace sketchcad
