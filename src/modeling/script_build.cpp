#include "sketchcad/script_rebuild.h"
#include "sketchcad/sketch_frame.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Fuse.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakePolygon.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <BRepCheck_Analyzer.hxx>
#include <BRepFilletAPI_MakeChamfer.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepOffsetAPI_MakeThickSolid.hxx>
#include <BRepOffsetAPI_ThruSections.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <BRep_Builder.hxx>
#ifdef SKETCHCAD_HAS_STEP
#include <IFSelect_ReturnStatus.hxx>
#include <Interface_Static.hxx>
#include <STEPControl_StepModelType.hxx>
#include <STEPControl_Writer.hxx>
#endif
#include <BRep_Tool.hxx>
#include <BRepTools.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>
#include <NCollection_IndexedMap.hxx>
#include <NCollection_List.hxx>
#include <Poly_Triangle.hxx>
#include <Poly_Triangulation.hxx>
#include <TopLoc_Location.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <system_error>
#include <utility>
#include <vector>

namespace sketchcad {
namespace {

ScriptFailure failure(const std::string& message) {
  return ScriptFailure{0, message};
}

std::optional<TopoDS_Shape> fuse(const std::vector<TopoDS_Shape>& shapes) {
  if (shapes.empty()) return std::nullopt;
  if (shapes.size() == 1) return shapes.front();
  TopoDS_Shape result = shapes.front();
  for (std::size_t index = 1; index < shapes.size(); ++index) {
    BRepAlgoAPI_Fuse operation;
    operation.SetNonDestructive(true);
    NCollection_List<TopoDS_Shape> arguments;
    NCollection_List<TopoDS_Shape> tools;
    arguments.Append(result);
    tools.Append(shapes[index]);
    operation.SetArguments(arguments);
    operation.SetTools(tools);
    operation.Build();
    if (!operation.IsDone() || operation.HasErrors() || operation.Shape().IsNull())
      return std::nullopt;
    result = operation.Shape();
  }
  return result;
}

std::optional<TopoDS_Shape> cut(const TopoDS_Shape& source,
                                const TopoDS_Shape& tool) {
  BRepAlgoAPI_Cut operation;
  operation.SetNonDestructive(true);
  NCollection_List<TopoDS_Shape> arguments;
  NCollection_List<TopoDS_Shape> tools;
  arguments.Append(source);
  tools.Append(tool);
  operation.SetArguments(arguments);
  operation.SetTools(tools);
  operation.Build();
  if (!operation.IsDone() || operation.HasErrors() || operation.Shape().IsNull())
    return std::nullopt;
  return operation.Shape();
}

std::optional<TopoDS_Shape> polygon_face(
    const std::vector<ScriptVector>& points) {
  if (points.size() < 3) return std::nullopt;
  BRepBuilderAPI_MakePolygon polygon;
  for (const auto& point : points)
    polygon.Add(gp_Pnt(point.x, point.y, 0.0));
  polygon.Close();
  if (!polygon.IsDone()) return std::nullopt;
  BRepBuilderAPI_MakeFace face(polygon.Wire(), true);
  if (!face.IsDone()) return std::nullopt;
  return TopoDS_Shape(face.Face());
}

std::optional<TopoDS_Shape> circle_face(double radius) {
  if (!(radius > 0)) return std::nullopt;
  BRepBuilderAPI_MakeEdge edge(
      gp_Circ(gp_Ax2(gp_Pnt(0, 0, 0), gp::DZ()), radius));
  if (!edge.IsDone()) return std::nullopt;
  BRepBuilderAPI_MakeWire wire(edge.Edge());
  if (!wire.IsDone()) return std::nullopt;
  BRepBuilderAPI_MakeFace face(wire.Wire(), true);
  if (!face.IsDone()) return std::nullopt;
  return TopoDS_Shape(face.Face());
}

std::optional<TopoDS_Shape> extrude_profile(const TopoDS_Shape& profile,
                                            double height, bool centered,
                                            double top_scale = 1.0) {
  if (!std::isfinite(top_scale) || top_scale <= 0.0 || top_scale > 100.0)
    return std::nullopt;
  TopoDS_Shape shape;
  if (top_scale == 1.0) {
    BRepPrimAPI_MakePrism prism(profile, gp_Vec(0, 0, height));
    if (!prism.IsDone() || prism.Shape().IsNull()) return std::nullopt;
    shape = prism.Shape();
  } else {
    TopExp_Explorer faces(profile, TopAbs_FACE);
    if (!faces.More()) return std::nullopt;
    const TopoDS_Face face = TopoDS::Face(faces.Current());
    const TopoDS_Wire bottom = BRepTools::OuterWire(face);
    if (bottom.IsNull()) return std::nullopt;
    gp_Trsf scale;
    scale.SetScale(gp_Pnt(0, 0, 0), top_scale);
    BRepBuilderAPI_Transform scaled(bottom, scale, true);
    if (!scaled.IsDone() || scaled.Shape().IsNull()) return std::nullopt;
    gp_Trsf lift;
    lift.SetTranslation(gp_Vec(0, 0, height));
    BRepBuilderAPI_Transform lifted(scaled.Shape(), lift, true);
    if (!lifted.IsDone() || lifted.Shape().IsNull()) return std::nullopt;
    TopoDS_Wire top;
    try {
      top = TopoDS::Wire(lifted.Shape());
    } catch (const Standard_Failure&) {
      return std::nullopt;
    }
    BRepOffsetAPI_ThruSections loft(true, true, 1e-6);
    loft.AddWire(bottom);
    loft.AddWire(top);
    loft.Build();
    if (!loft.IsDone() || loft.Shape().IsNull()) return std::nullopt;
    shape = loft.Shape();
  }
  if (centered) {
    gp_Trsf transform;
    transform.SetTranslation(gp_Vec(0, 0, -height / 2.0));
    BRepBuilderAPI_Transform moved(shape, transform, true);
    if (!moved.IsDone() || moved.Shape().IsNull()) return std::nullopt;
    shape = moved.Shape();
  }
  return shape;
}

std::variant<TopoDS_Shape, ScriptFailure> extrude_2d(const ScriptNode& node,
                                                      double height,
                                                      bool centered,
                                                      int depth,
                                                      double top_scale) {
  if (depth > static_cast<int>(kScriptMaxNodes))
    return failure("script geometry is too deep");
  switch (node.kind) {
    case ScriptNode::Kind::kPolygon: {
      auto face = polygon_face(node.points);
      if (!face) return failure("polygon profile is invalid");
      auto solid = extrude_profile(*face, height, centered, top_scale);
      if (!solid) return failure("linear_extrude failed");
      return *solid;
    }
    case ScriptNode::Kind::kSquare2D: {
      const double x = node.centered ? -node.size.x / 2.0 : 0.0;
      const double y = node.centered ? -node.size.y / 2.0 : 0.0;
      std::vector<ScriptVector> points{
          {x, y, 0.0},
          {x + node.size.x, y, 0.0},
          {x + node.size.x, y + node.size.y, 0.0},
          {x, y + node.size.y, 0.0}};
      auto face = polygon_face(points);
      if (!face) return failure("square profile is invalid");
      auto solid = extrude_profile(*face, height, centered, top_scale);
      if (!solid) return failure("linear_extrude failed");
      return *solid;
    }
    case ScriptNode::Kind::kCircle2D: {
      auto face = circle_face(node.radius);
      if (!face) return failure("circle profile is invalid");
      auto solid = extrude_profile(*face, height, centered, top_scale);
      if (!solid) return failure("linear_extrude failed");
      return *solid;
    }
    case ScriptNode::Kind::kUnion: {
      if (node.children.empty()) return failure("union needs a 2D child");
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape = extrude_2d(child, height, centered, depth + 1, top_scale);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(shapes);
      if (!fused) return failure("linear_extrude union failed");
      return *fused;
    }
    case ScriptNode::Kind::kDifference: {
      if (node.children.size() < 2)
        return failure("difference needs at least two 2D children");
      auto source = extrude_2d(node.children.front(), height, centered,
                               depth + 1, top_scale);
      if (auto* error = std::get_if<ScriptFailure>(&source)) return *error;
      std::vector<TopoDS_Shape> tools;
      for (std::size_t index = 1; index < node.children.size(); ++index) {
        auto tool = extrude_2d(node.children[index], height, centered,
                               depth + 1, top_scale);
        if (auto* error = std::get_if<ScriptFailure>(&tool)) return *error;
        tools.push_back(std::get<TopoDS_Shape>(std::move(tool)));
      }
      auto fused_tools = fuse(tools);
      if (!fused_tools)
        return failure("difference could not combine 2D tools");
      auto result = cut(std::get<TopoDS_Shape>(source), *fused_tools);
      if (!result) return failure("linear_extrude difference failed");
      return std::move(*result);
    }
    case ScriptNode::Kind::kMirror: {
      if (node.children.empty()) return failure("mirror has no 2D child");
      if (node.normal.z != 0)
        return failure("2D mirror normal must stay in the XY plane");
      if (node.normal.x == 0 && node.normal.y == 0)
        return failure("mirror normal must be non-zero");
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape = extrude_2d(child, height, centered, depth + 1, top_scale);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto combined = fuse(shapes);
      if (!combined) return failure("linear_extrude mirror failed");
      gp_Trsf transform;
      transform.SetMirror(gp_Ax2(
          gp_Pnt(0, 0, 0), gp_Dir(node.normal.x, node.normal.y, 0)));
      BRepBuilderAPI_Transform moved(*combined, transform, true);
      if (!moved.IsDone() || moved.Shape().IsNull())
        return failure("linear_extrude mirror failed");
      return TopoDS_Shape(moved.Shape());
    }
    case ScriptNode::Kind::kTranslate: {
      if (node.children.empty()) return failure("translate has no 2D child");
      if (node.offset.z != 0)
        return failure("2D translate must stay in the XY plane");
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape = extrude_2d(child, height, centered, depth + 1, top_scale);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto combined = fuse(shapes);
      if (!combined) return failure("translate could not combine 2D shapes");
      gp_Trsf transform;
      transform.SetTranslation(gp_Vec(node.offset.x, node.offset.y, 0.0));
      BRepBuilderAPI_Transform moved(*combined, transform, true);
      if (!moved.IsDone() || moved.Shape().IsNull())
        return failure("2D translate failed");
      return TopoDS_Shape(moved.Shape());
    }
    case ScriptNode::Kind::kRotate: {
      if (node.children.empty()) return failure("rotate has no 2D child");
      if (node.angles.x != 0 || node.angles.y != 0)
        return failure("2D rotate must be around the Z axis");
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape = extrude_2d(child, height, centered, depth + 1, top_scale);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto combined = fuse(shapes);
      if (!combined) return failure("rotate could not combine 2D shapes");
      constexpr double kDegrees = 3.14159265358979323846 / 180.0;
      gp_Trsf transform;
      transform.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)),
                            node.angles.z * kDegrees);
      BRepBuilderAPI_Transform rotated(*combined, transform, true);
      if (!rotated.IsDone() || rotated.Shape().IsNull())
        return failure("2D rotate failed");
      return TopoDS_Shape(rotated.Shape());
    }
    default:
      return failure("linear_extrude needs a 2D shape");
  }
}

std::variant<TopoDS_Shape, ScriptFailure> revolve_2d(
    const ScriptNode& node, double angle_degrees, const gp_Trsf& accumulated,
    int depth) {
  if (depth > static_cast<int>(kScriptMaxNodes))
    return failure("script geometry is too deep");
  constexpr double kDegrees = 3.14159265358979323846 / 180.0;
  switch (node.kind) {
    case ScriptNode::Kind::kPolygon:
    case ScriptNode::Kind::kSquare2D:
    case ScriptNode::Kind::kCircle2D: {
      std::optional<TopoDS_Shape> face;
      if (node.kind == ScriptNode::Kind::kPolygon) {
        face = polygon_face(node.points);
      } else if (node.kind == ScriptNode::Kind::kSquare2D) {
        const double x = node.centered ? -node.size.x / 2.0 : 0.0;
        const double y = node.centered ? -node.size.y / 2.0 : 0.0;
        std::vector<ScriptVector> points{
            {x, y, 0.0},
            {x + node.size.x, y, 0.0},
            {x + node.size.x, y + node.size.y, 0.0},
            {x, y + node.size.y, 0.0}};
        face = polygon_face(points);
      } else {
        face = circle_face(node.radius);
      }
      if (!face) return failure("rotate_extrude profile is invalid");
      gp_Trsf map_to_xz;
      map_to_xz.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(1, 0, 0)),
                            90.0 * kDegrees);
      const gp_Trsf transform = map_to_xz * accumulated;
      BRepBuilderAPI_Transform moved(*face, transform, true);
      if (!moved.IsDone() || moved.Shape().IsNull())
        return failure("rotate_extrude profile transform failed");
      Bnd_Box box;
      BRepBndLib::Add(moved.Shape(), box);
      if (box.IsVoid()) return failure("rotate_extrude profile is empty");
      double x_min = 0, y_min = 0, z_min = 0, x_max = 0, y_max = 0, z_max = 0;
      box.Get(x_min, y_min, z_min, x_max, y_max, z_max);
      if (x_min < -1e-6)
        return failure("rotate_extrude profile must have x >= 0");
      BRepPrimAPI_MakeRevol revolve(
          moved.Shape(), gp_Ax1(gp_Pnt(0, 0, 0), gp::DZ()),
          angle_degrees * kDegrees, true);
      if (!revolve.IsDone() || revolve.Shape().IsNull())
        return failure("rotate_extrude failed");
      return TopoDS_Shape(revolve.Shape());
    }
    case ScriptNode::Kind::kUnion: {
      if (node.children.empty())
        return failure("union needs a 2D child");
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape = revolve_2d(child, angle_degrees, accumulated, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(shapes);
      if (!fused) return failure("rotate_extrude union failed");
      return *fused;
    }
    case ScriptNode::Kind::kDifference: {
      if (node.children.size() < 2)
        return failure("difference needs at least two 2D children");
      auto source = revolve_2d(node.children.front(), angle_degrees,
                               accumulated, depth + 1);
      if (auto* error = std::get_if<ScriptFailure>(&source)) return *error;
      std::vector<TopoDS_Shape> tools;
      for (std::size_t index = 1; index < node.children.size(); ++index) {
        auto tool = revolve_2d(node.children[index], angle_degrees,
                               accumulated, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&tool)) return *error;
        tools.push_back(std::get<TopoDS_Shape>(std::move(tool)));
      }
      auto fused_tools = fuse(tools);
      if (!fused_tools)
        return failure("difference could not combine revolve tools");
      auto result = cut(std::get<TopoDS_Shape>(source), *fused_tools);
      if (!result) return failure("rotate_extrude difference failed");
      return std::move(*result);
    }
    case ScriptNode::Kind::kMirror: {
      if (node.children.empty()) return failure("mirror has no 2D child");
      if (node.normal.z != 0)
        return failure("2D mirror normal must stay in the XY plane");
      if (node.normal.x == 0 && node.normal.y == 0)
        return failure("mirror normal must be non-zero");
      gp_Trsf local;
      local.SetMirror(
          gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(node.normal.x, node.normal.y, 0)));
      const gp_Trsf child_transform = accumulated * local;
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape =
            revolve_2d(child, angle_degrees, child_transform, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto combined = fuse(shapes);
      if (!combined) return failure("rotate_extrude mirror failed");
      return *combined;
    }
    case ScriptNode::Kind::kTranslate: {
      if (node.children.empty())
        return failure("translate has no 2D child");
      if (node.offset.z != 0)
        return failure("2D translate must stay in the XY plane");
      gp_Trsf local;
      local.SetTranslation(gp_Vec(node.offset.x, node.offset.y, 0.0));
      const gp_Trsf child_transform = accumulated * local;
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape =
            revolve_2d(child, angle_degrees, child_transform, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto combined = fuse(shapes);
      if (!combined) return failure("rotate_extrude translate failed");
      return *combined;
    }
    case ScriptNode::Kind::kRotate: {
      if (node.children.empty())
        return failure("rotate has no 2D child");
      if (node.angles.x != 0 || node.angles.y != 0)
        return failure("2D rotate must be around the Z axis");
      gp_Trsf local;
      local.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)),
                        node.angles.z * kDegrees);
      const gp_Trsf child_transform = accumulated * local;
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape =
            revolve_2d(child, angle_degrees, child_transform, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto combined = fuse(shapes);
      if (!combined) return failure("rotate_extrude rotate failed");
      return *combined;
    }
    default:
      return failure("rotate_extrude needs a 2D shape");
  }
}

std::optional<double> script_solid_volume(const TopoDS_Shape& shape) {
  double volume = 0;
  for (TopExp_Explorer it(shape, TopAbs_SOLID); it.More(); it.Next()) {
    if (!BRepCheck_Analyzer(it.Current()).IsValid()) return std::nullopt;
    GProp_GProps properties;
    BRepGProp::VolumeProperties(it.Current(), properties);
    const double mass = properties.Mass();
    if (!std::isfinite(mass) || mass <= 0) return std::nullopt;
    volume += mass;
  }
  if (!(volume > 0)) return std::nullopt;
  return volume;
}

std::optional<BodyFace> shell_opening_face(const std::string& opening) {
  if (opening == "top") return BodyFace::kTop;
  if (opening == "bottom") return BodyFace::kBottom;
  if (opening == "front") return BodyFace::kFront;
  if (opening == "back") return BodyFace::kBack;
  if (opening == "right") return BodyFace::kRight;
  if (opening == "left") return BodyFace::kLeft;
  return std::nullopt;
}

bool script_collect_opening_faces(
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

std::variant<TopoDS_Shape, ScriptFailure> evaluate(const ScriptNode& node,
                                                   int depth) {
  if (depth > static_cast<int>(kScriptMaxNodes))
    return failure("script geometry is too deep");
  switch (node.kind) {
    case ScriptNode::Kind::kBox: {
      if (!(node.size.x > 0) || !(node.size.y > 0) || !(node.size.z > 0))
        return failure("cube size must be positive");
      return TopoDS_Shape(BRepPrimAPI_MakeBox(
          gp_Pnt(0, 0, 0), node.size.x, node.size.y, node.size.z));
    }
    case ScriptNode::Kind::kCylinder: {
      if (!(node.height > 0) || !(node.radius > 0))
        return failure("cylinder dimensions must be positive");
      const double base = node.centered ? -node.height / 2 : 0;
      return TopoDS_Shape(BRepPrimAPI_MakeCylinder(
          gp_Ax2(gp_Pnt(0, 0, base), gp::DZ()), node.radius, node.height));
    }
    case ScriptNode::Kind::kPolygon:
    case ScriptNode::Kind::kSquare2D:
    case ScriptNode::Kind::kCircle2D:
      return failure("2D shape must be inside linear_extrude or rotate_extrude");
    case ScriptNode::Kind::kLinearExtrude: {
      if (!(node.height > 0))
        return failure("linear_extrude height must be positive");
      if (node.children.empty())
        return failure("linear_extrude needs a child");
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape = extrude_2d(child, node.height, node.centered, depth + 1,
                               node.scale);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(shapes);
      if (!fused)
        return failure("linear_extrude could not combine its children");
      return *fused;
    }
    case ScriptNode::Kind::kRotateExtrude: {
      if (!(node.angle > 0) || node.angle > 360)
        return failure("rotate_extrude angle must be in (0, 360]");
      if (node.children.empty())
        return failure("rotate_extrude needs a child");
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape =
            revolve_2d(child, node.angle, gp_Trsf(), depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(shapes);
      if (!fused)
        return failure("rotate_extrude could not combine its children");
      return *fused;
    }
    case ScriptNode::Kind::kChamfer:
    case ScriptNode::Kind::kFillet: {
      const bool chamfer = node.kind == ScriptNode::Kind::kChamfer;
      const double amount = chamfer ? node.distance : node.radius;
      if (!(amount > 0))
        return failure(chamfer ? "chamfer distance must be positive"
                               : "fillet radius must be positive");
      if (node.children.empty())
        return failure(chamfer ? "chamfer needs a child" : "fillet needs a child");
      std::vector<TopoDS_Shape> children;
      for (const auto& child : node.children) {
        auto shape = evaluate(child, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        children.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(children);
      if (!fused)
        return failure(chamfer ? "chamfer could not combine its children"
                               : "fillet could not combine its children");
      NCollection_IndexedMap<TopoDS_Shape, TopTools_ShapeMapHasher> edges;
      TopExp::MapShapes(*fused, TopAbs_EDGE, edges);
      if (edges.IsEmpty())
        return failure(chamfer ? "chamfer has no edges" : "fillet has no edges");
      if (chamfer) {
        BRepFilletAPI_MakeChamfer operation(*fused);
        for (int i = 1; i <= edges.Extent(); ++i)
          operation.Add(amount, TopoDS::Edge(edges(i)));
        operation.Build();
        if (!operation.IsDone())
          return failure("chamfer failed for this geometry");
        return TopoDS_Shape(operation.Shape());
      }
      BRepFilletAPI_MakeFillet operation(*fused);
      for (int i = 1; i <= edges.Extent(); ++i)
        operation.Add(amount, TopoDS::Edge(edges(i)));
      operation.Build();
      if (!operation.IsDone()) return failure("fillet failed for this geometry");
      return TopoDS_Shape(operation.Shape());
    }
    case ScriptNode::Kind::kMirror: {
      if (node.children.empty()) return failure("mirror needs a child");
      const double length_squared = node.normal.x * node.normal.x +
                                    node.normal.y * node.normal.y +
                                    node.normal.z * node.normal.z;
      if (!(length_squared > 0))
        return failure("mirror normal must be non-zero");
      std::vector<TopoDS_Shape> children;
      for (const auto& child : node.children) {
        auto shape = evaluate(child, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        children.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(children);
      if (!fused) return failure("mirror could not combine its children");
      gp_Trsf transform;
      transform.SetMirror(gp_Ax2(
          gp_Pnt(0, 0, 0),
          gp_Dir(node.normal.x, node.normal.y, node.normal.z)));
      BRepBuilderAPI_Transform moved(*fused, transform, true);
      if (!moved.IsDone() || moved.Shape().IsNull())
        return failure("mirror failed");
      return TopoDS_Shape(moved.Shape());
    }
    case ScriptNode::Kind::kShell: {
      if (!(node.thickness > 0))
        return failure("shell thickness must be positive");
      if (node.children.empty()) return failure("shell needs a child");
      const auto opening = shell_opening_face(node.opening);
      if (!opening) return failure("shell opening is invalid");
      std::vector<TopoDS_Shape> children;
      for (const auto& child : node.children) {
        auto shape = evaluate(child, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        children.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(children);
      if (!fused) return failure("shell could not combine its children");
      const auto original_volume = script_solid_volume(*fused);
      if (!original_volume) return failure("shell needs a valid solid");
      Bnd_Box box;
      BRepBndLib::Add(*fused, box);
      if (box.IsVoid() || box.IsOpen())
        return failure("shell body has no finite bounds");
      std::array<double, 6> bounds{};
      box.Get(bounds[0], bounds[1], bounds[2], bounds[3], bounds[4],
              bounds[5]);
      NCollection_List<TopoDS_Shape> closing;
      if (!script_collect_opening_faces(*fused, bounds, *opening, closing))
        return failure("shell cannot find an opening face");
      BRepOffsetAPI_MakeThickSolid operation;
      operation.MakeThickSolidByJoin(*fused, closing, -node.thickness, 1e-6,
                                     BRepOffset_Skin, false, false,
                                     GeomAbs_Intersection, true);
      operation.Build();
      if (!operation.IsDone() || operation.Shape().IsNull())
        return failure("shell failed for this geometry");
      const TopoDS_Shape result(operation.Shape());
      const auto result_volume = script_solid_volume(result);
      if (!result_volume || *result_volume >= *original_volume)
        return failure("shell did not hollow this geometry");
      return result;
    }
    case ScriptNode::Kind::kTranslate: {
      if (node.children.empty()) return failure("translate has no child");
      std::vector<TopoDS_Shape> children;
      for (const auto& child : node.children) {
        auto shape = evaluate(child, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        children.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(children);
      if (!fused) return failure("translate could not combine its children");
      gp_Trsf transform;
      transform.SetTranslation(gp_Vec(node.offset.x, node.offset.y,
                                      node.offset.z));
      BRepBuilderAPI_Transform moved(*fused, transform, true);
      if (!moved.IsDone() || moved.Shape().IsNull())
        return failure("translate failed");
      return TopoDS_Shape(moved.Shape());
    }
    case ScriptNode::Kind::kRotate: {
      if (node.children.empty()) return failure("rotate has no child");
      std::vector<TopoDS_Shape> children;
      for (const auto& child : node.children) {
        auto shape = evaluate(child, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        children.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(children);
      if (!fused) return failure("rotate could not combine its children");
      constexpr double kDegrees = 3.14159265358979323846 / 180.0;
      gp_Trsf rx;
      rx.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(1, 0, 0)),
                     node.angles.x * kDegrees);
      gp_Trsf ry;
      ry.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 1, 0)),
                     node.angles.y * kDegrees);
      gp_Trsf rz;
      rz.SetRotation(gp_Ax1(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1)),
                     node.angles.z * kDegrees);
      const gp_Trsf rotation = rz * ry * rx;
      BRepBuilderAPI_Transform moved(*fused, rotation, true);
      if (!moved.IsDone() || moved.Shape().IsNull())
        return failure("rotate failed");
      return TopoDS_Shape(moved.Shape());
    }
    case ScriptNode::Kind::kDifference: {
      if (node.children.size() < 2)
        return failure("difference needs at least two children");
      auto source = evaluate(node.children.front(), depth + 1);
      if (auto* error = std::get_if<ScriptFailure>(&source)) return *error;
      std::vector<TopoDS_Shape> tools;
      for (std::size_t index = 1; index < node.children.size(); ++index) {
        auto tool = evaluate(node.children[index], depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&tool)) return *error;
        tools.push_back(std::get<TopoDS_Shape>(std::move(tool)));
      }
      auto fused_tools = fuse(tools);
      if (!fused_tools) return failure("difference could not combine its tools");
      auto result = cut(std::get<TopoDS_Shape>(source), *fused_tools);
      if (!result) return failure("difference failed");
      return std::move(*result);
    }
    case ScriptNode::Kind::kUnion: {
      if (node.children.empty()) return failure("empty union");
      std::vector<TopoDS_Shape> shapes;
      for (const auto& child : node.children) {
        auto shape = evaluate(child, depth + 1);
        if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
        shapes.push_back(std::get<TopoDS_Shape>(std::move(shape)));
      }
      auto fused = fuse(shapes);
      if (!fused) return failure("union failed");
      return std::move(*fused);
    }
  }
  return failure("unknown script node");
}

}  // namespace

ScriptBuildResult build_script_model(const ScriptProgram& program) {
  if (program.roots.empty()) return failure("script produced no geometry");
  std::vector<TopoDS_Shape> roots;
  for (const auto& root : program.roots) {
    auto shape = evaluate(root, 0);
    if (auto* error = std::get_if<ScriptFailure>(&shape)) return *error;
    roots.push_back(std::get<TopoDS_Shape>(std::move(shape)));
  }
  BRep_Builder builder;
  TopoDS_Compound compound;
  builder.MakeCompound(compound);
  for (const auto& shape : roots) builder.Add(compound, shape);

  ScriptBuild build;
  build.shape = compound;
  double volume = 0;
  for (TopExp_Explorer explorer(compound, TopAbs_SOLID); explorer.More();
       explorer.Next()) {
    const TopoDS_Shape& solid = explorer.Current();
    if (!BRepCheck_Analyzer(solid).IsValid())
      return failure("script produced an invalid solid");
    GProp_GProps properties;
    BRepGProp::VolumeProperties(solid, properties);
    const double solid_volume = properties.Mass();
    if (!std::isfinite(solid_volume) || solid_volume <= 0)
      return failure("script produced a solid with no volume");
    volume += solid_volume;
    build.solids.push_back(solid);
  }
  if (build.solids.empty()) return failure("script produced no solids");
  Bnd_Box box;
  BRepBndLib::Add(compound, box);
  if (box.IsVoid() || box.IsOpen()) return failure("script has no finite bounds");
  double x_min = 0, y_min = 0, z_min = 0, x_max = 0, y_max = 0, z_max = 0;
  box.Get(x_min, y_min, z_min, x_max, y_max, z_max);
  build.bounds = {x_min, y_min, z_min, x_max, y_max, z_max};
  build.volume = volume;
  return build;
}

bool write_stl(const TopoDS_Shape& shape, const std::string& path) {
  if (shape.IsNull() || path.empty()) return false;
  BRepMesh_IncrementalMesh mesh(shape, 0.1, false, 0.3, true);
  if (!mesh.IsDone()) return false;
  const std::string temporary = path + ".tmp";
  std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
  if (!file) return false;
  const char header[80] = {};
  file.write(header, sizeof(header));
  std::uint32_t count = 0;
  file.write(reinterpret_cast<const char*>(&count), sizeof(count));
  const auto write_float = [&file](double value) {
    const float number = static_cast<float>(value);
    file.write(reinterpret_cast<const char*>(&number), sizeof(number));
  };
  for (TopExp_Explorer explorer(shape, TopAbs_FACE); explorer.More();
       explorer.Next()) {
    const TopoDS_Face& face = TopoDS::Face(explorer.Current());
    TopLoc_Location location;
    const Handle(Poly_Triangulation)& triangulation =
        BRep_Tool::Triangulation(face, location);
    if (triangulation.IsNull()) continue;
    const gp_Trsf& transform = location.Transformation();
    const bool reversed = face.Orientation() == TopAbs_REVERSED;
    for (int index = 1; index <= triangulation->NbTriangles(); ++index) {
      int first = 0, second = 0, third = 0;
      triangulation->Triangle(index).Get(first, second, third);
      if (reversed) std::swap(second, third);
      const gp_Pnt a = triangulation->Node(first).Transformed(transform);
      const gp_Pnt b = triangulation->Node(second).Transformed(transform);
      const gp_Pnt c = triangulation->Node(third).Transformed(transform);
      gp_Vec normal = gp_Vec(a, b).Crossed(gp_Vec(a, c));
      if (normal.SquareMagnitude() > 0) normal.Normalize();
      write_float(normal.X());
      write_float(normal.Y());
      write_float(normal.Z());
      for (const gp_Pnt& point : {a, b, c}) {
        write_float(point.X());
        write_float(point.Y());
        write_float(point.Z());
      }
      const std::uint16_t attributes = 0;
      file.write(reinterpret_cast<const char*>(&attributes), sizeof(attributes));
      ++count;
    }
  }
  if (count == 0) {
    file.close();
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    return false;
  }
  file.seekp(80);
  file.write(reinterpret_cast<const char*>(&count), sizeof(count));
  file.close();
  if (!file) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    return false;
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    return false;
  }
  return true;
}

bool write_step(const TopoDS_Shape& shape, const std::string& path) {
#ifndef SKETCHCAD_HAS_STEP
  (void)shape;
  (void)path;
  return false;
#else
  if (shape.IsNull() || path.empty()) return false;
  const std::string temporary = path + ".tmp";
  Interface_Static::SetCVal("write.step.unit", "MM");
  Interface_Static::SetCVal("write.step.schema", "AP214IS");
  STEPControl_Writer writer;
  if (writer.Transfer(shape, STEPControl_AsIs) != IFSelect_RetDone)
    return false;
  if (writer.Write(temporary.c_str()) != IFSelect_RetDone) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    return false;
  }
  std::error_code error;
  std::filesystem::rename(temporary, path, error);
  if (error) {
    std::error_code ignored;
    std::filesystem::remove(temporary, ignored);
    return false;
  }
  return true;
#endif
}

}  // namespace sketchcad
