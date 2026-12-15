#include "sketchcad/sketch_offset.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRep_Builder.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepOffsetAPI_MakeOffset.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <GeomAbs_CurveType.hxx>
#include <GeomAbs_JoinType.hxx>
#include <Geom_Circle.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "sketchcad/sketch_profile.h"

namespace sketchcad {
namespace {

gp_Pnt point(Position p) { return {p.x, p.y, 0}; }

std::optional<TopoDS_Wire> make_wire(const ProfileLoop& loop) {
  if (loop.edges.empty()) return std::nullopt;
  std::vector<TopoDS_Vertex> vertices;
  vertices.reserve(loop.edges.size());
  BRep_Builder topology;
  for (const auto& edge : loop.edges) {
    vertices.push_back(BRepBuilderAPI_MakeVertex(point(edge.start)).Vertex());
    topology.UpdateVertex(vertices.back(), kProfileEndpointTolerance);
  }
  BRepBuilderAPI_MakeWire wire;
  for (std::size_t i = 0; i < loop.edges.size(); ++i) {
    const auto& edge = loop.edges[i];
    TopoDS_Edge built;
    if (edge.kind == ProfileEdgeKind::kCircle) {
      BRepBuilderAPI_MakeEdge circle(gp_Circ(
          gp_Ax2(point(edge.center), gp_Dir(0, 0, 1)), edge.radius));
      if (!circle.IsDone()) return std::nullopt;
      built = circle.Edge();
      if (edge.sweep_angle < 0) built.Reverse();
    } else if (edge.kind == ProfileEdgeKind::kLine) {
      BRepBuilderAPI_MakeEdge line(vertices[i],
                                  vertices[(i + 1) % vertices.size()]);
      if (!line.IsDone()) return std::nullopt;
      built = line.Edge();
    } else {
      const bool reversed = edge.sweep_angle < 0;
      const double first = reversed ? edge.start_angle + edge.sweep_angle
                                    : edge.start_angle;
      const double last = first + std::abs(edge.sweep_angle);
      Handle(Geom_Circle) circle = new Geom_Circle(
          gp_Ax2(point(edge.center), gp_Dir(0, 0, 1)), edge.radius);
      const auto& a = reversed ? vertices[(i + 1) % vertices.size()] : vertices[i];
      const auto& b = reversed ? vertices[i] : vertices[(i + 1) % vertices.size()];
      BRepBuilderAPI_MakeEdge arc(circle, a, b, first, last);
      if (!arc.IsDone()) return std::nullopt;
      built = arc.Edge();
      if (reversed) built.Reverse();
    }
    wire.Add(built);
    if (!wire.IsDone()) return std::nullopt;
  }
  if (!wire.Wire().Closed() || !BRepCheck_Analyzer(wire.Wire()).IsValid())
    return std::nullopt;
  return wire.Wire();
}

std::optional<TopoDS_Shape> run_offset(const TopoDS_Wire& wire,
                                       double distance,
                                       GeomAbs_JoinType join) {
  try {
    BRepOffsetAPI_MakeOffset maker(wire, join, false);
    maker.Perform(distance, 0.0);
    if (!maker.IsDone()) return std::nullopt;
    maker.Build();
    TopoDS_Shape shape = maker.Shape();
    if (shape.IsNull()) return std::nullopt;
    return shape;
  } catch (const Standard_Failure&) {
    return std::nullopt;
  }
}

std::optional<std::vector<Position>> sample_wire(const TopoDS_Wire& wire) {
  std::vector<Position> points;
  constexpr double kChordTolerance = 0.01;
  BRepTools_WireExplorer explorer(wire);
  for (; explorer.More(); explorer.Next()) {
    const TopoDS_Edge& edge = explorer.Current();
    BRepAdaptor_Curve curve(edge);
    const double first = curve.FirstParameter();
    const double last = curve.LastParameter();
    const bool reversed = edge.Orientation() == TopAbs_REVERSED;
    const double start = reversed ? last : first;
    const double end = reversed ? first : last;
    if (!std::isfinite(first) || !std::isfinite(last)) return std::nullopt;
    int segments = 1;
    const GeomAbs_CurveType type = curve.GetType();
    if (type == GeomAbs_Circle) {
      const double radius = curve.Circle().Radius();
      const double sweep = std::abs(last - first);
      if (radius > 1e-9) {
        const double ratio =
            std::max(-1.0, std::min(1.0, 1.0 - kChordTolerance / radius));
        const double step = 2.0 * std::acos(ratio);
        if (step > 1e-9)
          segments = std::max(1, static_cast<int>(std::ceil(sweep / step)));
      }
    } else if (type != GeomAbs_Line) {
      segments = 32;
    }
    segments = std::clamp(segments, 1, 512);
    for (int index = 0; index <= segments; ++index) {
      const double parameter =
          start + (end - start) * static_cast<double>(index) / segments;
      const gp_Pnt current = curve.Value(parameter);
      const Position position{current.X(), current.Y()};
      if (points.empty() ||
          std::hypot(position.x - points.back().x,
                     position.y - points.back().y) > 1e-7)
        points.push_back(position);
    }
  }
  if (points.size() > 2 &&
      std::hypot(points.front().x - points.back().x,
                 points.front().y - points.back().y) <= 1e-5)
    points.pop_back();
  if (points.size() < 3) return std::nullopt;
  return points;
}

int append_loops(Sketch& target, const TopoDS_Shape& shape) {
  int added = 0;
  for (TopExp_Explorer it(shape, TopAbs_WIRE); it.More(); it.Next()) {
    const auto points = sample_wire(TopoDS::Wire(it.Current()));
    if (!points) continue;
    if (!target.create_polyline(*points, true)) return -1;
    ++added;
  }
  return added;
}

}  // namespace

SketchOffsetResult offset_sketch(const Sketch& source, double distance,
                                 OffsetJoin join) {
  if (!std::isfinite(distance) || std::abs(distance) < 1e-6 ||
      std::abs(distance) > 1e6)
    return std::string("invalid offset distance");
  const ProfileAnalysis profiles = analyze_profiles(source);
  if (!profiles.ready_for_extrude())
    return std::string("source sketch has no valid closed profiles");
  if (profiles.faces.empty())
    return std::string("source sketch has no closed profiles");
  const GeomAbs_JoinType join_type =
      join == OffsetJoin::kRound ? GeomAbs_Arc : GeomAbs_Intersection;
  try {
    Sketch result;
    for (const auto& face : profiles.faces) {
      const auto outer = make_wire(face.outer);
      if (!outer) return std::string("cannot build outer contour wire");
      const auto outer_offset = run_offset(*outer, distance, join_type);
      if (!outer_offset || append_loops(result, *outer_offset) <= 0)
        return std::string("offset collapsed the outer contour");
      for (const auto& hole : face.holes) {
        const auto hole_wire = make_wire(hole);
        if (!hole_wire) return std::string("cannot build hole contour wire");
        const auto hole_offset = run_offset(*hole_wire, -distance, join_type);
        if (!hole_offset) continue;
        if (append_loops(result, *hole_offset) < 0)
          return std::string("cannot add offset hole");
      }
    }
    if (result.entities().empty())
      return std::string("offset produced no geometry");
    const ProfileAnalysis checked = analyze_profiles(result);
    if (!checked.ready_for_extrude())
      return std::string("offset produced invalid profiles");
    return result;
  } catch (const Standard_Failure&) {
    return std::string("offset failed in the geometry kernel");
  }
}

}  // namespace sketchcad
