#include "sketchcad/part_rebuild.h"

#include "sketchcad/script_rebuild.h"
#include "sketchcad/sketch_pattern.h"
#include "sketchcad/sketch_text.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRep_Tool.hxx>
#include <BRepTools.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_GTransform.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepBuilderAPI_MakeSolid.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <GeomAPI_PointsToBSpline.hxx>
#include <Geom_BSplineCurve.hxx>
#include <NCollection_Array1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Ax3.hxx>
#include <BRepGProp.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>
#include <BRepPrimAPI_MakeTorus.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <NCollection_List.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopExp.hxx>
#include <NCollection_IndexedMap.hxx>
#include <TopTools_ShapeMapHasher.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <BRepTools_WireExplorer.hxx>
#include <GeomAbs_CurveType.hxx>
#include <Geom_Plane.hxx>
#include <gp_Pln.hxx>
#include <BRep_Builder.hxx>
#include <gp_Ax2.hxx>
#include <gp_Quaternion.hxx>
#include <gp_Dir.hxx>
#include <gp_GTrsf.hxx>
#include <gp_Mat.hxx>
#include <gp_Trsf.hxx>
#include <gp_XYZ.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <iostream>
#include <cmath>
#include <numbers>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "sketchcad/solver.h"

namespace sketchcad {
namespace {

constexpr double kThroughPadding = 1e-4;

TopoDS_Face lower_profile(const Extrusion& unit) {
  for (TopExp_Explorer it(unit.shape, TopAbs_FACE); it.More(); it.Next()) {
    Bnd_Box box;
    BRepBndLib::AddOptimal(it.Current(), box, false, false);
    double xmin, ymin, zmin, xmax, ymax, zmax;
    box.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    if (std::abs(zmin) <= 1e-7 && std::abs(zmax) <= 1e-7)
      return TopoDS::Face(it.Current().Oriented(TopAbs_FORWARD));
  }
  return {};
}

// A sketch may contain several disjoint profiles (a pattern grid or a word).
// The unit extrusion is then a compound whose lower faces must all become
// cutting/embossing tools; taking only the first face removes/embosses just
// one glyph or one hole.
TopoDS_Shape lower_profiles(const Extrusion& unit) {
  TopoDS_Compound compound;
  BRep_Builder builder;
  builder.MakeCompound(compound);
  int count = 0;
  for (TopExp_Explorer it(unit.shape, TopAbs_FACE); it.More(); it.Next()) {
    Bnd_Box box;
    BRepBndLib::AddOptimal(it.Current(), box, false, false);
    double xmin, ymin, zmin, xmax, ymax, zmax;
    box.Get(xmin, ymin, zmin, xmax, ymax, zmax);
    if (std::abs(zmin) <= 1e-7 && std::abs(zmax) <= 1e-7) {
      builder.Add(compound, it.Current().Oriented(TopAbs_FORWARD));
      ++count;
    }
  }
  if (count == 0) return {};
  return compound;
}

std::optional<Extrusion> inspect_solid(const TopoDS_Shape& shape) {
  if (shape.IsNull() || !BRepCheck_Analyzer(shape).IsValid()) return std::nullopt;
  int solids = 0;
  for (TopExp_Explorer it(shape, TopAbs_SOLID); it.More(); it.Next()) ++solids;
  if (solids != 1) return std::nullopt;
  Extrusion result;
  result.shape = shape;
  GProp_GProps properties;
  BRepGProp::VolumeProperties(shape, properties);
  result.volume = properties.Mass();
  if (!std::isfinite(result.volume) || result.volume <= 0) return std::nullopt;
  Bnd_Box box;
  BRepBndLib::AddOptimal(shape, box, false, false);
  if (box.IsVoid() || box.IsOpen()) return std::nullopt;
  box.Get(result.bounds[0], result.bounds[1], result.bounds[2],
          result.bounds[3], result.bounds[4], result.bounds[5]);
  for (double value : result.bounds)
    if (!std::isfinite(value)) return std::nullopt;
  return result;
}

// Body mirrors and arrays may leave several disconnected solids in one body.
std::optional<Extrusion> inspect_body_shape(const TopoDS_Shape& shape) {
  if (shape.IsNull()) return std::nullopt;
  int solids = 0;
  double volume = 0;
  for (TopExp_Explorer it(shape, TopAbs_SOLID); it.More(); it.Next()) {
    if (!BRepCheck_Analyzer(it.Current()).IsValid()) return std::nullopt;
    GProp_GProps properties;
    BRepGProp::VolumeProperties(it.Current(), properties);
    const double mass = properties.Mass();
    if (!std::isfinite(mass) || mass <= 0) return std::nullopt;
    volume += mass;
    ++solids;
  }
  if (solids == 0) return std::nullopt;
  Extrusion result;
  result.shape = shape;
  result.volume = volume;
  Bnd_Box box;
  BRepBndLib::AddOptimal(shape, box, false, false);
  if (box.IsVoid() || box.IsOpen()) return std::nullopt;
  box.Get(result.bounds[0], result.bounds[1], result.bounds[2],
          result.bounds[3], result.bounds[4], result.bounds[5]);
  for (double value : result.bounds)
    if (!std::isfinite(value)) return std::nullopt;
  return result;
}

std::optional<Extrusion> fuse_body_shape(const Extrusion& body,
                                         const TopoDS_Shape& tool) {
  if (tool.IsNull()) return std::nullopt;
  BRepAlgoAPI_Fuse operation;
  operation.SetNonDestructive(true);
  NCollection_List<TopoDS_Shape> arguments, tools;
  arguments.Append(body.shape);
  tools.Append(tool);
  operation.SetArguments(arguments);
  operation.SetTools(tools);
  operation.Build();
  if (!operation.IsDone() || operation.HasErrors()) return std::nullopt;
  return inspect_body_shape(operation.Shape());
}

bool collect_opening_faces(
    const TopoDS_Shape& body, const std::array<double, 6>& bounds,
    BodyFace opening, NCollection_List<TopoDS_Shape>& closing) {
  const auto frame = body_frame(bounds, opening);
  if (!frame) return false;
  const gp_Dir target_normal(frame->normal[0], frame->normal[1],
                              frame->normal[2]);
  const gp_Pnt target_origin(frame->origin[0], frame->origin[1],
                              frame->origin[2]);
  for (TopExp_Explorer it(body, TopAbs_FACE); it.More(); it.Next()) {
    const TopoDS_Face face = TopoDS::Face(it.Current());
    BRepAdaptor_Surface surface(face);
    if (surface.GetType() != GeomAbs_Plane) continue;
    const gp_Dir face_normal = surface.Plane().Axis().Direction();
    if (std::abs(face_normal.Dot(target_normal)) < 1.0 - 1e-6) continue;
    GProp_GProps properties;
    BRepGProp::SurfaceProperties(face, properties);
    const gp_Vec delta(target_origin, properties.CentreOfMass());
    if (std::abs(delta.Dot(gp_Vec(target_normal))) > 1e-4) continue;
    closing.Append(face);
  }
  return !closing.IsEmpty();
}

std::optional<Extrusion> build_helix(const PartHelixSweep& helix,
                                     const Sketch* profile) {
  const auto positive = [](double value) {
    return std::isfinite(value) && value > 0;
  };
  if (!positive(helix.radius) || !positive(helix.pitch) ||
      !positive(helix.height))
    return std::nullopt;
  if (!profile && (!positive(helix.width) || !positive(helix.thickness)))
    return std::nullopt;
  TopoDS_Wire base_wire;
  if (profile) {
    const auto unit = extrude(*profile, 1.0, false);
    if (std::holds_alternative<ExtrusionError>(unit))
      return std::nullopt;
    const TopoDS_Face face = lower_profile(std::get<Extrusion>(unit));
    if (face.IsNull()) return std::nullopt;
    base_wire = BRepTools::OuterWire(face);
    if (base_wire.IsNull()) return std::nullopt;
  } else {
    BRepBuilderAPI_MakePolygon polygon;
    const double half_width = helix.width / 2.0;
    const double half_thickness = helix.thickness / 2.0;
    polygon.Add(gp_Pnt(-half_width, -half_thickness, 0.0));
    polygon.Add(gp_Pnt(half_width, -half_thickness, 0.0));
    polygon.Add(gp_Pnt(half_width, half_thickness, 0.0));
    polygon.Add(gp_Pnt(-half_width, half_thickness, 0.0));
    polygon.Close();
    base_wire = polygon.Wire();
  }
  if (base_wire.IsNull()) return std::nullopt;
  const double turns = helix.height / helix.pitch;
  const int sections =
      std::max(16, static_cast<int>(std::ceil(turns * 48.0)) + 1);
  const double sign = helix.right_handed ? 1.0 : -1.0;
  BRepOffsetAPI_ThruSections loft(true, true, 1.0e-6);
  for (int index = 0; index < sections; ++index) {
    const double t = turns * static_cast<double>(index) /
                     static_cast<double>(sections - 1);
    const double angle = 2.0 * std::numbers::pi * t;
    const gp_Pnt center(helix.radius * std::cos(angle),
                        helix.radius * std::sin(angle),
                        sign * helix.pitch * t);
    const gp_Vec tangent(-std::sin(angle), std::cos(angle), 0.0);
    const gp_Vec axial(0.0, 0.0, sign);
    gp_Vec radial = axial.Crossed(tangent);
    if (radial.SquareMagnitude() <= 1e-12) return std::nullopt;
    radial.Normalize();
    // Profile local X -> helix axis, local Y -> radial, local Z -> tangent.
    gp_Trsf section;
    section.SetValues(axial.X(), radial.X(), tangent.X(), center.X(),
                      axial.Y(), radial.Y(), tangent.Y(), center.Y(),
                      axial.Z(), radial.Z(), tangent.Z(), center.Z());
    BRepBuilderAPI_Transform moved(base_wire, section, true);
    if (!moved.IsDone() || moved.Shape().IsNull()) return std::nullopt;
    TopoDS_Wire wire;
    try {
      wire = TopoDS::Wire(moved.Shape());
    } catch (const Standard_Failure&) {
      return std::nullopt;
    }
    loft.AddWire(wire);
  }
  loft.Build();
  if (!loft.IsDone() || loft.Shape().IsNull()) return std::nullopt;
  return inspect_solid(loft.Shape());
}

Sketch cleared_sketch(const Sketch& source, double clearance) {
  if (!(clearance > 0)) return source;
  Sketch result = source;
  for (const auto& [id, entity] : source.entities()) {
    const auto* circle = std::get_if<SketchCircle>(&entity);
    if (!circle) continue;
    if (!result.update_circle(id, circle->center, circle->radius + clearance))
      return source;
  }
  return result;
}

constexpr double kDegreesToRadians = std::numbers::pi / 180.0;

bool has_rotation(const std::array<double, 3>& rotation) {
  return rotation[0] != 0 || rotation[1] != 0 || rotation[2] != 0;
}

// Intrinsic XYZ Euler angles in degrees, applied X then Y then Z about the
// local origin. gp_Trsf multiplication applies the right operand first.
gp_Trsf rotation_transform(const std::array<double, 3>& rotation) {
  gp_Trsf result;
  const gp_Pnt origin(0, 0, 0);
  const gp_Dir axes[3] = {gp_Dir(1, 0, 0), gp_Dir(0, 1, 0), gp_Dir(0, 0, 1)};
  for (int index = 0; index < 3; ++index) {
    if (rotation[index] == 0) continue;
    gp_Trsf step;
    step.SetRotation(gp_Ax1(origin, axes[index]),
                     rotation[index] * kDegreesToRadians);
    result = step * result;
  }
  return result;
}

gp_Vec rotate_vector(const std::array<double, 3>& rotation,
                     const gp_Vec& vector) {
  if (!has_rotation(rotation)) return vector;
  return rotation_transform(rotation).GetRotation().Multiply(vector);
}

// Roto-translation that places a primitive built at its local origin. The
// rotation pivots on that origin, so a tilted cylinder keeps its base centre.
gp_Trsf placement(const std::array<double, 3>& center,
                  const std::array<double, 3>& rotation) {
  gp_Trsf transform = rotation_transform(rotation);
  transform.SetTranslationPart(gp_Vec(center[0], center[1], center[2]));
  return transform;
}

std::optional<TopoDS_Shape> place(const TopoDS_Shape& shape,
                                  const std::array<double, 3>& center,
                                  const std::array<double, 3>& rotation) {
  BRepBuilderAPI_Transform move(shape, placement(center, rotation), true);
  if (!move.IsDone()) return std::nullopt;
  return move.Shape();
}

gp_Dir axis_direction(PrimitiveAxis axis) {
  switch (axis) {
    case PrimitiveAxis::kX: return gp_Dir(1, 0, 0);
    case PrimitiveAxis::kY: return gp_Dir(0, 1, 0);
    case PrimitiveAxis::kZ: return gp_Dir(0, 0, 1);
  }
  return gp_Dir(0, 0, 1);
}

std::optional<TopoDS_Shape> primitive_shape(const PartBoxPrimitive& box) {
  const auto& h = box.half_extents;
  BRepPrimAPI_MakeBox make(gp_Pnt(-h[0], -h[1], -h[2]), 2 * h[0], 2 * h[1],
                           2 * h[2]);
  make.Build();
  if (!make.IsDone()) return std::nullopt;
  return place(make.Shape(), box.center, box.rotation);
}

std::optional<TopoDS_Shape> primitive_shape(
    const PartEllipsoidPrimitive& ellipsoid) {
  BRepPrimAPI_MakeSphere unit(gp_Pnt(0, 0, 0), 1.0);
  unit.Build();
  if (!unit.IsDone()) return std::nullopt;
  const auto& r = ellipsoid.radii;
  gp_GTrsf scale;
  scale.SetVectorialPart(gp_Mat(r[0], 0, 0, 0, r[1], 0, 0, 0, r[2]));
  BRepBuilderAPI_GTransform scaled(unit.Shape(), scale, true);
  if (!scaled.IsDone()) return std::nullopt;
  return place(scaled.Shape(), ellipsoid.center, ellipsoid.rotation);
}

std::optional<TopoDS_Shape> primitive_shape(
    const PartCylinderPrimitive& cylinder) {
  BRepPrimAPI_MakeCylinder make(
      gp_Ax2(gp_Pnt(0, 0, 0), axis_direction(cylinder.axis)),
      cylinder.radius, cylinder.height);
  make.Build();
  if (!make.IsDone()) return std::nullopt;
  return place(make.Shape(), cylinder.center, cylinder.rotation);
}

std::optional<TopoDS_Shape> primitive_shape(const PartTorusPrimitive& torus) {
  BRepPrimAPI_MakeTorus make(gp_Ax2(gp_Pnt(0, 0, 0),
                                    axis_direction(torus.axis)),
                             torus.major_radius, torus.minor_radius);
  make.Build();
  if (!make.IsDone()) return std::nullopt;
  return place(make.Shape(), torus.center, torus.rotation);
}

std::optional<Extrusion> boolean_body(const Extrusion& body,
                                      const TopoDS_Shape& tool, bool cut);

std::optional<Extrusion> wool_body(const Extrusion& body,
                                   const PartWoolPrimitive& wool) {
  const int count = wool.rings * wool.segments;
  if (count <= 0 || count > 256) return std::nullopt;
  const double golden_angle = std::numbers::pi * (3.0 - std::sqrt(5.0));
  const auto& c = wool.center;
  const auto& r = wool.radii;
  std::vector<TopoDS_Shape> bumps;
  bumps.reserve(static_cast<std::size_t>(count));
  for (int index = 0; index < count; ++index) {
    const double z = 1.0 - 2.0 * (index + 0.5) / count;
    const double radius = std::sqrt(std::max(0.0, 1.0 - z * z));
    const double theta = golden_angle * index;
    const double dx = radius * std::cos(theta);
    const double dy = radius * std::sin(theta);
    const double inset = wool.bump_radius * 0.3;
    gp_Vec offset(dx * (r[0] - inset), dy * (r[1] - inset),
                  z * (r[2] - inset));
    offset = rotate_vector(wool.rotation, offset);
    const gp_Pnt center(c[0] + offset.X(), c[1] + offset.Y(),
                        c[2] + offset.Z());
    BRepPrimAPI_MakeSphere sphere(center, wool.bump_radius);
    sphere.Build();
    if (!sphere.IsDone()) return std::nullopt;
    bumps.push_back(sphere.Shape());
  }
  // One boolean over the whole coat is fast and leaves a single face with bump
  // holes, but a body that already carries an unrelated seam (a pad fused to an
  // ellipsoid) can make the multi-tool fuse give up and return a shell per
  // bump. Fall back to one bump at a time, skipping the bump that fails.
  {
    NCollection_List<TopoDS_Shape> arguments, tools;
    arguments.Append(body.shape);
    for (const auto& bump : bumps) tools.Append(bump);
    BRepAlgoAPI_Fuse operation;
    operation.SetNonDestructive(true);
    operation.SetRunParallel(false);
    operation.SetArguments(arguments);
    operation.SetTools(tools);
    operation.Build();
    if (operation.IsDone()) {
      operation.SimplifyResult(true, true);
      if (auto fused = inspect_solid(operation.Shape())) return fused;
    }
  }
  Extrusion current = body;
  int fused = 0;
  for (const auto& bump : bumps) {
    BRepAlgoAPI_Fuse operation(current.shape, bump);
    operation.SetNonDestructive(true);
    operation.SetRunParallel(false);
    operation.Build();
    if (!operation.IsDone()) continue;
    operation.SimplifyResult(true, true);
    auto candidate = inspect_solid(operation.Shape());
    if (!candidate) continue;
    current = std::move(*candidate);
    ++fused;
  }
  if (fused == 0) return std::nullopt;
  return current;
}

// Mirror and pattern duplicate the additive primitive that produced the tip.
std::optional<TopoDS_Shape> primitive_source(const PartDefinition& definition,
                                              FeatureId id) {
  for (const auto& feature : definition.features) {
    if (feature.id != id) continue;
    if (const auto* box = std::get_if<PartBoxPrimitive>(&feature.operation))
      return box->cut ? std::nullopt : primitive_shape(*box);
    if (const auto* ellipsoid =
            std::get_if<PartEllipsoidPrimitive>(&feature.operation))
      return ellipsoid->cut ? std::nullopt : primitive_shape(*ellipsoid);
    if (const auto* cylinder =
            std::get_if<PartCylinderPrimitive>(&feature.operation))
      return cylinder->cut ? std::nullopt : primitive_shape(*cylinder);
    if (const auto* torus = std::get_if<PartTorusPrimitive>(&feature.operation))
      return torus->cut ? std::nullopt : primitive_shape(*torus);
    return std::nullopt;
  }
  return std::nullopt;
}

std::optional<Extrusion> boolean_body(const Extrusion& body,
                                      const TopoDS_Shape& tool, bool cut) {
  if (tool.IsNull()) return std::nullopt;
  TopoDS_Shape shape;
  if (cut) {
    BRepAlgoAPI_Cut operation;
    operation.SetNonDestructive(true);
    NCollection_List<TopoDS_Shape> arguments, tools;
    arguments.Append(body.shape);
    tools.Append(tool);
    operation.SetArguments(arguments);
    operation.SetTools(tools);
    operation.Build();
    if (!operation.IsDone() || operation.HasErrors()) return std::nullopt;
    shape = operation.Shape();
  } else {
    BRepAlgoAPI_Fuse operation;
    operation.SetNonDestructive(true);
    NCollection_List<TopoDS_Shape> arguments, tools;
    arguments.Append(body.shape);
    tools.Append(tool);
    operation.SetArguments(arguments);
    operation.SetTools(tools);
    operation.Build();
    if (!operation.IsDone() || operation.HasErrors()) return std::nullopt;
    shape = operation.Shape();
  }
  return inspect_solid(shape);
}

// Reuse the exact validated profile builder through a unit prism, then sweep
// its lower face along the support normal. This keeps the through-tool padding
// independent of the public extrusion height limit and does not assume that a
// Z-aligned body is being cut.
TopoDS_Shape through_tool(const Extrusion& unit, const SketchFrame& frame,
                          const Extrusion& body) {
  const TopoDS_Shape profile = lower_profiles(unit);
  if (profile.IsNull()) return {};
  // Extent of the body measured along the cutting direction.
  double low = std::numeric_limits<double>::infinity();
  double high = -std::numeric_limits<double>::infinity();
  const std::array<std::array<double, 3>, 8> corners = {{
      {body.bounds[0], body.bounds[1], body.bounds[2]},
      {body.bounds[3], body.bounds[1], body.bounds[2]},
      {body.bounds[0], body.bounds[4], body.bounds[2]},
      {body.bounds[3], body.bounds[4], body.bounds[2]},
      {body.bounds[0], body.bounds[1], body.bounds[5]},
      {body.bounds[3], body.bounds[1], body.bounds[5]},
      {body.bounds[0], body.bounds[4], body.bounds[5]},
      {body.bounds[3], body.bounds[4], body.bounds[5]},
  }};
  for (const auto& corner : corners) {
    const double along = frame.normal[0] * (corner[0] - frame.origin[0]) +
                         frame.normal[1] * (corner[1] - frame.origin[1]) +
                         frame.normal[2] * (corner[2] - frame.origin[2]);
    low = std::min(low, along);
    high = std::max(high, along);
  }
  const double span = high - low + 2 * kThroughPadding;
  if (!std::isfinite(span) || span <= 0) return {};
  // The profile lies in local XY; sweep along its own +Z. The placement below
  // maps local X->u, local Y->v and local Z->normal exactly once.
  BRepPrimAPI_MakePrism prism(profile, gp_Vec(0, 0, span), true);
  if (!prism.IsDone()) return {};
  const double start = low - kThroughPadding;
  const WorldPoint lower = {
      frame.origin[0] + frame.normal[0] * start,
      frame.origin[1] + frame.normal[1] * start,
      frame.origin[2] + frame.normal[2] * start};
  gp_Trsf placement;
  placement.SetValues(frame.u[0], frame.v[0], frame.normal[0], lower[0],
                      frame.u[1], frame.v[1], frame.normal[1], lower[1],
                      frame.u[2], frame.v[2], frame.normal[2], lower[2]);
  BRepBuilderAPI_Transform transform(prism.Shape(), placement, true);
  if (!transform.IsDone()) return {};
  return transform.Shape();
}

TopoDS_Shape emboss_tool(const Extrusion& unit, const SketchFrame& frame,
                        double height) {
  if (!std::isfinite(height) || height <= 0) return {};
  const TopoDS_Shape profile = lower_profiles(unit);
  if (profile.IsNull()) return {};
  BRepPrimAPI_MakePrism prism(profile, gp_Vec(0, 0, height), true);
  if (!prism.IsDone()) return {};
  // Local +Z points outward along the face normal, so the text sits on the
  // surface instead of sinking into it.
  gp_Trsf placement;
  placement.SetValues(frame.u[0], frame.v[0], frame.normal[0], frame.origin[0],
                      frame.u[1], frame.v[1], frame.normal[1], frame.origin[1],
                      frame.u[2], frame.v[2], frame.normal[2], frame.origin[2]);
  BRepBuilderAPI_Transform transform(prism.Shape(), placement, true);
  if (!transform.IsDone()) return {};
  return transform.Shape();
}

TopoDS_Shape bounded_tool(const Extrusion& unit, const SketchFrame& frame,
                          double depth) {
  if (!std::isfinite(depth) || depth <= 0) return {};
  const TopoDS_Shape profile = lower_profiles(unit);
  if (profile.IsNull()) return {};
  const double span = depth + kThroughPadding;
  BRepPrimAPI_MakePrism prism(profile, gp_Vec(0, 0, span), true);
  if (!prism.IsDone()) return {};
  // Start slightly outside the support face and finish exactly at the requested
  // depth inward. Local +Z maps to -normal, so the tool never grows outward.
  const WorldPoint start = {
      frame.origin[0] + frame.normal[0] * kThroughPadding,
      frame.origin[1] + frame.normal[1] * kThroughPadding,
      frame.origin[2] + frame.normal[2] * kThroughPadding};
  gp_Trsf placement;
  placement.SetValues(frame.u[0], frame.v[0], -frame.normal[0], start[0],
                      frame.u[1], frame.v[1], -frame.normal[1], start[1],
                      frame.u[2], frame.v[2], -frame.normal[2], start[2]);
  BRepBuilderAPI_Transform transform(prism.Shape(), placement, true);
  if (!transform.IsDone()) return {};
  return transform.Shape();
}

}  // namespace

std::optional<EdgeReference> describe_straight_edge(const TopoDS_Shape& body, const TopoDS_Shape& edge) {
  try {
    if (body.IsNull() || edge.IsNull() || edge.ShapeType() != TopAbs_EDGE) return std::nullopt;
    NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> members;
    TopExp::MapShapes(body, TopAbs_EDGE, members);
    if (!members.Contains(edge)) return std::nullopt;
    const auto e = TopoDS::Edge(edge);
    if (BRepAdaptor_Curve(e).GetType() != GeomAbs_Line) return std::nullopt;
    TopoDS_Vertex first, last;
    TopExp::Vertices(e, first, last);
    if (first.IsNull() || last.IsNull() || first.IsSame(last)) return std::nullopt;
    Bnd_Box box;
    BRepBndLib::AddOptimal(body, box, false, false);
    if (box.IsVoid() || box.IsOpen()) return std::nullopt;
    double lo[3], hi[3];
    box.Get(lo[0], lo[1], lo[2], hi[0], hi[1], hi[2]);
    const gp_Pnt p = BRep_Tool::Pnt(first), q = BRep_Tool::Pnt(last);
    const double a[3] = {p.X(), p.Y(), p.Z()}, b[3] = {q.X(), q.Y(), q.Z()};
    std::array<double, 3> u, v;
    int varying = 0;
    for (int i = 0; i < 3; ++i) {
      const double span = hi[i] - lo[i];
      if (!std::isfinite(span) || span <= 1e-9) return std::nullopt;
      u[i] = (a[i] - lo[i]) / span;
      v[i] = (b[i] - lo[i]) / span;
      if (std::abs(u[i] - v[i]) > 1e-7) ++varying;
    }
    if (varying != 1) return std::nullopt;
    if (v < u) std::swap(u, v);
    return EdgeReference{u[0], u[1], u[2], v[0], v[1], v[2]};
  } catch (const Standard_Failure&) {
    return std::nullopt;
  }
}
std::optional<TopoDS_Shape> resolve_straight_edge(const TopoDS_Shape& body, const EdgeReference& reference) {
  if (body.IsNull()) return std::nullopt;
  for (const auto value : reference) if (!std::isfinite(value)) return std::nullopt;
  NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> edges;
  TopExp::MapShapes(body, TopAbs_EDGE, edges);
  std::optional<TopoDS_Shape> match;
  for (int i = 1; i <= edges.Extent(); ++i) {
    const auto candidate = describe_straight_edge(body, edges(i));
    if (!candidate) continue;
    bool same = true;
    for (std::size_t j = 0; j < reference.size(); ++j)
      same = same && std::abs((*candidate)[j] - reference[j]) < 1e-7;
    if (same) {
      if (match) return std::nullopt;
      match = edges(i);
    }
  }
  return match;
}

namespace {
std::optional<std::array<double, 6>> reference_body_bounds(
    const TopoDS_Shape& shape) {
  if (shape.IsNull()) return std::nullopt;
  Bnd_Box box;
  BRepBndLib::AddOptimal(shape, box, false, false);
  if (box.IsVoid() || box.IsOpen()) return std::nullopt;
  std::array<double, 6> bounds{};
  box.Get(bounds[0], bounds[1], bounds[2], bounds[3], bounds[4], bounds[5]);
  for (double value : bounds)
    if (!std::isfinite(value)) return std::nullopt;
  return bounds;
}

std::optional<FixedPlane> planar_face_plane(const TopoDS_Face& face) {
  TopLoc_Location location;
  const Handle(Geom_Surface) surface = BRep_Tool::Surface(face, location);
  const Handle(Geom_Plane) geometry = Handle(Geom_Plane)::DownCast(surface);
  if (geometry.IsNull()) return std::nullopt;
  const gp_Pln plane = geometry->Pln().Transformed(location.Transformation());
  gp_Dir normal = plane.Axis().Direction();
  if (face.Orientation() == TopAbs_REVERSED) normal.Reverse();
  Bnd_Box box;
  BRepBndLib::AddOptimal(face, box, false, false);
  if (box.IsVoid() || box.IsOpen()) return std::nullopt;
  double low[3], high[3];
  box.Get(low[0], low[1], low[2], high[0], high[1], high[2]);
  const WorldPoint center{(low[0] + high[0]) / 2.0,
                          (low[1] + high[1]) / 2.0,
                          (low[2] + high[2]) / 2.0};
  const auto frame = canonical_plane_frame(
      center, {normal.X(), normal.Y(), normal.Z()});
  if (!frame) return std::nullopt;
  FixedPlane result;
  result.origin = frame->origin;
  result.normal = frame->normal;
  result.x_axis = frame->u;
  return result;
}

std::optional<FaceReference> face_descriptor(
    const TopoDS_Face& face, const std::array<double, 6>& bounds) {
  const auto plane = planar_face_plane(face);
  if (!plane) return std::nullopt;
  FaceReference result{};
  for (std::size_t index = 0; index < 3; ++index) {
    const double span = bounds[index + 3] - bounds[index];
    if (!(span > 1e-9)) return std::nullopt;
    result[index] = (plane->origin[index] - bounds[index]) / span;
    result[index + 3] = plane->normal[index];
    result[index + 6] = plane->x_axis[index];
  }
  return result;
}
}  // namespace

std::optional<FaceReference> describe_planar_face(const TopoDS_Shape& body,
                                                  const FixedPlane& plane) {
  try {
    if (body.IsNull() || !fixed_plane_frame(plane)) return std::nullopt;
    const auto bounds = reference_body_bounds(body);
    if (!bounds) return std::nullopt;
    std::optional<FaceReference> match;
    for (TopExp_Explorer explorer(body, TopAbs_FACE); explorer.More();
         explorer.Next()) {
      const auto face = TopoDS::Face(explorer.Current());
      const auto candidate = planar_face_plane(face);
      if (!candidate) continue;
      const double alignment =
          candidate->normal[0] * plane.normal[0] +
          candidate->normal[1] * plane.normal[1] +
          candidate->normal[2] * plane.normal[2];
      if (alignment < 1.0 - 1e-4) continue;
      const double dx = candidate->origin[0] - plane.origin[0];
      const double dy = candidate->origin[1] - plane.origin[1];
      const double dz = candidate->origin[2] - plane.origin[2];
      if (std::abs(dx) > 1e-4 || std::abs(dy) > 1e-4 ||
          std::abs(dz) > 1e-4)
        continue;
      const auto descriptor = face_descriptor(face, *bounds);
      if (!descriptor) return std::nullopt;
      if (match) return std::nullopt;
      match = *descriptor;
    }
    return match;
  } catch (const Standard_Failure&) {
    return std::nullopt;
  }
}

std::optional<FixedPlane> resolve_planar_face(const TopoDS_Shape& body,
                                              const FaceReference& reference,
                                              double offset) {
  try {
    if (body.IsNull() || !std::isfinite(offset)) return std::nullopt;
    for (const double value : reference)
      if (!std::isfinite(value)) return std::nullopt;
    const auto bounds = reference_body_bounds(body);
    if (!bounds) return std::nullopt;
    std::optional<FixedPlane> match;
    for (TopExp_Explorer explorer(body, TopAbs_FACE); explorer.More();
         explorer.Next()) {
      const auto face = TopoDS::Face(explorer.Current());
      const auto descriptor = face_descriptor(face, *bounds);
      if (!descriptor) continue;
      bool same = true;
      for (std::size_t index = 0; index < reference.size(); ++index)
        same = same && std::abs((*descriptor)[index] - reference[index]) < 1e-7;
      if (!same) continue;
      if (match) return std::nullopt;
      match = planar_face_plane(face);
    }
    if (!match) return std::nullopt;
    match->origin[0] += match->normal[0] * offset;
    match->origin[1] += match->normal[1] * offset;
    match->origin[2] += match->normal[2] * offset;
    if (!fixed_plane_frame(*match)) return std::nullopt;
    return *match;
  } catch (const Standard_Failure&) {
    return std::nullopt;
  }
}

// The wool coat is a surface treatment: fusing dozens of bump spheres leaves a
// dense, unevenly split face that later booleans reject (a head or a leg fused
// to a coated body came back as two separate solids). Applying every coat after
// the last solid feature keeps placement independent of the order the model
// lists its tools. References that point at a coat resolve to the body under
// it, so later parts and cuts still target the plain body.
FeatureId coat_base(FeatureId body,
                    const std::map<FeatureId, FeatureId>& coats) {
  std::set<FeatureId> seen;
  auto found = coats.find(body);
  while (found != coats.end()) {
    if (!seen.insert(body).second) return 0;
    body = found->second;
    found = coats.find(body);
  }
  return body;
}

PartDefinition coat_last_order(const PartDefinition& definition) {
  std::map<FeatureId, FeatureId> coats;
  for (const auto& feature : definition.features)
    if (const auto* wool = std::get_if<PartWoolPrimitive>(&feature.operation))
      coats[feature.id] = wool->body;
  const auto remap = [&coats](FeatureId body) {
    return coat_base(body, coats);
  };
  std::vector<PartFeature> ordered_features;
  ordered_features.reserve(definition.features.size());
  const auto append = [&](const PartFeature& feature, bool coat) {
    const bool is_coat =
        std::holds_alternative<PartWoolPrimitive>(feature.operation);
    if (is_coat != coat) return;
    PartFeature copy = feature;
    if (auto* sketch = std::get_if<PartSketch>(&copy.operation)) {
      if (sketch->support.is_body() || sketch->support.is_face())
        sketch->support.support = remap(sketch->support.support);
    } else if (auto* cut = std::get_if<PartThroughCut>(&copy.operation)) {
      cut->body = remap(cut->body);
    } else if (auto* cut = std::get_if<PartBoundedCut>(&copy.operation)) {
      cut->body = remap(cut->body);
    } else if (auto* fillet = std::get_if<PartFilletAllEdges>(&copy.operation)) {
      fillet->body = remap(fillet->body);
    } else if (auto* fillet = std::get_if<PartFilletEdges>(&copy.operation)) {
      fillet->body = remap(fillet->body);
    } else if (auto* chamfer = std::get_if<PartChamferAllEdges>(&copy.operation)) {
      chamfer->body = remap(chamfer->body);
    } else if (auto* chamfer = std::get_if<PartChamferEdges>(&copy.operation)) {
      chamfer->body = remap(chamfer->body);
    } else if (auto* shell = std::get_if<PartShell>(&copy.operation)) {
      shell->body = remap(shell->body);
    } else if (auto* mirror = std::get_if<PartBodyMirror>(&copy.operation)) {
      mirror->body = remap(mirror->body);
    } else if (auto* pattern = std::get_if<PartBodyPattern>(&copy.operation)) {
      pattern->body = remap(pattern->body);
    } else if (auto* box = std::get_if<PartBoxPrimitive>(&copy.operation)) {
      box->body = remap(box->body);
    } else if (auto* value = std::get_if<PartEllipsoidPrimitive>(
                   &copy.operation)) {
      value->body = remap(value->body);
    } else if (auto* value = std::get_if<PartCylinderPrimitive>(
                   &copy.operation)) {
      value->body = remap(value->body);
    } else if (auto* value = std::get_if<PartTorusPrimitive>(&copy.operation)) {
      value->body = remap(value->body);
    }
    ordered_features.push_back(std::move(copy));
  };
  FeatureId tip = 0;
  for (const auto& feature : definition.features) {
    if (std::holds_alternative<PartWoolPrimitive>(feature.operation)) continue;
    append(feature, false);
    tip = feature.id;
  }
  // Every coat covers the body as it stands after the last solid feature; a
  // second coat stacks on the first.
  for (const auto& feature : definition.features) {
    if (!std::holds_alternative<PartWoolPrimitive>(feature.operation)) continue;
    PartFeature copy = feature;
    std::get<PartWoolPrimitive>(copy.operation).body = tip;
    ordered_features.push_back(std::move(copy));
    tip = feature.id;
  }
  return PartDefinition{std::move(ordered_features), definition.parameters};
}

PartBuildResult rebuild_part(const PartDefinition& definition) {
  const auto evaluated_parameters = evaluate_parameters(definition.parameters);
  if (const auto* failed = std::get_if<ParameterFailure>(&evaluated_parameters))
    return PartFailure{0, PartError::kInvalidParameter, std::nullopt, *failed};
  const auto& parameter_values = std::get<ParameterValues>(evaluated_parameters);
  if (const auto spec_failure = validate_parameter_values(
          definition.parameter_specs, parameter_values))
    return PartFailure{0, PartError::kInvalidParameter, std::nullopt,
                       *spec_failure};
  PartDefinition bound = definition;
  if (!apply_parameter_bindings(bound, parameter_values))
    return PartFailure{0, PartError::kInvalidParameter};
  std::set<FeatureId> ids;
  for (const auto& feature : bound.features) {
    if (feature.id == 0 || !ids.insert(feature.id).second)
      return PartFailure{feature.id, PartError::kInvalidId};
  }
  std::map<FeatureId, const PartSketch*> sketches;
  std::map<FeatureId, Extrusion> bodies;
  PartBuild result;
  std::map<FeatureId, SketchFrame> frames;
  std::map<std::string, ScriptBuild> script_models;
  std::vector<std::unique_ptr<PartSketch>> owned_sketches;
  const PartDefinition ordered = coat_last_order(bound);
  for (const auto& feature : ordered.features) {
    const auto fail = [&](PartError reason,
                          std::optional<ExtrusionError> detail = std::nullopt) {
      return PartFailure{feature.id, reason, detail};
    };
    const auto target_body = [&](FeatureId id) -> Extrusion* {
      auto it = bodies.find(id);
      return it == bodies.end() ? nullptr : &it->second;
    };
    const auto commit_body = [&](FeatureId previous) {
      if (previous) bodies.erase(previous);
      bodies[feature.id] = result.body;
      result.tip = feature.id;
    };
    try {
      if (const auto* helix = std::get_if<PartHelixSweep>(&feature.operation)) {
        const Sketch* profile_sketch = nullptr;
        if (helix->profile != 0) {
          const auto profile = sketches.find(helix->profile);
          if (profile == sketches.end()) return fail(PartError::kInvalidReference);
          profile_sketch = &profile->second->sketch;
        }
        auto candidate = build_helix(*helix, profile_sketch);
        if (!candidate) return fail(PartError::kInvalidSolid);
        result.body = std::move(*candidate);
        result.tip = feature.id;
        bodies[feature.id] = result.body;
      } else if (const auto* script = std::get_if<PartScriptBody>(&feature.operation)) {
        const std::string prepared = sketchcad::script_with_parameters(
            script->script, bound.parameters, parameter_values);
        auto cached = script_models.find(prepared);
        if (cached == script_models.end()) {
          const auto parsed = sketchcad::parse_script(prepared);
          if (const auto* error = std::get_if<ScriptFailure>(&parsed))
            return PartFailure{feature.id, PartError::kInvalidScript,
                               std::nullopt, std::nullopt, *error};
          const auto built = sketchcad::build_script_model(
              std::get<ScriptProgram>(parsed));
          if (const auto* error = std::get_if<ScriptFailure>(&built))
            return PartFailure{feature.id, PartError::kInvalidScript,
                               std::nullopt, std::nullopt, *error};
          cached = script_models
                       .emplace(prepared,
                                std::get<ScriptBuild>(std::move(built)))
                       .first;
        }
        const auto& build = cached->second;
        if (script->solid < 0 ||
            static_cast<std::size_t>(script->solid) >= build.solids.size()) {
          const std::string message =
              "script produces " + std::to_string(build.solids.size()) +
              " solid(s), but solid/count " +
              std::to_string(script->solid + 1) + " was requested";
          return PartFailure{feature.id, PartError::kInvalidScript,
                             std::nullopt, std::nullopt,
                             ScriptFailure{0, message}};
        }
        auto candidate = inspect_solid(
            build.solids[static_cast<std::size_t>(script->solid)]);
        if (!candidate) return fail(PartError::kInvalidSolid);
        result.body = std::move(*candidate);
        result.tip = feature.id;
        bodies[feature.id] = result.body;
      } else if (const auto* sketch = std::get_if<PartSketch>(&feature.operation)) {
        std::optional<SketchFrame> frame;
        if (sketch->support.is_body()) {
          const auto support_body = bodies.find(sketch->support.support);
          if (support_body == bodies.end())
            return fail(PartError::kInvalidReference);
          frame = body_frame(support_body->second.bounds,
                             sketch->support.face);
          if (!frame) return fail(PartError::kKernelFailure);
        } else if (sketch->support.is_face()) {
          const auto support_body = bodies.find(sketch->support.support);
          if (support_body == bodies.end())
            return fail(PartError::kInvalidReference);
          const auto face = resolve_planar_face(
              support_body->second.shape, sketch->support.face_reference,
              sketch->support.offset);
          if (!face) return fail(PartError::kInvalidReference);
          frame = fixed_plane_frame(*face);
          if (!frame) return fail(PartError::kKernelFailure);
        } else if (sketch->support.is_fixed()) {
          // A fixed world plane may start a body or cut the current one.
          frame = fixed_plane_frame(sketch->support.fixed);
          if (!frame) return fail(PartError::kUnsupportedSequence);
        } else {
          // A datum-plane base sketch only exists before any body.
          if (!bodies.empty()) return fail(PartError::kUnsupportedSequence);
          frame = plane_frame(sketch->support.datum);
          if (!frame) return fail(PartError::kUnsupportedSequence);
        }
        if (check_constraints(sketch->sketch).status != SolveStatus::kSolved)
          return fail(PartError::kInvalidSketch,
                      ExtrusionError::kUnsatisfiedConstraints);
        sketches.emplace(feature.id, sketch);
        frames.emplace(feature.id, *frame);
        result.sketch_origins.emplace(feature.id, frame->origin);
      } else if (const auto* text =
                     std::get_if<PartSketchText>(&feature.operation)) {
        auto generated = make_text_sketch(text->text, text->height);
        if (!generated) return fail(PartError::kInvalidSketch);
        std::optional<SketchFrame> frame;
        SketchSupport support = SketchSupport::plane(SketchPlane::kXy);
        if (text->body) {
          auto* body = target_body(text->body);
          if (!body) return fail(PartError::kInvalidReference);
          support = SketchSupport::body(text->body, text->face);
          frame = body_frame(body->bounds, text->face);
          if (!frame) return fail(PartError::kKernelFailure);
        } else {
          frame = plane_frame(SketchPlane::kXy);
          if (!frame) return fail(PartError::kUnsupportedSequence);
        }
        auto owned = std::make_unique<PartSketch>(
            PartSketch{std::move(*generated), support});
        sketches.emplace(feature.id, owned.get());
        frames.emplace(feature.id, *frame);
        result.sketch_origins.emplace(feature.id, frame->origin);
        owned_sketches.push_back(std::move(owned));
      } else if (const auto* mirror =
                     std::get_if<PartSketchMirror>(&feature.operation)) {
        const auto source = sketches.find(mirror->source);
        if (source == sketches.end()) return fail(PartError::kInvalidReference);
        Sketch derived = source->second->sketch;
        if (!mirror_component(derived, mirror->seeds, mirror->mirror_x))
          return fail(PartError::kInvalidSketch);
        auto owned = std::make_unique<PartSketch>(
            PartSketch{std::move(derived), source->second->support});
        sketches.emplace(feature.id, owned.get());
        frames.emplace(feature.id, frames.at(mirror->source));
        result.sketch_origins.emplace(feature.id,
                                      frames.at(mirror->source).origin);
        owned_sketches.push_back(std::move(owned));
      } else if (const auto* pattern =
                     std::get_if<PartSketchPattern>(&feature.operation)) {
        const auto source = sketches.find(pattern->source);
        if (source == sketches.end()) return fail(PartError::kInvalidReference);
        Sketch derived = source->second->sketch;
        const bool ok =
            pattern->circular
                ? pattern_circular(derived, pattern->seeds, pattern->count,
                                   pattern->center, pattern->step_degrees)
                      .has_value()
                : pattern_linear_seeded(derived, pattern->seeds,
                                        pattern->count, pattern->count_y,
                                        pattern->step_x, pattern->step_y)
                      .has_value();
        if (!ok) return fail(PartError::kInvalidSketch);
        auto owned = std::make_unique<PartSketch>(
            PartSketch{std::move(derived), source->second->support});
        sketches.emplace(feature.id, owned.get());
        frames.emplace(feature.id, frames.at(pattern->source));
        result.sketch_origins.emplace(feature.id,
                                      frames.at(pattern->source).origin);
        owned_sketches.push_back(std::move(owned));
      } else if (const auto* extrusion =
                     std::get_if<PartExtrusion>(&feature.operation)) {
        const auto source = sketches.find(extrusion->sketch);
        if (source == sketches.end()) return fail(PartError::kInvalidReference);
        if (source->second->support.is_body() ||
            (!extrusion->new_body && !bodies.empty()))
          return fail(PartError::kUnsupportedSequence);
        const auto height = extrusion->height.resolve(parameter_values);
        if (const auto* failed = std::get_if<ParameterFailure>(&height))
          return PartFailure{feature.id, PartError::kInvalidParameter,
                             std::nullopt, *failed};
        const bool tapered = extrusion->top_scale != 1.0;
        auto candidate =
            tapered
                ? extrude_tapered(source->second->sketch,
                                  std::get<double>(height),
                                  extrusion->top_scale, extrusion->reversed)
                : extrude(source->second->sketch, std::get<double>(height));
        if (const auto* error = std::get_if<ExtrusionError>(&candidate))
          return fail(PartError::kInvalidSketch, *error);
        const double resolved_height = std::get<double>(height);
        auto placement = frames.at(extrusion->sketch);
        if (extrusion->reversed && !tapered) {
          for (std::size_t axis = 0; axis < 3; ++axis)
            placement.origin[axis] -=
                placement.normal[axis] * resolved_height;
        }
        auto placed = place_extrusion(std::get<Extrusion>(std::move(candidate)),
                                      placement);
        if (const auto* error = std::get_if<ExtrusionError>(&placed))
          return fail(PartError::kKernelFailure, *error);
        result.body = std::get<Extrusion>(std::move(placed));
        result.tip = feature.id;
        bodies[feature.id] = result.body;
      } else if (const auto* fillet = std::get_if<PartFilletAllEdges>(&feature.operation)) {
        auto* target = target_body(fillet->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        if (!std::isfinite(fillet->radius) || fillet->radius <= 0)
          return fail(PartError::kKernelFailure);
        NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> edges;
        TopExp::MapShapes(result.body.shape, TopAbs_EDGE, edges);
        if (edges.IsEmpty()) return fail(PartError::kKernelFailure);
        BRepFilletAPI_MakeFillet operation(result.body.shape);
        for (int i = 1; i <= edges.Extent(); ++i)
          operation.Add(fillet->radius, TopoDS::Edge(edges(i)));
        operation.Build();
        if (!operation.IsDone()) return fail(PartError::kKernelFailure);
        auto candidate = inspect_solid(operation.Shape());
        if (!candidate || candidate->volume >= result.body.volume)
          return fail(PartError::kInvalidSolid);
        result.body = std::move(*candidate);
        commit_body(fillet->body);
      } else if (const auto* fillet = std::get_if<PartFilletEdges>(&feature.operation)) {
        auto* target = target_body(fillet->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        if (!std::isfinite(fillet->radius) || fillet->radius <= 0)
          return fail(PartError::kKernelFailure);
        // Duplicate references would fillet one edge twice, and a reference
        // that is missing or ambiguous must fail instead of picking another
        // edge silently.
        std::set<EdgeReference> unique;
        BRepFilletAPI_MakeFillet operation(result.body.shape);
        for (const auto& reference : fillet->edges) {
          if (!unique.insert(reference).second)
            return fail(PartError::kInvalidReference);
          const auto edge = resolve_straight_edge(result.body.shape, reference);
          if (!edge) return fail(PartError::kInvalidReference);
          operation.Add(fillet->radius, TopoDS::Edge(*edge));
        }
        operation.Build();
        if (!operation.IsDone()) return fail(PartError::kKernelFailure);
        auto candidate = inspect_solid(operation.Shape());
        if (!candidate || candidate->volume >= result.body.volume)
          return fail(PartError::kInvalidSolid);
        result.body = std::move(*candidate);
        commit_body(fillet->body);
      } else if (const auto* chamfer = std::get_if<PartChamferAllEdges>(&feature.operation)) {
        auto* target = target_body(chamfer->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        if (!std::isfinite(chamfer->distance) || chamfer->distance <= 0)
          return fail(PartError::kKernelFailure);
        NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> edges;
        TopExp::MapShapes(result.body.shape, TopAbs_EDGE, edges);
        if (edges.IsEmpty()) return fail(PartError::kKernelFailure);
        BRepFilletAPI_MakeChamfer operation(result.body.shape);
        for (int i = 1; i <= edges.Extent(); ++i)
          operation.Add(chamfer->distance, TopoDS::Edge(edges(i)));
        operation.Build();
        if (!operation.IsDone()) return fail(PartError::kKernelFailure);
        auto candidate = inspect_solid(operation.Shape());
        if (!candidate || candidate->volume >= result.body.volume)
          return fail(PartError::kInvalidSolid);
        result.body = std::move(*candidate);
        commit_body(chamfer->body);
      } else if (const auto* chamfer = std::get_if<PartChamferEdges>(&feature.operation)) {
        auto* target = target_body(chamfer->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        if (!std::isfinite(chamfer->distance) || chamfer->distance <= 0)
          return fail(PartError::kKernelFailure);
        std::set<EdgeReference> unique;
        BRepFilletAPI_MakeChamfer operation(result.body.shape);
        for (const auto& reference : chamfer->edges) {
          if (!unique.insert(reference).second)
            return fail(PartError::kInvalidReference);
          const auto edge = resolve_straight_edge(result.body.shape, reference);
          if (!edge) return fail(PartError::kInvalidReference);
          operation.Add(chamfer->distance, TopoDS::Edge(*edge));
        }
        operation.Build();
        if (!operation.IsDone()) return fail(PartError::kKernelFailure);
        auto candidate = inspect_solid(operation.Shape());
        if (!candidate || candidate->volume >= result.body.volume)
          return fail(PartError::kInvalidSolid);
        result.body = std::move(*candidate);
        commit_body(chamfer->body);
      } else if (const auto* shell = std::get_if<PartShell>(&feature.operation)) {
        auto* target = target_body(shell->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        if (!std::isfinite(shell->thickness) || shell->thickness <= 0)
          return fail(PartError::kKernelFailure);
        NCollection_List<TopoDS_Shape> closing;
        if (!collect_opening_faces(result.body.shape, result.body.bounds,
                                   shell->opening, closing))
          return fail(PartError::kKernelFailure);
        BRepOffsetAPI_MakeThickSolid operation;
        operation.MakeThickSolidByJoin(result.body.shape, closing,
                                       -shell->thickness, 1e-6, BRepOffset_Skin,
                                       false, false, GeomAbs_Intersection, true);
        operation.Build();
        if (!operation.IsDone()) return fail(PartError::kKernelFailure);
        auto candidate = inspect_solid(operation.Shape());
        if (!candidate || candidate->volume >= result.body.volume)
          return fail(PartError::kInvalidSolid);
        result.body = std::move(*candidate);
        commit_body(shell->body);
      } else if (const auto* box = std::get_if<PartBoxPrimitive>(&feature.operation)) {
        const bool starts = box->body == 0 && !box->cut;
        if (!starts && target_body(box->body) == nullptr)
          return fail(PartError::kInvalidReference);
        if (!starts) result.body = *target_body(box->body);
        const auto tool = primitive_shape(*box);
        if (!tool) return fail(PartError::kKernelFailure);
        auto next = starts ? inspect_solid(*tool)
                           : boolean_body(result.body, *tool, box->cut);
        if (!next)
          return fail(starts ? PartError::kInvalidSolid
                             : PartError::kKernelFailure);
        if (!starts && box->cut &&
            result.body.volume - next->volume <=
                std::max(1e-6, result.body.volume * 1e-10))
          return fail(PartError::kIneffectiveCut);
        result.body = std::move(*next);
        commit_body(starts ? 0 : box->body);
      } else if (const auto* ellipsoid =
                     std::get_if<PartEllipsoidPrimitive>(&feature.operation)) {
        const bool first = bodies.empty();
        if (first ? (ellipsoid->body != 0 || ellipsoid->cut)
                  : target_body(ellipsoid->body) == nullptr)
          return fail(PartError::kInvalidReference);
        if (!first) result.body = *target_body(ellipsoid->body);
        const auto tool = primitive_shape(*ellipsoid);
        if (!tool) return fail(PartError::kKernelFailure);
        auto next = first ? inspect_solid(*tool)
                          : boolean_body(result.body, *tool, ellipsoid->cut);
        if (!next)
          return fail(first ? PartError::kInvalidSolid
                            : PartError::kKernelFailure);
        if (!first && ellipsoid->cut &&
            result.body.volume - next->volume <=
                std::max(1e-6, result.body.volume * 1e-10))
          return fail(PartError::kIneffectiveCut);
        result.body = std::move(*next);
        commit_body(first ? 0 : ellipsoid->body);
      } else if (const auto* cylinder =
                     std::get_if<PartCylinderPrimitive>(&feature.operation)) {
        const bool first = bodies.empty();
        if (first ? (cylinder->body != 0 || cylinder->cut)
                  : target_body(cylinder->body) == nullptr)
          return fail(PartError::kInvalidReference);
        if (!first) result.body = *target_body(cylinder->body);
        const auto tool = primitive_shape(*cylinder);
        if (!tool) return fail(PartError::kKernelFailure);
        auto next = first ? inspect_solid(*tool)
                          : boolean_body(result.body, *tool, cylinder->cut);
        if (!next)
          return fail(first ? PartError::kInvalidSolid
                            : PartError::kKernelFailure);
        if (!first && cylinder->cut &&
            result.body.volume - next->volume <=
                std::max(1e-6, result.body.volume * 1e-10))
          return fail(PartError::kIneffectiveCut);
        result.body = std::move(*next);
        commit_body(first ? 0 : cylinder->body);
      } else if (const auto* torus =
                     std::get_if<PartTorusPrimitive>(&feature.operation)) {
        const bool first = bodies.empty();
        if (first ? (torus->body != 0 || torus->cut)
                  : target_body(torus->body) == nullptr)
          return fail(PartError::kInvalidReference);
        if (!first) result.body = *target_body(torus->body);
        const auto tool = primitive_shape(*torus);
        if (!tool) return fail(PartError::kKernelFailure);
        auto next = first ? inspect_solid(*tool)
                          : boolean_body(result.body, *tool, torus->cut);
        if (!next)
          return fail(first ? PartError::kInvalidSolid
                            : PartError::kKernelFailure);
        if (!first && torus->cut &&
            result.body.volume - next->volume <=
                std::max(1e-6, result.body.volume * 1e-10))
          return fail(PartError::kIneffectiveCut);
        result.body = std::move(*next);
        commit_body(first ? 0 : torus->body);
      } else if (const auto* wool =
                     std::get_if<PartWoolPrimitive>(&feature.operation)) {
        auto* target = target_body(wool->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        auto combined = wool_body(result.body, *wool);
        if (!combined) return fail(PartError::kKernelFailure);
        result.body = std::move(*combined);
        commit_body(wool->body);
      } else if (const auto* mirror = std::get_if<PartMirror>(&feature.operation)) {
        auto* target = target_body(mirror->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        const auto source = primitive_source(ordered, mirror->body);
        if (!source) return fail(PartError::kUnsupportedSequence);
        gp_Trsf transform;
        transform.SetMirror(
            gp_Ax2(gp_Pnt(0, 0, 0), axis_direction(mirror->axis)));
        BRepBuilderAPI_Transform moved(*source, transform, true);
        if (!moved.IsDone()) return fail(PartError::kKernelFailure);
        auto next = boolean_body(result.body, moved.Shape(), false);
        if (!next) return fail(PartError::kKernelFailure);
        result.body = std::move(*next);
        commit_body(mirror->body);
      } else if (const auto* pattern = std::get_if<PartPattern>(&feature.operation)) {
        auto* target = target_body(pattern->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        const auto source = primitive_source(ordered, pattern->body);
        if (!source) return fail(PartError::kUnsupportedSequence);
        for (int x = 0; x < pattern->count_x; ++x) {
          for (int y = 0; y < pattern->count_y; ++y) {
            if (x == 0 && y == 0) continue;
            gp_Trsf transform;
            transform.SetTranslation(
                gp_Vec(x * pattern->step_x, y * pattern->step_y, 0));
            BRepBuilderAPI_Transform moved(*source, transform, true);
            if (!moved.IsDone()) return fail(PartError::kKernelFailure);
            auto next = fuse_body_shape(result.body, moved.Shape());
            if (!next) return fail(PartError::kKernelFailure);
            result.body = std::move(*next);
          }
        }
        commit_body(pattern->body);
      } else if (const auto* mirror =
                     std::get_if<PartBodyMirror>(&feature.operation)) {
        auto* target = target_body(mirror->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        gp_Trsf transform;
        transform.SetMirror(
            gp_Ax2(gp_Pnt(0, 0, 0), axis_direction(mirror->axis)));
        BRepBuilderAPI_Transform moved(target->shape, transform, true);
        if (!moved.IsDone()) return fail(PartError::kKernelFailure);
        auto next = fuse_body_shape(*target, moved.Shape());
        if (!next) return fail(PartError::kKernelFailure);
        result.body = std::move(*next);
        commit_body(mirror->body);
      } else if (const auto* pattern =
                     std::get_if<PartBodyPattern>(&feature.operation)) {
        auto* target = target_body(pattern->body);
        if (!target) return fail(PartError::kInvalidReference);
        result.body = *target;
        for (int x = 0; x < pattern->count_x; ++x) {
          for (int y = 0; y < pattern->count_y; ++y) {
            if (x == 0 && y == 0) continue;
            gp_Trsf transform;
            transform.SetTranslation(
                gp_Vec(x * pattern->step_x, y * pattern->step_y, 0));
            BRepBuilderAPI_Transform moved(target->shape, transform, true);
            if (!moved.IsDone()) return fail(PartError::kKernelFailure);
            auto next = fuse_body_shape(result.body, moved.Shape());
            if (!next) return fail(PartError::kKernelFailure);
            result.body = std::move(*next);
          }
        }
        commit_body(pattern->body);
      } else if (const auto* cut = std::get_if<PartBoundedCut>(&feature.operation)) {
        const auto source = sketches.find(cut->sketch);
        auto* target = target_body(cut->body);
        if (source == sketches.end() || !target)
          return fail(PartError::kInvalidReference);
        result.body = *target;
        if ((!source->second->support.is_body() &&
             !source->second->support.is_face() &&
             !source->second->support.is_fixed()) ||
            ((source->second->support.is_body() ||
              source->second->support.is_face()) &&
             source->second->support.support != cut->body))
          return fail(PartError::kUnsupportedSequence);
        const auto& frame = frames.at(cut->sketch);
        const auto& bounds = result.body.bounds;
        const auto resolved_depth = cut->depth.resolve(parameter_values);
        if (const auto* failed = std::get_if<ParameterFailure>(&resolved_depth))
          return PartFailure{feature.id, PartError::kInvalidParameter,
                             std::nullopt, *failed};
        const double depth = std::get<double>(resolved_depth);
        const double extent =
            std::abs(frame.normal[0]) * (bounds[3] - bounds[0]) +
            std::abs(frame.normal[1]) * (bounds[4] - bounds[1]) +
            std::abs(frame.normal[2]) * (bounds[5] - bounds[2]);
        if (!std::isfinite(depth) || depth <= 0 ||
            !std::isfinite(extent) || depth >= extent - 1e-6)
          return fail(PartError::kInvalidDepth);
        const auto unit = extrude(
            cleared_sketch(source->second->sketch, bound.clearance), 1,
            true);
        if (const auto* error = std::get_if<ExtrusionError>(&unit))
          return fail(PartError::kInvalidSketch, *error);
        const auto tool = bounded_tool(std::get<Extrusion>(unit), frame, depth);
        if (tool.IsNull()) return fail(PartError::kKernelFailure);
        BRepAlgoAPI_Cut operation;
        operation.SetNonDestructive(true);
        NCollection_List<TopoDS_Shape> arguments, tools;
        arguments.Append(result.body.shape);
        tools.Append(tool);
        operation.SetArguments(arguments);
        operation.SetTools(tools);
        operation.Build();
        if (!operation.IsDone() || operation.HasErrors())
          return fail(PartError::kKernelFailure);
        auto candidate = inspect_solid(operation.Shape());
        if (!candidate) return fail(PartError::kInvalidSolid);
        const double threshold = std::max(1e-6, result.body.volume * 1e-10);
        if (result.body.volume - candidate->volume <= threshold)
          return fail(PartError::kIneffectiveCut);
        result.body = std::move(*candidate);
        commit_body(cut->body);
      } else if (const auto* boolean =
                     std::get_if<PartBoolean>(&feature.operation)) {
        auto* first = target_body(boolean->body_a);
        auto* second = target_body(boolean->body_b);
        if (!first || !second || boolean->body_a == boolean->body_b)
          return fail(PartError::kInvalidReference);
        result.body = *first;
        TopoDS_Shape combined;
        if (boolean->operation == BooleanOperation::kUnion) {
          BRepAlgoAPI_Fuse operation(first->shape, second->shape);
          operation.SetNonDestructive(true);
          operation.Build();
          if (!operation.IsDone() || operation.HasErrors())
            return fail(PartError::kKernelFailure);
          combined = operation.Shape();
        } else {
          BRepAlgoAPI_Cut operation(first->shape, second->shape);
          operation.SetNonDestructive(true);
          operation.Build();
          if (!operation.IsDone() || operation.HasErrors())
            return fail(PartError::kKernelFailure);
          combined = operation.Shape();
        }
        auto candidate = inspect_solid(combined);
        if (!candidate) return fail(PartError::kInvalidSolid);
        bodies.erase(boolean->body_a);
        bodies.erase(boolean->body_b);
        result.body = std::move(*candidate);
        result.tip = feature.id;
        bodies[feature.id] = result.body;
      } else if (const auto* emboss =
                     std::get_if<PartEmboss>(&feature.operation)) {
        const auto source = sketches.find(emboss->sketch);
        auto* target = target_body(emboss->body);
        if (source == sketches.end() || !target)
          return fail(PartError::kInvalidReference);
        result.body = *target;
        if ((!source->second->support.is_body() &&
             !source->second->support.is_face()) ||
            source->second->support.support != emboss->body)
          return fail(PartError::kUnsupportedSequence);
        const auto resolved = emboss->height.resolve(parameter_values);
        if (const auto* failed = std::get_if<ParameterFailure>(&resolved))
          return PartFailure{feature.id, PartError::kInvalidParameter,
                             std::nullopt, *failed};
        const double height = std::get<double>(resolved);
        if (!std::isfinite(height) || height <= 0)
          return fail(PartError::kInvalidDepth);
        const auto unit = extrude(source->second->sketch, height, true);
        if (const auto* error = std::get_if<ExtrusionError>(&unit))
          return fail(PartError::kInvalidSketch, *error);
        const auto tool =
            emboss_tool(std::get<Extrusion>(unit), frames.at(emboss->sketch),
                        height);
        if (tool.IsNull()) return fail(PartError::kKernelFailure);
        BRepAlgoAPI_Fuse operation;
        operation.SetNonDestructive(true);
        NCollection_List<TopoDS_Shape> arguments, tools;
        arguments.Append(result.body.shape);
        tools.Append(tool);
        operation.SetArguments(arguments);
        operation.SetTools(tools);
        operation.Build();
        if (!operation.IsDone() || operation.HasErrors())
          return fail(PartError::kKernelFailure);
        auto candidate = inspect_solid(operation.Shape());
        if (!candidate || candidate->volume <= result.body.volume)
          return fail(PartError::kInvalidSolid);
        result.body = std::move(*candidate);
        commit_body(emboss->body);
      } else {
        const auto& through = std::get<PartThroughCut>(feature.operation);
        const auto source = sketches.find(through.sketch);
        auto* target = target_body(through.body);
        if (source == sketches.end() || !target)
          return fail(PartError::kInvalidReference);
        result.body = *target;
        if ((!source->second->support.is_body() &&
             !source->second->support.is_face() &&
             !source->second->support.is_fixed()) ||
            ((source->second->support.is_body() ||
              source->second->support.is_face()) &&
             source->second->support.support != through.body))
          return fail(PartError::kUnsupportedSequence);
        const auto unit = extrude(
            cleared_sketch(source->second->sketch, definition.clearance), 1,
            true);
        if (const auto* error = std::get_if<ExtrusionError>(&unit))
          return fail(PartError::kInvalidSketch, *error);
        const auto tool = through_tool(std::get<Extrusion>(unit),
                                       frames.at(through.sketch), result.body);
        if (tool.IsNull()) return fail(PartError::kKernelFailure);
        BRepAlgoAPI_Cut operation;
        // Boolean preparation must not modify topology of the input body.
        operation.SetNonDestructive(true);
        NCollection_List<TopoDS_Shape> arguments, tools;
        arguments.Append(result.body.shape);
        tools.Append(tool);
        operation.SetArguments(arguments);
        operation.SetTools(tools);
        operation.Build();
        if (!operation.IsDone() || operation.HasErrors())
          return fail(PartError::kKernelFailure);
        auto candidate = inspect_solid(operation.Shape());
        if (!candidate) return fail(PartError::kInvalidSolid);
        const double threshold = std::max(1e-6, result.body.volume * 1e-10);
        if (result.body.volume - candidate->volume <= threshold)
          return fail(PartError::kIneffectiveCut);
        result.body = std::move(*candidate);
        commit_body(through.body);
      }
    } catch (const Standard_Failure&) {
      return fail(PartError::kKernelFailure);
    }
  }
  for (const auto& f : ordered.features) {
    auto it = bodies.find(f.id);
    if (it == bodies.end()) continue;
    result.bodies.push_back(it->second);
    result.body_ids.push_back(f.id);
    result.tip = f.id;
  }
  if (result.tip == 0) return PartFailure{0, PartError::kNoBody};
  if (result.bodies.size() == 1) result.body = result.bodies.front();
  if (result.bodies.size() > 1) {
    BRep_Builder builder;
    TopoDS_Compound compound;
    builder.MakeCompound(compound);
    double volume = 0;
    std::array<double, 6> bounds = result.bodies.front().bounds;
    for (const auto& body : result.bodies) {
      builder.Add(compound, body.shape);
      volume += body.volume;
      for (std::size_t index = 0; index < 3; ++index) {
        bounds[index] = std::min(bounds[index], body.bounds[index]);
        bounds[index + 3] = std::max(bounds[index + 3], body.bounds[index + 3]);
      }
    }
    result.body.shape = compound;
    result.body.volume = volume;
    result.body.bounds = bounds;
  }
  return result;
}

std::optional<PartFailure> PartModel::update(const PartDefinition& definition) {
  auto result = rebuild_part(definition);
  if (const auto* error = std::get_if<PartFailure>(&result)) return *error;
  auto candidate = std::make_unique<PartSnapshot>(
      PartSnapshot{definition, std::get<PartBuild>(std::move(result))});
  snapshot_.swap(candidate);
  return std::nullopt;
}


std::vector<std::vector<Position>> face_reference_contours(
    const TopoDS_Shape& shape, const SketchFrame& frame, double tolerance) {
  std::vector<std::vector<Position>> loops;
  if (shape.IsNull() || !valid_frame(frame) || !(tolerance > 0)) return loops;
  const auto local = [&](const gp_Pnt& point) {
    const double dx = point.X() - frame.origin[0];
    const double dy = point.Y() - frame.origin[1];
    const double dz = point.Z() - frame.origin[2];
    return Position{dx * frame.u[0] + dy * frame.u[1] + dz * frame.u[2],
                    dx * frame.v[0] + dy * frame.v[1] + dz * frame.v[2]};
  };
  const auto near = [](const Position& a, const Position& b) {
    return std::hypot(a.x - b.x, a.y - b.y) < 1e-5;
  };
  for (TopExp_Explorer faces(shape, TopAbs_FACE); faces.More(); faces.Next()) {
    const TopoDS_Face face = TopoDS::Face(faces.Current());
    TopLoc_Location location;
    const Handle(Geom_Surface) surface = BRep_Tool::Surface(face, location);
    const Handle(Geom_Plane) plane = Handle(Geom_Plane)::DownCast(surface);
    if (plane.IsNull()) continue;
    gp_Pln geometry = plane->Pln().Transformed(location.Transformation());
    gp_Dir normal = geometry.Axis().Direction();
    if (face.Orientation() == TopAbs_REVERSED) normal.Reverse();
    const gp_Dir frame_normal(frame.normal[0], frame.normal[1],
                              frame.normal[2]);
    if (normal.Dot(frame_normal) < 1.0 - 1e-4) continue;
    const gp_Pnt origin(frame.origin[0], frame.origin[1], frame.origin[2]);
    if (std::abs(gp_Vec(geometry.Location(), origin).Dot(
                     gp_Vec(frame_normal))) > std::max(tolerance, 1e-4))
      continue;
    for (TopExp_Explorer wires(face, TopAbs_WIRE); wires.More();
         wires.Next()) {
      const TopoDS_Wire wire = TopoDS::Wire(wires.Current());
      std::vector<Position> loop;
      BRepTools_WireExplorer explorer(wire);
      for (; explorer.More(); explorer.Next()) {
        const TopoDS_Edge edge = explorer.Current();
        BRepAdaptor_Curve curve(edge);
        const double first = curve.FirstParameter();
        const double last = curve.LastParameter();
        if (!std::isfinite(first) || !std::isfinite(last) || last <= first)
          continue;
        int segments = 16;
        if (curve.GetType() == GeomAbs_Line)
          segments = 1;
        else if (curve.GetType() == GeomAbs_Circle)
          segments = 40;
        std::vector<Position> edge_points;
        edge_points.reserve(static_cast<std::size_t>(segments) + 1);
        for (int index = 0; index <= segments; ++index) {
          const double parameter =
              first + (last - first) * static_cast<double>(index) /
                          static_cast<double>(segments);
          edge_points.push_back(local(curve.Value(parameter)));
        }
        if (!loop.empty() && !edge_points.empty() &&
            near(loop.back(), edge_points.back()) &&
            !near(loop.back(), edge_points.front()))
          std::reverse(edge_points.begin(), edge_points.end());
        for (const Position& point : edge_points) {
          if (loop.empty() || !near(loop.back(), point)) loop.push_back(point);
        }
      }
      while (loop.size() > 1 && near(loop.front(), loop.back()))
        loop.pop_back();
      if (loop.size() >= 3) loops.push_back(std::move(loop));
    }
  }
  return loops;
}

}  // namespace sketchcad
