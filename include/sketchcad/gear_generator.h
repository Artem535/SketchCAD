#pragma once

#include <optional>

#include "sketchcad/part_definition.h"

namespace sketchcad {

// Parameters of a simple external spur gear generated in Part mode. The
// pressure angle is fixed at 20 degrees; the profile is a polyline
// approximation of the involute flanks. The gear axis is +Z and its base is
// at z = 0.
struct GearParameters {
  int teeth = 18;
  double module = 1.5;
  double face_width = 14.0;
  double bore_diameter = 12.4;
  double hub_diameter = 22.0;
  double hub_protrusion = 2.0;
  bool operator==(const GearParameters&) const = default;
};

enum class GearError {
  kNone,
  kTeeth,
  kModule,
  kFaceWidth,
  kBore,
  kHubDiameter,
  kHubProtrusion,
  kProfile,
};

GearError validate_gear_parameters(const GearParameters& parameters);

// Builds a complete part definition for a standalone gear from ordinary
// sketch/extrusion/cut features. Returns nullopt when the parameters or the
// generated profile are invalid.
std::optional<PartDefinition> make_gear_part(const GearParameters& parameters);

}  // namespace sketchcad
