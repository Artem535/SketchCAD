#pragma once

#include <QJsonObject>

#include <optional>
#include <string>
#include <vector>

namespace sketchcad::house_ai {

// Structured estimates from a reference photo. Dimensions are millimetres;
// values without a trustworthy scale are assumptions, not measurements.
struct HouseMeasurementBrief {
  double width = 0.0;
  double depth = 0.0;
  double wall_height = 0.0;
  int storeys = 1;
  std::optional<double> wall_thickness;
  std::string roof_kind = "unknown";
  std::string roof_ridge = "y";
  double roof_rise = 0.0;
  double roof_overhang = 0.0;
  std::string facade = "unknown";
  int window_count = 0;
  int door_count = 0;
  std::optional<double> window_width;
  std::optional<double> window_height;
  std::optional<double> door_width;
  std::optional<double> door_height;
  double confidence = 0.0;
  bool has_confidence = false;
  std::vector<std::string> assumptions;
};

// Validates the measurement tool arguments and fills the brief. Unknown keys
// and out-of-range values are rejected.
bool parse_house_measurements(const QJsonObject& object,
                              HouseMeasurementBrief* brief,
                              std::string* error);

// Deterministic baseline: turns a validated brief into house-decl with a file
// roof component. Returns an empty string when the brief cannot be rendered.
std::string house_declaration_from_measurements(
    const HouseMeasurementBrief& brief);

}  // namespace sketchcad::house_ai
