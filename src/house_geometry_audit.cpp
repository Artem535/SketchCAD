#include "sketchcad/house_geometry_audit.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include "sketchcad/house_declarative.h"

namespace sketchcad {
namespace {

constexpr double kTolerance = 1.0;

struct Rect {
  double x0 = 0.0;
  double x1 = 0.0;
  double y0 = 0.0;
  double y1 = 0.0;
};

struct OuterFace {
  double x0 = 0.0;
  double y0 = 0.0;
  double x1 = 0.0;
  double y1 = 0.0;
};

bool near(double a, double b) { return std::abs(a - b) <= kTolerance; }

std::string number(double value) {
  std::ostringstream out;
  out << std::fixed << std::setprecision(0) << value;
  return out.str();
}

std::string level_name(std::size_t index, const HouseLevel& level) {
  return level.name.empty() ? "level " + std::to_string(index) : level.name;
}

bool label_contains(const HousePlanObject& object, const char* text) {
  return object.label.find(text) != std::string::npos;
}

bool auxiliary_roof(const HousePlanObject& object) {
  return label_contains(object, "крыльца") || label_contains(object, "навеса");
}

bool auxiliary_deck(const HousePlanObject& object) {
  return label_contains(object, "навеса");
}

double override_number(const HousePlanObject& object, const char* name,
                       double fallback) {
  const auto found = object.parameter_overrides.find(name);
  if (found == object.parameter_overrides.end()) return fallback;
  try {
    return std::stod(found->second);
  } catch (...) {
    return fallback;
  }
}

Rect object_rect(const HousePlanObject& object) {
  return Rect{object.x - object.width / 2.0, object.x + object.width / 2.0,
              object.y - object.depth / 2.0, object.y + object.depth / 2.0};
}

bool rect_contains(const Rect& rect, double x, double y) {
  return x >= rect.x0 - kTolerance && x <= rect.x1 + kTolerance &&
         y >= rect.y0 - kTolerance && y <= rect.y1 + kTolerance;
}

bool overlaps(double a0, double a1, double b0, double b1) {
  return std::min(a1, b1) - std::max(a0, b0) > kTolerance;
}

bool adjacent(const Rect& a, const Rect& b) {
  const bool x_overlap = overlaps(a.x0, a.x1, b.x0, b.x1);
  const bool y_overlap = overlaps(a.y0, a.y1, b.y0, b.y1);
  return (x_overlap && (near(a.y0, b.y1) || near(a.y1, b.y0))) ||
         (y_overlap && (near(a.x0, b.x1) || near(a.x1, b.x0)));
}

bool same_point(const Position& a, const Position& b) {
  return near(a.x, b.x) && near(a.y, b.y);
}

bool edge_touches_face(double x0, double y0, double x1, double y1,
                       const OuterFace& face) {
  const double dx = face.x1 - face.x0;
  const double dy = face.y1 - face.y0;
  const double length = std::hypot(dx, dy);
  if (!(length > 1e-6)) return false;
  const auto line_distance = [&](double x, double y) {
    return std::abs(dx * (y - face.y0) - dy * (x - face.x0)) / length;
  };
  if (line_distance(x0, y0) > kTolerance || line_distance(x1, y1) > kTolerance)
    return false;
  const auto projection = [&](double x, double y) {
    return (dx * (x - face.x0) + dy * (y - face.y0)) / (length * length);
  };
  double t0 = projection(x0, y0);
  double t1 = projection(x1, y1);
  if (t0 > t1) std::swap(t0, t1);
  return (std::min(1.0, t1) - std::max(0.0, t0)) * length > kTolerance;
}

std::optional<std::vector<OuterFace>> closed_outer_faces(
    const HouseLevel& level) {
  const HouseWalls walls = build_level_walls(level);
  if (!walls.ok() || walls.walls.size() < 3) return std::nullopt;
  const std::vector<PlanWall>& segments = walls.walls;
  for (std::size_t index = 0; index < segments.size(); ++index) {
    if (!same_point(segments[index].end,
                    segments[(index + 1) % segments.size()].start))
      return std::nullopt;
  }
  double area = 0.0;
  for (const PlanWall& wall : segments) {
    area += wall.start.x * wall.end.y - wall.end.x * wall.start.y;
  }
  if (std::abs(area) < 1e-6) return std::nullopt;
  const double half = level.wall_thickness / 2.0;
  const double orientation = area > 0.0 ? 1.0 : -1.0;
  std::vector<OuterFace> faces;
  faces.reserve(segments.size());
  for (const PlanWall& wall : segments) {
    const double dx = wall.end.x - wall.start.x;
    const double dy = wall.end.y - wall.start.y;
    const double length = std::hypot(dx, dy);
    if (!(length > 1e-6)) return std::nullopt;
    const double nx = orientation * dy / length;
    const double ny = -orientation * dx / length;
    faces.push_back(OuterFace{wall.start.x + nx * half,
                              wall.start.y + ny * half, wall.end.x + nx * half,
                              wall.end.y + ny * half});
  }
  return faces;
}

bool main_roof_type(const HousePlanObject& object) {
  return object.type_id == "roof_gable_y" || object.type_id == "roof_gable_x" ||
         object.type_id == "roof_gable_carport" || object.type_id == "roof" ||
         object.type_id == "roof_lean_to";
}

bool gable_roof_type(const HousePlanObject& object) {
  return object.type_id == "roof_gable_y" || object.type_id == "roof_gable_x" ||
         object.type_id == "roof_gable_carport";
}

std::optional<Rect> rectangular_outer_rect(const HouseLevel& level) {
  const HouseWalls walls = build_level_walls(level);
  if (!walls.ok() || walls.walls.size() != 4) return std::nullopt;
  double min_x = 0.0, max_x = 0.0, min_y = 0.0, max_y = 0.0;
  bool first = true;
  for (const PlanWall& wall : walls.walls) {
    for (const Position& point : {wall.start, wall.end}) {
      if (first) {
        min_x = max_x = point.x;
        min_y = max_y = point.y;
        first = false;
      } else {
        min_x = std::min(min_x, point.x);
        max_x = std::max(max_x, point.x);
        min_y = std::min(min_y, point.y);
        max_y = std::max(max_y, point.y);
      }
    }
  }
  if (first) return std::nullopt;
  bool bottom = false, top = false, left = false, right = false;
  for (const PlanWall& wall : walls.walls) {
    const bool horizontal = near(wall.start.y, wall.end.y);
    const bool vertical = near(wall.start.x, wall.end.x);
    if (horizontal) {
      if (near(wall.start.y, min_y)) bottom = true;
      if (near(wall.start.y, max_y)) top = true;
    } else if (vertical) {
      if (near(wall.start.x, min_x)) left = true;
      if (near(wall.start.x, max_x)) right = true;
    } else {
      return std::nullopt;
    }
  }
  if (!(bottom && top && left && right)) return std::nullopt;
  const double half = level.wall_thickness / 2.0;
  return Rect{min_x - half, max_x + half, min_y - half, max_y + half};
}

void audit_roof_coverage(const HouseLevel& level, std::size_t index,
                         const Rect& outer, std::vector<std::string>& issues) {
  std::vector<const HousePlanObject*> roofs;
  for (const HousePlanObject& object : level.objects) {
    if (!main_roof_type(object) || auxiliary_roof(object)) continue;
    roofs.push_back(&object);
  }
  if (roofs.empty()) return;
  const double corners[4][2] = {{outer.x0, outer.y0},
                                {outer.x0, outer.y1},
                                {outer.x1, outer.y0},
                                {outer.x1, outer.y1}};
  for (const auto& corner : corners) {
    const bool covered = std::any_of(
        roofs.begin(), roofs.end(), [&corner](const HousePlanObject* roof) {
          return rect_contains(object_rect(*roof), corner[0], corner[1]);
        });
    if (!covered) {
      issues.push_back("roof_coverage: " + level_name(index, level) +
                       " roof does not cover wall corner (" +
                       number(corner[0]) + ", " + number(corner[1]) + ") mm");
      return;
    }
  }
}

void audit_roof_coverage_faces(const HouseLevel& level, std::size_t index,
                               const std::vector<OuterFace>& faces,
                               std::vector<std::string>& issues) {
  std::vector<const HousePlanObject*> roofs;
  for (const HousePlanObject& object : level.objects) {
    if (!main_roof_type(object) || auxiliary_roof(object)) continue;
    roofs.push_back(&object);
  }
  if (roofs.empty()) return;
  for (const OuterFace& face : faces) {
    for (const double t : {0.0, 0.25, 0.5, 0.75, 1.0}) {
      const double x = face.x0 + (face.x1 - face.x0) * t;
      const double y = face.y0 + (face.y1 - face.y0) * t;
      const bool covered = std::any_of(
          roofs.begin(), roofs.end(), [x, y](const HousePlanObject* roof) {
            return rect_contains(object_rect(*roof), x, y);
          });
      if (!covered) {
        issues.push_back("roof_coverage: " + level_name(index, level) +
                         " roof does not cover wall face point (" + number(x) +
                         ", " + number(y) + ") mm");
        return;
      }
    }
  }
}

void audit_gable_ridge(const HouseLevel& level, std::size_t index,
                       std::vector<std::string>& issues) {
  std::vector<double> ridge_heights;
  for (const HousePlanObject& object : level.objects) {
    if (!gable_roof_type(object) || auxiliary_roof(object)) continue;
    double ridge = object.sill + object.height;
    if (object.type_id == "roof_gable_carport") {
      ridge -= override_number(object, "thickness", 180.0);
    }
    ridge_heights.push_back(ridge);
  }
  if (ridge_heights.empty()) return;
  for (const HousePlanObject& object : level.objects) {
    if (object.type_id != "gable_panel" && object.type_id != "gable_infill") {
      continue;
    }
    if (auxiliary_roof(object)) continue;
    const double top = object.sill + object.height;
    const bool matches =
        std::any_of(ridge_heights.begin(), ridge_heights.end(),
                    [top](double ridge) { return near(top, ridge); });
    if (!matches) {
      issues.push_back("gable_ridge: " + level_name(index, level) +
                       " gable top " + number(top) +
                       " mm does not match a roof ridge");
    }
  }
}

void audit_trim(const HouseLevel& level, std::size_t index,
                std::vector<std::string>& issues) {
  for (const HousePlanObject& trim : level.objects) {
    if (trim.type_id != "roof_trim_gable_y" &&
        trim.type_id != "roof_trim_gable_carport") {
      continue;
    }
    if (auxiliary_roof(trim)) continue;
    const std::string roof_type = trim.type_id == "roof_trim_gable_carport"
                                      ? "roof_gable_carport"
                                      : "roof_gable_y";
    const HousePlanObject* roof = nullptr;
    double best_distance = 0.0;
    for (const HousePlanObject& candidate : level.objects) {
      if (candidate.type_id != roof_type || auxiliary_roof(candidate)) continue;
      const double distance =
          std::hypot(candidate.x - trim.x, candidate.y - trim.y);
      if (roof == nullptr || distance < best_distance) {
        roof = &candidate;
        best_distance = distance;
      }
    }
    if (roof == nullptr) {
      issues.push_back("trim_orphan: " + level_name(index, level) +
                       " trim has no matching roof");
      continue;
    }
    const double protrusion = override_number(trim, "protrusion", 20.0);
    const double expected_width = roof->width + 2.0 * protrusion;
    const double expected_depth = roof->depth + 2.0 * protrusion;
    if (!near(trim.x, roof->x) || !near(trim.y, roof->y) ||
        !near(trim.width, expected_width) ||
        !near(trim.depth, expected_depth)) {
      issues.push_back("trim_extent: " + level_name(index, level) +
                       " trim does not cover the roof extent");
    }
    if (trim.sill + trim.height + kTolerance < roof->sill + roof->height) {
      issues.push_back("trim_extent: " + level_name(index, level) +
                       " trim top is below roof top");
    }
  }
}

void audit_deck_wall_anchor(const HouseLevel& level, std::size_t index,
                            const Rect& outer,
                            std::vector<std::string>& issues) {
  for (const HousePlanObject& object : level.objects) {
    if (object.type_id != "porch_deck" && object.type_id != "porch") continue;
    if (auxiliary_deck(object)) continue;
    const Rect rect = object_rect(object);
    const bool attached = (near(rect.x1, outer.x0) &&
                           overlaps(rect.y0, rect.y1, outer.y0, outer.y1)) ||
                          (near(rect.x0, outer.x1) &&
                           overlaps(rect.y0, rect.y1, outer.y0, outer.y1)) ||
                          (near(rect.y1, outer.y0) &&
                           overlaps(rect.x0, rect.x1, outer.x0, outer.x1)) ||
                          (near(rect.y0, outer.y1) &&
                           overlaps(rect.x0, rect.x1, outer.x0, outer.x1));
    if (!attached) {
      issues.push_back("deck_wall_anchor: " + level_name(index, level) +
                       " deck does not touch an outer wall face");
    }
  }
}

void audit_deck_wall_anchor_faces(const HouseLevel& level, std::size_t index,
                                  const std::vector<OuterFace>& faces,
                                  std::vector<std::string>& issues) {
  for (const HousePlanObject& object : level.objects) {
    if (object.type_id != "porch_deck" && object.type_id != "porch") continue;
    if (auxiliary_deck(object)) continue;
    const Rect rect = object_rect(object);
    bool attached = false;
    for (const OuterFace& face : faces) {
      if (edge_touches_face(rect.x0, rect.y0, rect.x1, rect.y0, face) ||
          edge_touches_face(rect.x1, rect.y0, rect.x1, rect.y1, face) ||
          edge_touches_face(rect.x1, rect.y1, rect.x0, rect.y1, face) ||
          edge_touches_face(rect.x0, rect.y1, rect.x0, rect.y0, face)) {
        attached = true;
        break;
      }
    }
    if (!attached) {
      issues.push_back("deck_wall_anchor: " + level_name(index, level) +
                       " deck does not touch an outer wall face");
    }
  }
}

void audit_steps(const HouseLevel& level, std::size_t index,
                 std::vector<std::string>& issues) {
  struct Node {
    const HousePlanObject* object = nullptr;
    bool deck = false;
    Rect rect;
  };
  std::vector<Node> nodes;
  for (const HousePlanObject& object : level.objects) {
    if (object.type_id == "porch_step") {
      nodes.push_back(Node{&object, false, object_rect(object)});
    } else if (object.type_id == "porch_deck" || object.type_id == "porch") {
      nodes.push_back(Node{&object, true, object_rect(object)});
    }
  }
  if (nodes.empty()) return;
  std::vector<std::vector<std::size_t>> links(nodes.size());
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    for (std::size_t j = i + 1; j < nodes.size(); ++j) {
      if (!adjacent(nodes[i].rect, nodes[j].rect)) continue;
      links[i].push_back(j);
      links[j].push_back(i);
    }
  }
  std::vector<bool> visited(nodes.size(), false);
  for (std::size_t start = 0; start < nodes.size(); ++start) {
    if (visited[start]) continue;
    std::vector<std::size_t> component;
    std::vector<std::size_t> stack{start};
    visited[start] = true;
    while (!stack.empty()) {
      const std::size_t current = stack.back();
      stack.pop_back();
      component.push_back(current);
      for (const std::size_t next : links[current]) {
        if (visited[next]) continue;
        visited[next] = true;
        stack.push_back(next);
      }
    }
    const bool has_deck =
        std::any_of(component.begin(), component.end(),
                    [&nodes](std::size_t i) { return nodes[i].deck; });
    const bool has_step =
        std::any_of(component.begin(), component.end(),
                    [&nodes](std::size_t i) { return !nodes[i].deck; });
    if (has_step && !has_deck) {
      issues.push_back("step_floating: " + level_name(index, level) +
                       " stair run is not attached to a deck");
    }
    for (const std::size_t i : component) {
      if (nodes[i].deck) continue;
      for (const std::size_t j : links[i]) {
        if (!nodes[j].deck) continue;
        const HousePlanObject& step = *nodes[i].object;
        const HousePlanObject& deck = *nodes[j].object;
        const double step_top = step.sill + step.height;
        const double deck_bottom = deck.sill;
        const double deck_top = deck.sill + deck.height;
        if (step_top < deck_bottom - kTolerance ||
            step_top > deck_top + kTolerance) {
          issues.push_back("step_deck_gap: " + level_name(index, level) +
                           " step top " + number(step_top) +
                           " mm is outside deck range [" + number(deck_bottom) +
                           ", " + number(deck_top) + "] mm");
        }
      }
    }
  }
}

}  // namespace

HouseGeometryAudit audit_house_geometry(const HouseProject& house) {
  HouseGeometryAudit audit;
  for (std::size_t index = 0; index < house.levels.size(); ++index) {
    const HouseLevel& level = house.levels[index];
    const std::optional<Rect> outer = rectangular_outer_rect(level);
    const std::optional<std::vector<OuterFace>> faces =
        closed_outer_faces(level);
    if (outer) {
      audit_roof_coverage(level, index, *outer, audit.issues);
    } else if (faces) {
      audit_roof_coverage_faces(level, index, *faces, audit.issues);
    }
    if (faces) {
      audit_deck_wall_anchor_faces(level, index, *faces, audit.issues);
    } else if (outer) {
      audit_deck_wall_anchor(level, index, *outer, audit.issues);
    }
    audit_gable_ridge(level, index, audit.issues);
    audit_trim(level, index, audit.issues);
    audit_steps(level, index, audit.issues);
  }
  return audit;
}

HouseGeometryAudit audit_house_declaration(std::string_view declaration) {
  const HouseDeclarationResult compiled =
      compile_house_declaration(declaration);
  HouseGeometryAudit audit;
  if (!compiled.ok) {
    audit.compiled = false;
    return audit;
  }
  return audit_house_geometry(compiled.house);
}

}  // namespace sketchcad
