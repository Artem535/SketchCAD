#include "sketchcad/house_shell_polygon.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>

namespace sketchcad {
namespace {

std::string number(double value) {
  std::ostringstream output;
  output << std::setprecision(12) << value;
  return output.str();
}

}  // namespace

std::optional<std::string> house_shell_polygon_component_line(
    const std::vector<Position>& vertices,
    const HouseShellPolygonOptions& options) {
  if (!(options.wall_height > 0.0) || !(options.wall_thickness > 0.0) ||
      options.material.empty() || options.alias.empty())
    return std::nullopt;
  std::vector<Position> points = vertices;
  if (points.size() > 1 &&
      std::fabs(points.back().x - points.front().x) < 1e-6 &&
      std::fabs(points.back().y - points.front().y) < 1e-6)
    points.pop_back();
  if (points.size() < 3 || points.size() > 16) return std::nullopt;
  double min_x = points.front().x, max_x = points.front().x;
  double min_y = points.front().y, max_y = points.front().y;
  for (const Position& point : points) {
    if (!std::isfinite(point.x) || !std::isfinite(point.y))
      return std::nullopt;
    min_x = std::min(min_x, point.x);
    max_x = std::max(max_x, point.x);
    min_y = std::min(min_y, point.y);
    max_y = std::max(max_y, point.y);
  }
  const double width = max_x - min_x;
  const double depth = max_y - min_y;
  if (!(width > 0.0) || !(depth > 0.0)) return std::nullopt;
  for (Position& point : points) {
    point.x -= min_x;
    point.y -= min_y;
  }
  double area = 0.0;
  for (std::size_t i = 0; i < points.size(); ++i) {
    const Position& a = points[i];
    const Position& b = points[(i + 1) % points.size()];
    area += a.x * b.y - b.x * a.y;
  }
  if (std::fabs(area) < 1e-6) return std::nullopt;
  std::ostringstream line;
  line << "component house.shell_polygon 1.0.0 as " << options.alias
       << " set n " << points.size();
  for (std::size_t i = 0; i < 16; ++i) {
    const Position point =
        i < points.size() ? points[i] : Position{0.0, 0.0};
    line << " set x" << i << " " << number(point.x);
    line << " set y" << i << " " << number(point.y);
  }
  line << " set width " << number(width)
       << " set depth " << number(depth)
       << " set height " << number(options.wall_height)
       << " set wall_thickness " << number(options.wall_thickness)
       << " material wall " << options.material;
  return line.str();
}

std::optional<std::vector<Position>> closed_sketch_contour(
    const Sketch& sketch) {
  std::vector<SketchLine> lines;
  std::map<EntityId, Position> positions;
  for (const auto& [id, entity] : sketch.entities()) {
    if (const auto* point = std::get_if<SketchPoint>(&entity)) {
      positions[id] = point->position;
      continue;
    }
    if (const auto* line = std::get_if<SketchLine>(&entity)) {
      if (!line->construction) lines.push_back(*line);
      continue;
    }
    // Curved non-construction entities are not a polygon contour.
    const bool construction =
        (std::get_if<SketchCircle>(&entity) &&
         std::get_if<SketchCircle>(&entity)->construction) ||
        (std::get_if<SketchArc>(&entity) &&
         std::get_if<SketchArc>(&entity)->construction) ||
        (std::get_if<SketchSpline>(&entity) &&
         std::get_if<SketchSpline>(&entity)->construction);
    if (!construction) return std::nullopt;
  }
  if (lines.empty()) return std::nullopt;
  std::map<EntityId, std::vector<EntityId>> adjacency;
  for (const SketchLine& line : lines) {
    if (line.start == line.end) return std::nullopt;
    adjacency[line.start].push_back(line.end);
    adjacency[line.end].push_back(line.start);
  }
  for (const auto& [point, neighbors] : adjacency) {
    if (neighbors.size() != 2 || !positions.contains(point))
      return std::nullopt;
  }
  std::vector<EntityId> order;
  EntityId previous = 0;
  EntityId current = adjacency.begin()->first;
  for (std::size_t guard = 0; guard <= lines.size(); ++guard) {
    order.push_back(current);
    const auto& neighbors = adjacency.at(current);
    const EntityId next = neighbors[0] == previous ? neighbors[1] : neighbors[0];
    previous = current;
    current = next;
    if (current == order.front()) break;
    if (order.size() > lines.size()) return std::nullopt;
  }
  if (current != order.front() || order.size() != lines.size())
    return std::nullopt;
  std::vector<Position> contour;
  contour.reserve(order.size());
  for (EntityId id : order) contour.push_back(positions.at(id));
  return contour;
}

}  // namespace sketchcad
