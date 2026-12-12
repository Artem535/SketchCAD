#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <variant>
#include <vector>

#include "sketchcad/constraint.h"

namespace sketchcad {
struct SketchPoint {
  EntityId id;
  Position position;
  bool construction = false;
  bool operator==(const SketchPoint&) const = default;
};
struct SketchLine {
  EntityId id;
  EntityId start;
  EntityId end;
  bool construction = false;
  bool operator==(const SketchLine&) const = default;
};
struct SketchCircle {
  EntityId id;
  EntityId center;
  double radius;
  bool construction = false;
  bool operator==(const SketchCircle&) const = default;
};
struct SketchArc {
  EntityId id;
  EntityId center;
  double radius;
  double start_angle;
  double sweep_angle;
  bool construction = false;
  bool operator==(const SketchArc&) const = default;
};
// A smooth interpolating curve through ordered fit points. The points are
// ordinary SketchPoint entities, so dragging or constraining a vertex moves
// the curve; the geometry is derived, never stored.
inline constexpr std::size_t kSplineMaxPoints = 128;
struct SketchSpline {
  EntityId id;
  std::vector<EntityId> points;
  bool closed = false;
  bool construction = false;
  bool operator==(const SketchSpline&) const = default;
};
using Entity = std::variant<SketchPoint, SketchLine, SketchCircle, SketchArc,
                            SketchSpline>;
struct Polyline {
  std::vector<EntityId> points;
  std::vector<EntityId> lines;
  bool operator==(const Polyline&) const = default;
};
struct SketchSnapshot {
  std::vector<Entity> entities;
  std::vector<Constraint> constraints;
  EntityId next_id = 1;
};
class Sketch {
 public:
  Sketch() = default;
  SketchSnapshot snapshot() const;
  static std::optional<Sketch> from_snapshot(const SketchSnapshot&);
  void swap(Sketch&) noexcept;
  Sketch(const Sketch&) = default;
  Sketch(Sketch&&) = default;
  Sketch& operator=(const Sketch&);
  Sketch& operator=(Sketch&&);
  std::optional<EntityId> create_point(Position, bool construction = false);
  std::optional<EntityId> create_line(EntityId start, EntityId end,
                                      bool construction = false);
  std::optional<EntityId> create_circle(EntityId center, double radius,
                                        bool construction = false);
  std::optional<EntityId> create_arc(EntityId center, double radius,
                                     double start_angle, double sweep_angle,
                                     bool construction = false);
  // Creates a smooth spline through `positions` and its fit points
  // transactionally. A closed spline drops a repeated final position.
  std::optional<EntityId> create_spline(std::span<const Position> positions,
                                        bool closed = false,
                                        bool construction = false);
  // Creates a spline over existing fit points, for the drawing tool that has
  // already resolved snapped vertices.
  std::optional<EntityId> create_spline_from_points(
      std::span<const EntityId> points, bool closed = false,
      bool construction = false);
  // Replaces the fit-point references and closure of an existing spline.
  bool update_spline(EntityId, std::span<const EntityId> points, bool closed);
  // Inserts a fit point on segment `segment` at local parameter `t`.
  bool insert_spline_point(EntityId spline, std::size_t segment, double t);
  bool update_point(EntityId, Position);
  bool update_line(EntityId, EntityId start, EntityId end);
  bool update_circle(EntityId, EntityId center, double radius);
  bool update_arc(EntityId, EntityId center, double radius, double start_angle,
                  double sweep_angle);
  bool set_construction(EntityId, bool);
  // Turns a circle into an arc in place: same ID, centre, radius and
  // construction flag (trim, sketch-editing.adoc).
  bool circle_to_arc(EntityId, double start_angle, double sweep_angle);
  // Erases an entity or a constraint. Entities referenced by another
  // entity or by a constraint are kept.
  bool erase(EntityId);
  std::optional<Entity> entity(EntityId) const;
  const std::map<EntityId, Entity>& entities() const { return entities_; }
  std::optional<Polyline> create_polyline(std::span<const Position>,
                                          bool closed = false,
                                          bool construction = false);
  std::optional<Polyline> create_rectangle(Position origin, double width,
                                           double height,
                                           bool construction = false);

  std::optional<EntityId> add_constraint(ConstraintKind kind, EntityId first,
                                         EntityId second = 0);
  // Bind an arc start/end to an explicit endpoint of a line.
  std::optional<EntityId> add_arc_tangency(ConstraintKind kind, EntityId line,
                                           EntityId arc, EntityId endpoint);
  // `reference` adds a reference dimension (U10): length, point-point
  // distance or radius only; not solver input.
  std::optional<EntityId> add_dimension(ConstraintKind kind, EntityId first,
                                        EntityId second, double value,
                                        bool reference = false);
  // Changes a dimension's value without solving.
  // Sets the driving value; a non-empty expression binds it to part
  // parameters. A plain numeric edit passes no expression and clears it.
  bool set_dimension(EntityId id, double value,
                     std::string expression = {});
  // Moves a dimension (U09); nullopt returns it to automatic placement.
  bool set_dimension_placement(EntityId id,
                               std::optional<DimensionPlacement> placement);
  std::optional<Constraint> constraint(EntityId) const;
  const std::map<EntityId, Constraint>& constraints() const {
    return constraints_;
  }
  std::vector<EntityId> constraints_of(EntityId entity) const;

  // Content equality: entities and constraints, not the allocator.
  bool operator==(const Sketch& other) const;

 private:
  bool is_point(EntityId) const;
  std::optional<EntityId> allocate();
  bool valid_dimension(const Constraint&, double value) const;
  std::optional<EntityId> insert(Entity);
  std::map<EntityId, Entity> entities_;
  std::map<EntityId, Constraint> constraints_;
  // Zero denotes exhaustion, not the next usable ID.
  EntityId next_id_ = 1;
};
}  // namespace sketchcad
