#include "part_snapshot.h"

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QPainter>
#include <QPen>
#include <QPolygonF>

#include <BRepBndLib.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <Bnd_Box.hxx>
#include <Poly_Triangle.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

#include "sketchcad/part_rebuild.h"

namespace {
struct ScreenTriangle {
  QPolygonF polygon;
  double depth = 0;
  double shade = 1;
};

QPointF projected_point(const gp_Pnt& point) {
  constexpr double kCos30 = 0.8660254037844386;
  constexpr double kSin30 = 0.5;
  return {(point.X() - point.Y()) * kCos30,
          (point.X() + point.Y()) * kSin30 - point.Z()};
}

}  // namespace

std::optional<std::string> render_part_snapshot(
    const sketchcad::PartDefinition& definition, int size) {
  if (size < 128 || size > 2048) return std::nullopt;
  const auto built = sketchcad::rebuild_part(definition);
  if (!std::holds_alternative<sketchcad::PartBuild>(built)) return std::nullopt;
  const auto& shape = std::get<sketchcad::PartBuild>(built).body.shape;
  if (shape.IsNull()) return std::nullopt;
  BRepMesh_IncrementalMesh mesh(shape, 0.2, false, 0.5, true);
  if (!mesh.IsDone()) return std::nullopt;

  std::vector<ScreenTriangle> triangles;
  const gp_Dir light(0.35, -0.55, 0.75);
  for (TopExp_Explorer faces(shape, TopAbs_FACE); faces.More(); faces.Next()) {
    const TopoDS_Face face = TopoDS::Face(faces.Current());
    TopLoc_Location location;
    const Handle(Poly_Triangulation) triangulation =
        BRep_Tool::Triangulation(face, location);
    if (triangulation.IsNull()) continue;
    const gp_Trsf& transform = location.Transformation();
    const bool reversed = face.Orientation() == TopAbs_REVERSED;
    for (int index = 1; index <= triangulation->NbTriangles(); ++index) {
      int a = 0, b = 0, c = 0;
      triangulation->Triangle(index).Get(a, b, c);
      const gp_Pnt p1 = triangulation->Node(a).Transformed(transform);
      const gp_Pnt p2 = triangulation->Node(b).Transformed(transform);
      const gp_Pnt p3 = triangulation->Node(c).Transformed(transform);
      gp_Vec normal = gp_Vec(p1, p2).Crossed(gp_Vec(p1, p3));
      if (normal.SquareMagnitude() <= 1e-18) continue;
      normal.Normalize();
      if (reversed) normal.Reverse();
      const double intensity =
          0.38 + 0.62 * std::abs(normal.Dot(light));
      ScreenTriangle triangle;
      triangle.polygon << QPointF(projected_point(p1).x(),
                                  projected_point(p1).y())
                       << QPointF(projected_point(p2).x(),
                                  projected_point(p2).y())
                       << QPointF(projected_point(p3).x(),
                                  projected_point(p3).y());
      triangle.depth = p1.X() + p1.Y() + p1.Z() + p2.X() + p2.Y() + p2.Z() +
                       p3.X() + p3.Y() + p3.Z();
      triangle.shade = std::clamp(intensity, 0.3, 1.0);
      triangles.push_back(std::move(triangle));
    }
  }
  if (triangles.empty()) return std::nullopt;

  QRectF bounds;
  for (const auto& triangle : triangles)
    bounds = bounds.united(triangle.polygon.boundingRect());
  const double width = std::max(1.0, bounds.width());
  const double height = std::max(1.0, bounds.height());
  const double margin = std::max(16.0, size * 0.08);
  const double scale = std::min((size - 2 * margin) / width,
                                (size - 2 * margin) / height);
  const double center_x = bounds.center().x();
  const double center_y = bounds.center().y();
  const double offset_x = size * 0.5 - center_x * scale;
  const double offset_y = size * 0.5 - center_y * scale;
  for (auto& triangle : triangles) {
    for (auto& point : triangle.polygon) {
      point = {point.x() * scale + offset_x, point.y() * scale + offset_y};
    }
  }
  std::sort(triangles.begin(), triangles.end(),
            [](const ScreenTriangle& a, const ScreenTriangle& b) {
              return a.depth < b.depth;
            });

  QImage image(size, size, QImage::Format_RGB32);
  image.fill(QColor(244, 247, 251));
  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing, true);
  for (const auto& triangle : triangles) {
    const QColor base(78, 132, 196);
    QColor fill = base.lighter(static_cast<int>(60 + triangle.shade * 90));
    fill.setAlphaF(1.0);
    painter.setPen(QPen(fill.darker(135), 0.7));
    painter.setBrush(fill);
    painter.drawPolygon(triangle.polygon);
  }
  painter.end();

  QByteArray bytes;
  QBuffer buffer(&bytes);
  if (!buffer.open(QIODevice::WriteOnly)) return std::nullopt;
  if (!image.save(&buffer, "PNG")) return std::nullopt;
  return "data:image/png;base64," + bytes.toBase64().toStdString();
}
