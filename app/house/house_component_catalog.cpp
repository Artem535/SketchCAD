#include "house/house_component_catalog.h"

#include <filesystem>
#include <iomanip>
#include <sstream>
#include <string>
#include <variant>

namespace sketchcad::house_components {
namespace {

const char* parameter_type_name(PartParameterType type) {
  switch (type) {
    case PartParameterType::kLength:
      return "length";
    case PartParameterType::kNumber:
      return "number";
    case PartParameterType::kInteger:
      return "integer";
    case PartParameterType::kBoolean:
      return "boolean";
    case PartParameterType::kEnum:
      return "enum";
    case PartParameterType::kString:
      return "string";
  }
  return "number";
}

std::string value_text(double value) {
  std::ostringstream output;
  output << std::setprecision(12) << value;
  return output.str();
}

}  // namespace

std::filesystem::path root() {
#ifdef SKETCHCAD_SOURCE_DIR
  return std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components";
#else
  return std::filesystem::current_path() / "house-components";
#endif
}

std::optional<HouseComponentLibrary> load(std::string* error) {
  const auto loaded = load_house_component_library(root());
  if (const auto* failure = std::get_if<HouseComponentError>(&loaded)) {
    if (error) *error = failure->message;
    return std::nullopt;
  }
  return std::get<HouseComponentLibrary>(loaded);
}

std::string catalog_text() {
  std::ostringstream output;
  output << "HOUSE COMPONENT LIBRARY (read-only)\n"
         << "Use a component in house-decl with: component ID VERSION as ALIAS "
            "[in PARENT use SLOT] [anchor ANCHOR] [at X Y Z] [rot RX RY RZ] "
            "[set NAME EXPR] [bind NAME EXPR] [material SLOT MATERIAL]...\n"
         << "Legacy declarations need footprint and walls; a house-only "
            "declaration can omit them and use house.shell for walls.\n"
         << "Orientation: gable.panel is already vertical; use rot 0 for it. "
            "window.*/glazing.* and door.* are XY models; rotate 90 around X "
            "to stand them up. roof.gable_carport height is the main roof rise; "
            "its carport slope drop is computed from width/carport_width. "
            "gable.panel's local origin is the base center: place it at the wall "
            "center and wall height, rot 0. window.* is frame-only: add "
            "glazing.panel at the same placement/rotation/size for every window. "
            "scene.* are schematic box placeholders: do not use them in a "
            "full-house photo reproduction. site.*/porch.* local origins are centered; "
            "place them by X/Y center. site.paving only where the photo visibly shows a "
            "driveway or walkway; component_carport has one driveway under the carport; "
            "do not invent extra paths. For an L-shaped house use house.shell_l with "
            "notch_width/notch_depth; do not approximate it with a rectangle. "
            "For a confirmed sketch contour use house.shell_polygon (up to 16 "
            "vertices) and do not alter its n/x0..y15/width/depth/height.\n";
  std::string error;
  const auto library = load(&error);
  if (!library) {
    output << "Library unavailable: " << error << "\n";
    return output.str();
  }
  for (const HouseComponentDefinition& component : library->components()) {
    output << "\n[" << component.category << "] " << component.id << " "
           << component.version << " - " << component.title << "\n";
    if (!component.parameters.empty()) {
      output << "  parameters:";
      for (const PartParameterSpec& parameter : component.parameters) {
        output << " " << parameter.name << "("
               << parameter_type_name(parameter.type);
        const auto value = component.parameter_defaults.find(parameter.name);
        if (value != component.parameter_defaults.end())
          output << ", default=" << value_text(value->second);
        if (parameter.minimum)
          output << ", min=" << value_text(*parameter.minimum);
        if (parameter.maximum)
          output << ", max=" << value_text(*parameter.maximum);
        output << ", "
               << (parameter.role == PartParameterRole::kDerived ? "derived"
                                                                 : "input")
               << ")";
      }
      output << "\n";
    }
    if (!component.material_slots.empty()) {
      output << "  material_slots:";
      for (const std::string& slot : component.material_slots)
        output << " " << slot;
      output << "\n";
    }
    if (!component.anchors.empty()) {
      output << "  anchors:";
      for (const HouseComponentAnchor& anchor : component.anchors)
        output << " " << anchor.id;
      output << "\n";
    }
    if (!component.uses.empty()) {
      output << "  uses:";
      for (const HouseComponentUse& use : component.uses)
        output << " " << use.id << "=" << use.component << "@" << use.version;
      output << "\n";
    }
  }
  return output.str();
}

}  // namespace sketchcad::house_components
