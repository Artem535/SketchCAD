#include "house/house_component_style.h"

#include <optional>
#include <string_view>

#include "sketchcad/house_materials.h"

namespace sketchcad {
namespace {

std::string house_slot_for_component_slot(std::string_view slot) {
  if (slot == "roof") return "roof";
  if (slot == "wall") return "wall";
  if (slot == "panel") return "panel";
  if (slot == "plinth") return "plinth";
  if (slot == "slab") return "slab";
  if (slot == "trim") return "trim";
  if (slot == "glass") return "glass";
  if (slot == "frame") return "window_frame";
  if (slot == "door") return "wood_frame";
  if (slot == "gutter") return "trim";
  if (slot == "porch") return "wood_frame";
  if (slot == "column") return "window_frame";
  if (slot == "railing") return "trim";
  if (slot == "masonry") return "wall";
  if (slot == "cap") return "trim";
  if (slot == "fabric") return "trim";
  if (slot == "accent") return "accent";
  return {};
}

std::optional<QColor> material_color(std::string_view material_id) {
  const HouseMaterial* material = find_house_material(material_id);
  if (material == nullptr) return std::nullopt;
  const QColor color(QString::fromStdString(material->base_color));
  if (!color.isValid()) return std::nullopt;
  return color;
}

std::optional<QColor> color_for_slot(
    const HouseComponentGeometry& geometry,
    const std::map<std::string, std::string>& material_assignments,
    const std::string& slot) {
  const auto override_material = geometry.materials.find(slot);
  if (override_material != geometry.materials.end()) {
    if (const auto color = material_color(override_material->second))
      return color;
  }
  const std::string house_slot = house_slot_for_component_slot(slot);
  if (house_slot.empty()) return std::nullopt;
  const auto assignment = material_assignments.find(house_slot);
  if (assignment == material_assignments.end()) return std::nullopt;
  return material_color(assignment->second);
}

}  // namespace

QColor house_component_color(
    const HouseComponentGeometry& geometry,
    const HouseComponentLibrary& library,
    const std::map<std::string, std::string>& material_assignments,
    const QColor& fallback) {
  if (const HouseComponentDefinition* definition =
          library.find(geometry.component_id, geometry.version)) {
    for (const std::string& slot : definition->material_slots) {
      if (const auto color =
              color_for_slot(geometry, material_assignments, slot))
        return *color;
    }
  }
  for (const auto& [slot, material] : geometry.materials) {
    (void)material;
    if (const auto color = color_for_slot(geometry, material_assignments, slot))
      return *color;
  }
  return fallback;
}

}  // namespace sketchcad
