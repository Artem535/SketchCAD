#include "sketchcad/house_levels.h"

#include <cmath>
#include <unordered_map>

namespace sketchcad {
namespace {

bool valid_level(const HouseLevel& level) {
  return std::isfinite(level.elevation) && std::isfinite(level.height) &&
         std::isfinite(level.wall_thickness) && level.height > 0.0 &&
         level.wall_thickness > 0.0;
}

bool valid_position(const Position& p) {
  return std::isfinite(p.x) && std::isfinite(p.y);
}

std::string indexed_error(std::size_t index, const std::string& error) {
  return "level_" + std::to_string(index) + ":" + error;
}

}  // namespace

HouseWalls build_level_walls(const HouseLevel& level) {
  HouseWalls result;
  if (!valid_level(level)) {
    result.error = "invalid_level_dimensions";
    return result;
  }

  const SketchSnapshot snapshot = level.plan.snapshot();
  std::unordered_map<EntityId, Position> points;
  for (const Entity& entity : snapshot.entities) {
    if (const auto* point = std::get_if<SketchPoint>(&entity))
      points.emplace(point->id, point->position);
  }

  for (const Entity& entity : snapshot.entities) {
    if (std::holds_alternative<SketchPoint>(entity)) continue;
    if (const auto* line = std::get_if<SketchLine>(&entity)) {
      if (line->construction) continue;
      const auto start = points.find(line->start);
      const auto end = points.find(line->end);
      if (start == points.end() || end == points.end()) {
        result.walls.clear();
        result.error = "line_endpoint_missing";
        return result;
      }
      if (!valid_position(start->second) || !valid_position(end->second)) {
        result.walls.clear();
        result.error = "invalid_wall_position";
        return result;
      }
      if (start->second.x == end->second.x &&
          start->second.y == end->second.y) {
        result.walls.clear();
        result.error = "degenerate_wall";
        return result;
      }
      PlanWall wall;
      wall.start = start->second;
      wall.end = end->second;
      wall.thickness = level.wall_thickness;
      wall.base_z = level.elevation;
      wall.top_z = level.elevation + level.height;
      result.walls.push_back(wall);
      continue;
    }
    if (const auto* circle = std::get_if<SketchCircle>(&entity)) {
      if (circle->construction) continue;
      result.walls.clear();
      result.error = "unsupported_geometry";
      return result;
    }
    if (const auto* arc = std::get_if<SketchArc>(&entity)) {
      if (arc->construction) continue;
      result.walls.clear();
      result.error = "unsupported_geometry";
      return result;
    }
    if (const auto* spline = std::get_if<SketchSpline>(&entity)) {
      if (spline->construction) continue;
      result.walls.clear();
      result.error = "unsupported_geometry";
      return result;
    }
  }
  return result;
}

HouseWalls build_house_walls(const std::vector<HouseLevel>& levels) {
  HouseWalls result;
  for (std::size_t i = 0; i < levels.size(); ++i) {
    const HouseWalls level_walls = build_level_walls(levels[i]);
    if (!level_walls.ok()) {
      result.walls.clear();
      result.error = indexed_error(i, level_walls.error);
      return result;
    }
    result.walls.insert(result.walls.end(), level_walls.walls.begin(),
                        level_walls.walls.end());
  }
  return result;
}

}  // namespace sketchcad
