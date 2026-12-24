#include "house/house_component_eval.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <string_view>

#include "sketchcad/house_declarative.h"
#include "sketchcad/house_levels.h"

namespace sketchcad::house_ai {
namespace {

void count_components(const HouseComponentInstance& instance, int* instances,
                      int* roofs, int* windows, int* doors) {
  if (!instance.component_id.empty()) {
    ++*instances;
    if (instance.component_id.rfind("roof.", 0) == 0) ++*roofs;
    if (instance.component_id.rfind("window.", 0) == 0 ||
        instance.component_id.rfind("glazing.", 0) == 0)
      ++*windows;
    if (instance.component_id.rfind("door.", 0) == 0) ++*doors;
  }
  for (const HouseComponentInstance& child : instance.children)
    count_components(child, instances, roofs, windows, doors);
}

bool starts_with(const std::string& text, const char* prefix) {
  return text.rfind(prefix, 0) == 0;
}

}  // namespace

const HouseComponentInstance* find_house_shell(
    const HouseComponentInstance& instance) {
  if (instance.component_id.rfind("house.", 0) == 0) return &instance;
  for (const HouseComponentInstance& child : instance.children) {
    if (const HouseComponentInstance* found = find_house_shell(child))
      return found;
  }
  return nullptr;
}

bool shell_parameter(const HouseComponentInstance& shell, const char* name,
                     double* value) {
  const auto found = shell.parameters.find(name);
  if (found == shell.parameters.end()) return false;
  try {
    std::size_t consumed = 0;
    const double parsed = std::stod(found->second, &consumed);
    if (consumed != found->second.size() || !std::isfinite(parsed))
      return false;
    *value = parsed;
    return true;
  } catch (...) {
    return false;
  }
}

HouseComponentEval evaluate_component_declaration(
    const std::string& declaration,
    const std::optional<HouseMeasurementBrief>& expected) {
  HouseComponentEval eval;
  const auto compiled = compile_house_declaration(declaration);
  if (!compiled.ok) {
    eval.error = compiled.error;
    eval.issues.push_back(compiled.error);
    return eval;
  }
  eval.compiles = true;
  if (compiled.house.component_root)
    count_components(*compiled.house.component_root, &eval.component_instances,
                     &eval.component_roofs, &eval.windows, &eval.doors);
  for (const HouseLevel& level : compiled.house.levels) {
    for (const HousePlanObject& object : level.objects) {
      if (starts_with(object.type_id, "roof")) ++eval.legacy_roof_objects;
      if (object.type_id == "window" || starts_with(object.type_id, "window_"))
        ++eval.windows;
      if (object.type_id == "door" || starts_with(object.type_id, "door_"))
        ++eval.doors;
    }
  }
  if (expected) {
    eval.dimensions_checked = true;
    if (compiled.house.levels.empty() && compiled.house.component_root) {
      const HouseComponentInstance* shell =
          find_house_shell(*compiled.house.component_root);
      double width = 0.0;
      double depth = 0.0;
      double height = 0.0;
      if (shell != nullptr && shell_parameter(*shell, "width", &width) &&
          shell_parameter(*shell, "depth", &depth) &&
          shell_parameter(*shell, "height", &height)) {
        eval.dimensions_match =
            std::abs(width - expected->width) < 1e-6 &&
            std::abs(depth - expected->depth) < 1e-6 &&
            std::abs(height - expected->wall_height * expected->storeys) <
                1e-6;
      }
    } else {
      const HouseWalls walls = build_house_walls(compiled.house.levels);
      if (!walls.ok()) {
        eval.issues.push_back("wall_bounds_unavailable");
      } else {
        double min_x = std::numeric_limits<double>::infinity();
        double min_y = std::numeric_limits<double>::infinity();
        double max_x = -std::numeric_limits<double>::infinity();
        double max_y = -std::numeric_limits<double>::infinity();
        for (const PlanWall& wall : walls.walls) {
          min_x = std::min({min_x, wall.start.x, wall.end.x});
          min_y = std::min({min_y, wall.start.y, wall.end.y});
          max_x = std::max({max_x, wall.start.x, wall.end.x});
          max_y = std::max({max_y, wall.start.y, wall.end.y});
        }
        const double width = max_x - min_x;
        const double depth = max_y - min_y;
        const double wall_height =
            compiled.house.levels.empty() ? 0.0
                                          : compiled.house.levels.front().height;
        eval.dimensions_match =
            std::abs(width - expected->width) < 1e-6 &&
            std::abs(depth - expected->depth) < 1e-6 &&
            std::abs(wall_height - expected->wall_height) < 1e-6;
      }
    }
  }
  eval.component_score = 0.2;
  if (eval.component_instances > 0) eval.component_score += 0.2;
  if (eval.component_roofs > 0) eval.component_score += 0.3;
  if (eval.dimensions_checked && eval.dimensions_match) eval.component_score += 0.3;
  return eval;
}

}  // namespace sketchcad::house_ai
