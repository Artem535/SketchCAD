#include "sketchcad/assembly_geometry.h"

#include "sketchcad/part_definition.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepBndLib.hxx>
#include <BRepBuilderAPI_MakeShapeOnMesh.hxx>
#include <BRepBuilderAPI_Transform.hxx>
#include <Bnd_Box.hxx>
#include <BRep_Tool.hxx>
#include <GeomAbs_CurveType.hxx>
#include <Geom_CylindricalSurface.hxx>
#include <Geom_Plane.hxx>
#include <Poly_Triangle.hxx>
#include <Poly_Triangulation.hxx>
#include <RWStl.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax3.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>
#include <TopAbs.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Vertex.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numbers>
#include <vector>

namespace sketchcad {
namespace {

// STL files repeat vertices per facet and may contain tiny numerical cracks.
// 0.001 mm is far below printer resolution but joins those copies reliably.
constexpr double kWeldTolerance = 1e-3;

struct VertexKey {
  std::int64_t x = 0;
  std::int64_t y = 0;
  std::int64_t z = 0;
  bool operator<(const VertexKey& other) const {
    if (x != other.x) return x < other.x;
    if (y != other.y) return y < other.y;
    return z < other.z;
  }
};

VertexKey vertex_key(const gp_Pnt& point) {
  return {static_cast<std::int64_t>(std::llround(point.X() / kWeldTolerance)),
          static_cast<std::int64_t>(std::llround(point.Y() / kWeldTolerance)),
          static_cast<std::int64_t>(std::llround(point.Z() / kWeldTolerance))};
}

class DisjointSet {
 public:
  explicit DisjointSet(int size) : parent_(size), rank_(size, 0) {
    for (int index = 0; index < size; ++index) parent_[index] = index;
  }
  int find(int index) {
    if (parent_[index] == index) return index;
    return parent_[index] = find(parent_[index]);
  }
  void join(int first, int second) {
    first = find(first);
    second = find(second);
    if (first == second) return;
    if (rank_[first] < rank_[second]) std::swap(first, second);
    parent_[second] = first;
    if (rank_[first] == rank_[second]) ++rank_[first];
  }

 private:
  std::vector<int> parent_;
  std::vector<int> rank_;
};

struct Triangle {
  std::array<VertexKey, 3> keys;
  std::array<gp_Pnt, 3> points;
  bool valid = true;
};

std::optional<TopoDS_Shape> shape_from_triangles(
    const std::vector<Triangle>& triangles,
    const std::vector<int>& indices) {
  std::map<VertexKey, int> node_index;
  std::vector<gp_Pnt> nodes;
  std::vector<Poly_Triangle> facets;
  facets.reserve(indices.size());
  for (const int index : indices) {
    const auto& triangle = triangles[static_cast<std::size_t>(index)];
    std::array<int, 3> ids{};
    for (std::size_t corner = 0; corner < 3; ++corner) {
      const auto inserted =
          node_index.emplace(triangle.keys[corner], int(nodes.size()));
      if (inserted.second) nodes.push_back(triangle.points[corner]);
      ids[corner] = inserted.first->second + 1;
    }
    facets.emplace_back(ids[0], ids[1], ids[2]);
  }
  if (nodes.empty() || facets.empty()) return std::nullopt;
  Handle(Poly_Triangulation) mesh =
      new Poly_Triangulation(int(nodes.size()), int(facets.size()), false);
  for (std::size_t index = 0; index < nodes.size(); ++index)
    mesh->SetNode(int(index) + 1, nodes[index]);
  for (std::size_t index = 0; index < facets.size(); ++index)
    mesh->SetTriangle(int(index) + 1, facets[index]);
  BRepBuilderAPI_MakeShapeOnMesh builder(mesh);
  builder.Build();
  if (builder.Shape().IsNull()) return std::nullopt;
  return builder.Shape();
}

std::array<double, 6> triangle_bounds(const std::vector<Triangle>& triangles,
                                      const std::vector<int>& indices) {
  std::array<double, 6> bounds{};
  bounds[0] = bounds[1] = bounds[2] = std::numeric_limits<double>::max();
  bounds[3] = bounds[4] = bounds[5] =
      std::numeric_limits<double>::lowest();
  for (const int index : indices) {
    for (const gp_Pnt& point :
         triangles[static_cast<std::size_t>(index)].points) {
      bounds[0] = std::min(bounds[0], point.X());
      bounds[1] = std::min(bounds[1], point.Y());
      bounds[2] = std::min(bounds[2], point.Z());
      bounds[3] = std::max(bounds[3], point.X());
      bounds[4] = std::max(bounds[4], point.Y());
      bounds[5] = std::max(bounds[5], point.Z());
    }
  }
  return bounds;
}

}  // namespace

std::optional<std::array<double, 6>> shape_bounds(const TopoDS_Shape& shape) {
  if (shape.IsNull()) return std::nullopt;
  Bnd_Box box;
  BRepBndLib::AddOptimal(shape, box, false, false);
  if (box.IsVoid() || box.IsOpen()) return std::nullopt;
  std::array<double, 6> bounds{};
  box.Get(bounds[0], bounds[1], bounds[2], bounds[3], bounds[4], bounds[5]);
  for (const double value : bounds)
    if (!std::isfinite(value)) return std::nullopt;
  return bounds;
}

bool assembly_reference_matches_shape(const TopoDS_Shape& body,
                                      const AssemblyReference& reference,
                                      double tolerance) {
  if (body.IsNull() || !std::isfinite(tolerance) || tolerance < 0 ||
      reference.kind == AssemblyReferenceKind::kNone)
    return false;
  const gp_Pnt point(reference.point[0], reference.point[1],
                     reference.point[2]);
  if (reference.kind == AssemblyReferenceKind::kPoint) {
    for (TopExp_Explorer it(body, TopAbs_VERTEX); it.More(); it.Next())
      if (point.Distance(BRep_Tool::Pnt(TopoDS::Vertex(it.Current()))) <=
          tolerance)
        return true;
    return false;
  }
  const gp_Vec raw_direction(reference.direction[0], reference.direction[1],
                             reference.direction[2]);
  if (raw_direction.Magnitude() <= 1e-12) return false;
  const gp_Dir direction(raw_direction);
  const auto parallel = [&](const gp_Dir& other) {
    return std::abs(direction.Dot(other)) >= 1.0 - 1e-6;
  };
  if (reference.kind == AssemblyReferenceKind::kPlane) {
    for (TopExp_Explorer it(body, TopAbs_FACE); it.More(); it.Next()) {
      const TopoDS_Face face = TopoDS::Face(it.Current());
      TopLoc_Location location;
      const Handle(Geom_Surface) surface = BRep_Tool::Surface(face, location);
      const Handle(Geom_Plane) plane = Handle(Geom_Plane)::DownCast(surface);
      if (plane.IsNull()) continue;
      gp_Pln geometry = plane->Pln().Transformed(location.Transformation());
      if (!parallel(geometry.Axis().Direction())) continue;
      if (std::abs(gp_Vec(geometry.Location(), point).Dot(
              gp_Vec(geometry.Axis().Direction()))) <= tolerance)
        return true;
    }
    return false;
  }
  for (TopExp_Explorer it(body, TopAbs_EDGE); it.More(); it.Next()) {
    BRepAdaptor_Curve curve(TopoDS::Edge(it.Current()));
    if (curve.GetType() != GeomAbs_Line) continue;
    const gp_Pnt first = curve.Value(curve.FirstParameter());
    const gp_Pnt last = curve.Value(curve.LastParameter());
    const gp_Vec edge_direction(last.X() - first.X(), last.Y() - first.Y(),
                                last.Z() - first.Z());
    if (edge_direction.Magnitude() <= 1e-12) continue;
    if (!parallel(gp_Dir(edge_direction))) continue;
    const gp_Vec offset(first, point);
    const double distance =
        gp_Vec(offset.Crossed(gp_Dir(edge_direction))).Magnitude();
    if (distance <= tolerance) return true;
  }
  for (TopExp_Explorer it(body, TopAbs_FACE); it.More(); it.Next()) {
    const TopoDS_Face face = TopoDS::Face(it.Current());
    TopLoc_Location location;
    const Handle(Geom_Surface) surface = BRep_Tool::Surface(face, location);
    const Handle(Geom_CylindricalSurface) cylinder =
        Handle(Geom_CylindricalSurface)::DownCast(surface);
    if (cylinder.IsNull()) continue;
    const gp_Cylinder geometry = cylinder->Cylinder();
    gp_Dir axis_direction = geometry.Axis().Direction();
    gp_Pnt axis_point = geometry.Location();
    const gp_Trsf transform = location.Transformation();
    axis_direction.Transform(transform);
    axis_point.Transform(transform);
    if (!parallel(axis_direction)) continue;
    const gp_Vec offset(axis_point, point);
    const double distance =
        gp_Vec(offset.Crossed(gp_Dir(axis_direction))).Magnitude();
    if (distance <= tolerance) return true;
  }
  return false;
}

std::optional<TopoDS_Shape> place_assembly_shape(
    const TopoDS_Shape& shape, const std::array<double, 6>& bounds,
    const std::array<double, 3>& translation,
    const std::array<double, 3>& rotation) {
  if (shape.IsNull()) return std::nullopt;
  for (const double value : bounds)
    if (!std::isfinite(value)) return std::nullopt;
  for (const double value : translation)
    if (!std::isfinite(value)) return std::nullopt;
  for (const double value : rotation)
    if (!std::isfinite(value)) return std::nullopt;

  const gp_Pnt centre((bounds[0] + bounds[3]) / 2.0,
                      (bounds[1] + bounds[4]) / 2.0,
                      (bounds[2] + bounds[5]) / 2.0);
  const double radians = std::numbers::pi_v<double> / 180.0;
  gp_Trsf rotate_x;
  gp_Trsf rotate_y;
  gp_Trsf rotate_z;
  rotate_x.SetRotation(gp_Ax1(centre, gp_Dir(1, 0, 0)), rotation[0] * radians);
  rotate_y.SetRotation(gp_Ax1(centre, gp_Dir(0, 1, 0)), rotation[1] * radians);
  rotate_z.SetRotation(gp_Ax1(centre, gp_Dir(0, 0, 1)), rotation[2] * radians);
  gp_Trsf rotation_transform = rotate_z * rotate_y * rotate_x;
  gp_Trsf translation_transform;
  translation_transform.SetTranslation(
      gp_Vec(translation[0], translation[1], translation[2]));
  gp_Trsf transform = translation_transform * rotation_transform;
  BRepBuilderAPI_Transform moved(shape, transform, true);
  if (!moved.IsDone() || moved.Shape().IsNull()) return std::nullopt;
  return moved.Shape();
}

StlImportResult read_stl_shells(const std::string& path) {
  StlImportResult result;
  if (path.empty()) {
    result.error = "STL path is empty";
    return result;
  }
  Handle(Poly_Triangulation) mesh = RWStl::ReadFile(path.c_str());
  if (mesh.IsNull() || mesh->NbTriangles() == 0) {
    result.error = "cannot read STL file";
    return result;
  }
  const int triangle_count = mesh->NbTriangles();
  std::vector<Triangle> triangles(static_cast<std::size_t>(triangle_count));
  DisjointSet sets(triangle_count);
  std::map<VertexKey, int> first_triangle;
  for (int index = 0; index < triangle_count; ++index) {
    int first = 0, second = 0, third = 0;
    mesh->Triangle(index + 1).Get(first, second, third);
    Triangle& triangle = triangles[static_cast<std::size_t>(index)];
    triangle.points = {mesh->Node(first), mesh->Node(second), mesh->Node(third)};
    for (std::size_t corner = 0; corner < 3; ++corner)
      triangle.keys[corner] = vertex_key(triangle.points[corner]);
    triangle.valid = triangle.keys[0] < triangle.keys[1] ||
                      triangle.keys[1] < triangle.keys[2] ||
                      triangle.keys[2] < triangle.keys[0];
    if (!triangle.valid) continue;
    for (const auto& key : triangle.keys) {
      const auto inserted = first_triangle.emplace(key, index);
      if (!inserted.second) sets.join(index, inserted.first->second);
    }
  }

  std::map<int, std::size_t> root_to_shell;
  std::vector<std::vector<int>> groups;
  for (int index = 0; index < triangle_count; ++index) {
    if (!triangles[static_cast<std::size_t>(index)].valid) continue;
    const int root = sets.find(index);
    const auto inserted =
        root_to_shell.emplace(root, groups.size());
    if (inserted.second) groups.emplace_back();
    groups[inserted.first->second].push_back(index);
  }
  for (const auto& group : groups) {
    const auto shape = shape_from_triangles(triangles, group);
    if (!shape) {
      result.error = "cannot build a shell from STL triangles";
      result.shells.clear();
      return result;
    }
    StlShell shell;
    shell.shape = *shape;
    shell.bounds = triangle_bounds(triangles, group);
    result.shells.push_back(std::move(shell));
  }
  if (result.shells.empty()) {
    result.error = "STL contains no valid triangles";
  }
  return result;
}

}  // namespace sketchcad
