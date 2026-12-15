#include "sketchcad/extrusion.h"

#include <BRepBndLib.hxx>
#include <BRep_Builder.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBuilderAPI_MakeVertex.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepGProp.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <Geom_Circle.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Pln.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <optional>
#include <numbers>
#include <utility>
#include <vector>

#include "sketchcad/sketch_profile.h"
#include "sketchcad/solver.h"

namespace sketchcad {
namespace {

gp_Pnt point(Position p) { return {p.x, p.y, 0}; }

std::optional<double> join_area_uncertainty(const ProfileFace& face) {
  double perimeter = 0, delta = 0;
  const auto add_loop = [&](const ProfileLoop& loop) {
    for (const auto& edge : loop.edges) {
      if (edge.kind == ProfileEdgeKind::kLine) {
        perimeter += std::hypot(edge.end.x - edge.start.x, edge.end.y - edge.start.y);
      } else if (edge.kind == ProfileEdgeKind::kCircle) {
        perimeter += 2 * std::numbers::pi * edge.radius;
      } else {
        perimeter += edge.radius * std::abs(edge.sweep_angle);
        const auto displacement = [&](Position p, double angle) {
          return std::hypot(p.x - (edge.center.x + edge.radius * std::cos(angle)),
                            p.y - (edge.center.y + edge.radius * std::sin(angle)));
        };
        delta = std::max({delta, displacement(edge.start, edge.start_angle),
                         displacement(edge.end, edge.start_angle + edge.sweep_angle)});
      }
    }
  };
  add_loop(face.outer);
  for (const auto& hole : face.holes) add_loop(hole);
  if (!std::isfinite(delta) || delta > kProfileEndpointTolerance ||
      !std::isfinite(perimeter)) return std::nullopt;
  return perimeter * delta + std::numbers::pi * delta * delta;
}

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

}  // namespace

ExtrusionResult extrude(const Sketch& sketch, double height,
                        bool allow_multiple) {
  if (!std::isfinite(height) || height <= 1e-5 || height > 1e6)
    return ExtrusionError::kInvalidHeight;
  if (check_constraints(sketch).status != SolveStatus::kSolved)
    return ExtrusionError::kUnsatisfiedConstraints;
  const auto profiles = analyze_profiles(sketch);
  if (!profiles.ready_for_extrude()) return ExtrusionError::kInvalidProfile;
  if (profiles.faces.size() != 1 && !allow_multiple)
    return ExtrusionError::kMultipleProfiles;
  try {
    if (profiles.faces.size() > 1) {
      std::vector<TopoDS_Shape> prisms;
      double expected = 0;
      for (const auto& profile : profiles.faces) {
        const auto outer = make_wire(profile.outer);
        if (!outer) return ExtrusionError::kInvalidProfile;
        BRepBuilderAPI_MakeFace face(gp_Pln(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)),
                                    *outer, true);
        for (const auto& loop : profile.holes) {
          const auto hole = make_wire(loop);
          if (!hole) return ExtrusionError::kInvalidProfile;
          face.Add(*hole);
        }
        if (!face.IsDone() || !BRepCheck_Analyzer(face.Face()).IsValid())
          return ExtrusionError::kInvalidProfile;
        BRepPrimAPI_MakePrism prism(face.Face(), gp_Vec(0, 0, height), true);
        if (!prism.IsDone()) return ExtrusionError::kKernelFailure;
        prisms.push_back(prism.Shape());
        expected += profile.area * height;
      }
      TopoDS_Shape combined = prisms.front();
      for (std::size_t index = 1; index < prisms.size(); ++index) {
        BRepAlgoAPI_Fuse fuse(combined, prisms[index]);
        fuse.SetNonDestructive(true);
        fuse.Build();
        if (!fuse.IsDone() || fuse.HasErrors())
          return ExtrusionError::kKernelFailure;
        combined = fuse.Shape();
      }
      if (combined.IsNull() || !BRepCheck_Analyzer(combined).IsValid())
        return ExtrusionError::kInvalidSolid;
      Extrusion result;
      result.shape = combined;
      GProp_GProps properties;
      BRepGProp::VolumeProperties(combined, properties);
      result.volume = properties.Mass();
      if (!std::isfinite(expected) || !std::isfinite(result.volume) ||
          !(result.volume > 0) ||
          std::abs(result.volume - expected) > std::max(1e-6, expected * 1e-4))
        return ExtrusionError::kInvalidSolid;
      Bnd_Box box;
      BRepBndLib::AddOptimal(combined, box, false, false);
      box.Get(result.bounds[0], result.bounds[1], result.bounds[2],
              result.bounds[3], result.bounds[4], result.bounds[5]);
      for (const double value : result.bounds)
        if (!std::isfinite(value)) return ExtrusionError::kInvalidSolid;
      return result;
    }
    const auto& profile = profiles.faces.front();
    const auto area_uncertainty = join_area_uncertainty(profile);
    if (!area_uncertainty) return ExtrusionError::kInvalidProfile;
    const auto outer = make_wire(profile.outer);
    if (!outer) return ExtrusionError::kInvalidProfile;
    BRepBuilderAPI_MakeFace face(gp_Pln(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)),
                                *outer, true);
    for (const auto& loop : profile.holes) {
      const auto hole = make_wire(loop);
      if (!hole) return ExtrusionError::kInvalidProfile;
      face.Add(*hole);
    }
    if (!face.IsDone() || !BRepCheck_Analyzer(face.Face()).IsValid())
      return ExtrusionError::kInvalidProfile;
    BRepPrimAPI_MakePrism prism(face.Face(), gp_Vec(0, 0, height), true);
    if (!prism.IsDone()) return ExtrusionError::kKernelFailure;
    Extrusion result;
    result.shape = prism.Shape();
    if (result.shape.IsNull() || !BRepCheck_Analyzer(result.shape).IsValid())
      return ExtrusionError::kInvalidSolid;
    int solids = 0;
    for (TopExp_Explorer it(result.shape, TopAbs_SOLID); it.More(); it.Next())
      ++solids;
    if (solids != 1) return ExtrusionError::kInvalidSolid;
    GProp_GProps properties;
    BRepGProp::VolumeProperties(result.shape, properties);
    result.volume = properties.Mass();
    const double expected = profile.area * height;
    if (!std::isfinite(expected) || !std::isfinite(result.volume) ||
        !(result.volume > 0) ||
        std::abs(result.volume - expected) >
            std::max({1e-6, expected * 1e-8, *area_uncertainty * height}))
      return ExtrusionError::kInvalidSolid;
    Bnd_Box box;
    BRepBndLib::AddOptimal(result.shape, box, false, false);
    box.Get(result.bounds[0], result.bounds[1], result.bounds[2],
            result.bounds[3], result.bounds[4], result.bounds[5]);
    for (const double value : result.bounds)
      if (!std::isfinite(value)) return ExtrusionError::kInvalidSolid;
    return result;
  } catch (const Standard_Failure&) {
    return ExtrusionError::kKernelFailure;
  }
}

ExtrusionResult extrude_tapered(const Sketch& sketch, double height,
                               double top_scale, bool reversed) {
  if (!std::isfinite(height) || height <= 1e-5 || height > 1e6)
    return ExtrusionError::kInvalidHeight;
  if (!std::isfinite(top_scale) || top_scale <= 0 || top_scale > 100)
    return ExtrusionError::kInvalidTaper;
  if (top_scale == 1.0 && !reversed) return extrude(sketch, height);
  if (check_constraints(sketch).status != SolveStatus::kSolved)
    return ExtrusionError::kUnsatisfiedConstraints;
  const auto profiles = analyze_profiles(sketch);
  if (!profiles.ready_for_extrude()) return ExtrusionError::kInvalidProfile;
  if (profiles.faces.size() != 1) return ExtrusionError::kMultipleProfiles;
  const auto& profile = profiles.faces.front();
  if (!profile.holes.empty()) return ExtrusionError::kInvalidProfile;
  try {
    const auto outer = make_wire(profile.outer);
    if (!outer) return ExtrusionError::kInvalidProfile;
    gp_Trsf scale;
    scale.SetScale(gp_Pnt(0, 0, 0), top_scale);
    BRepBuilderAPI_Transform scaled(*outer, scale, true);
    if (!scaled.IsDone() || scaled.Shape().IsNull())
      return ExtrusionError::kKernelFailure;
    gp_Trsf lift;
    lift.SetTranslation(gp_Vec(0, 0, reversed ? -height : height));
    BRepBuilderAPI_Transform lifted(scaled.Shape(), lift, true);
    if (!lifted.IsDone() || lifted.Shape().IsNull())
      return ExtrusionError::kKernelFailure;
    TopoDS_Wire top;
    try {
      top = TopoDS::Wire(lifted.Shape());
    } catch (const Standard_Failure&) {
      return ExtrusionError::kKernelFailure;
    }
    BRepOffsetAPI_ThruSections loft(true, true, 1e-6);
    loft.AddWire(*outer);
    loft.AddWire(top);
    loft.Build();
    if (!loft.IsDone()) return ExtrusionError::kKernelFailure;
    Extrusion result;
    result.shape = loft.Shape();
    if (result.shape.IsNull() || !BRepCheck_Analyzer(result.shape).IsValid())
      return ExtrusionError::kInvalidSolid;
    int solids = 0;
    for (TopExp_Explorer it(result.shape, TopAbs_SOLID); it.More(); it.Next())
      ++solids;
    if (solids != 1) return ExtrusionError::kInvalidSolid;
    GProp_GProps properties;
    BRepGProp::VolumeProperties(result.shape, properties);
    result.volume = properties.Mass();
    const double end_area = profile.area * top_scale * top_scale;
    const double expected =
        height / 3.0 * (profile.area + end_area +
                        std::sqrt(profile.area * end_area));
    if (!std::isfinite(expected) || !std::isfinite(result.volume) ||
        !(result.volume > 0) ||
        std::abs(result.volume - expected) > std::max(1e-6, expected * 1e-6))
      return ExtrusionError::kInvalidSolid;
    Bnd_Box box;
    BRepBndLib::AddOptimal(result.shape, box, false, false);
    box.Get(result.bounds[0], result.bounds[1], result.bounds[2],
            result.bounds[3], result.bounds[4], result.bounds[5]);
    for (const double value : result.bounds)
      if (!std::isfinite(value)) return ExtrusionError::kInvalidSolid;
    return result;
  } catch (const Standard_Failure&) {
    return ExtrusionError::kKernelFailure;
  }
}

ExtrusionResult place_extrusion(Extrusion local, const SketchFrame& frame) {
  if (!valid_frame(frame) || local.shape.IsNull())
    return ExtrusionError::kKernelFailure;
  try {
    gp_Trsf placement;
    placement.SetValues(frame.u[0], frame.v[0], frame.normal[0], frame.origin[0],
                        frame.u[1], frame.v[1], frame.normal[1], frame.origin[1],
                        frame.u[2], frame.v[2], frame.normal[2], frame.origin[2]);
    BRepBuilderAPI_Transform transform(local.shape, placement, true);
    if (!transform.IsDone()) return ExtrusionError::kKernelFailure;
    Extrusion result;
    result.shape = transform.Shape();
    if (result.shape.IsNull() || !BRepCheck_Analyzer(result.shape).IsValid())
      return ExtrusionError::kInvalidSolid;
    GProp_GProps properties;
    BRepGProp::VolumeProperties(result.shape, properties);
    result.volume = properties.Mass();
    const double tolerance = std::max(1e-6, local.volume * 1e-8);
    if (!std::isfinite(result.volume) || !(result.volume > 0) ||
        std::abs(result.volume - local.volume) > tolerance)
      return ExtrusionError::kInvalidSolid;
    Bnd_Box box;
    BRepBndLib::AddOptimal(result.shape, box, false, false);
    if (box.IsVoid() || box.IsOpen()) return ExtrusionError::kInvalidSolid;
    box.Get(result.bounds[0], result.bounds[1], result.bounds[2],
            result.bounds[3], result.bounds[4], result.bounds[5]);
    for (const double value : result.bounds)
      if (!std::isfinite(value)) return ExtrusionError::kInvalidSolid;
    return result;
  } catch (const Standard_Failure&) {
    return ExtrusionError::kKernelFailure;
  }
}

std::optional<ExtrusionError> ExtrudedPart::update(const Sketch& source,
                                                 double height) {
  auto candidate = extrude(source, height);
  if (const auto* error = std::get_if<ExtrusionError>(&candidate)) return *error;
  Sketch candidate_source = source;
  source_ = std::move(candidate_source);
  result_ = std::get<Extrusion>(std::move(candidate));
  height_ = height;
  return std::nullopt;
}

}  // namespace sketchcad
