#include "drawing_image.h"

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QFont>
#include <QPainter>
#include <QPen>
#include <QPolygonF>
#include <QRectF>
#include <QString>

#include <BRepAdaptor_Curve.hxx>
#include <GeomAbs_CurveType.hxx>
#include <HLRAlgo_Projector.hxx>
#include <HLRBRep_Algo.hxx>
#include <HLRBRep_HLRToShape.hxx>
#include <Standard_Failure.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <gp_Ax2.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <vector>

#include "sketchcad/model_builder.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/sketch_fill.h"

namespace sketchcad {
namespace {

const QColor kInk(28, 43, 58);
const QColor kDimension(21, 101, 192);
const QColor kHidden(156, 168, 181);
const QColor kPaper(255, 255, 255);

struct ProjectedView {
  std::vector<QPolygonF> visible;
  std::vector<QPolygonF> hidden;
  QRectF bounds;
};

QPolygonF sample_edge(const TopoDS_Edge& edge) {
  BRepAdaptor_Curve curve(edge);
  const double first = curve.FirstParameter();
  const double last = curve.LastParameter();
  if (!std::isfinite(first) || !std::isfinite(last) || last <= first)
    return {};
  int segments = 24;
  if (curve.GetType() == GeomAbs_Line)
    segments = 1;
  else if (curve.GetType() == GeomAbs_Circle)
    segments = 48;
  QPolygonF polygon;
  polygon.reserve(segments + 1);
  for (int index = 0; index <= segments; ++index) {
    const double parameter =
        first + (last - first) * static_cast<double>(index) /
                    static_cast<double>(segments);
    const gp_Pnt point = curve.Value(parameter);
    polygon << QPointF(point.X(), point.Y());
  }
  return polygon;
}

void append_edges(const TopoDS_Shape& shape, bool hidden,
                  ProjectedView& view) {
  if (shape.IsNull()) return;
  for (TopExp_Explorer it(shape, TopAbs_EDGE); it.More(); it.Next()) {
    const TopoDS_Edge edge = TopoDS::Edge(it.Current());
    QPolygonF polygon;
    try {
      polygon = sample_edge(edge);
    } catch (const Standard_Failure&) {
      continue;
    }
    if (polygon.size() < 2) continue;
    bool distinct = false;
    for (int index = 1; index < polygon.size(); ++index)
      if (polygon[index] != polygon.front()) distinct = true;
    if (!distinct) continue;
    view.bounds = view.bounds.united(polygon.boundingRect());
    if (hidden)
      view.hidden.push_back(std::move(polygon));
    else
      view.visible.push_back(std::move(polygon));
  }
}

ProjectedView project_view(const TopoDS_Shape& shape, const gp_Ax2& axis,
                           bool include_hidden) {
  ProjectedView view;
  Handle(HLRBRep_Algo) algorithm = new HLRBRep_Algo();
  algorithm->Add(shape);
  HLRAlgo_Projector projector(axis);
  algorithm->Projector(projector);
  algorithm->Update();
  algorithm->Hide();
  HLRBRep_HLRToShape hlr(algorithm);
  append_edges(hlr.VCompound(), false, view);
  append_edges(hlr.OutLineVCompound(), false, view);
  append_edges(hlr.Rg1LineVCompound(), false, view);
  if (include_hidden) {
    append_edges(hlr.HCompound(), true, view);
    append_edges(hlr.OutLineHCompound(), true, view);
    append_edges(hlr.Rg1LineHCompound(), true, view);
  }
  return view;
}

QPolygonF to_screen(const QPolygonF& polygon, const QPointF& screen_center,
                    const QPointF& view_center, double scale) {
  QPolygonF result;
  result.reserve(polygon.size());
  for (const QPointF& point : polygon) {
    result << QPointF(
        screen_center.x() + (point.x() - view_center.x()) * scale,
        screen_center.y() - (point.y() - view_center.y()) * scale);
  }
  return result;
}

void draw_projected_view(QPainter& painter, const ProjectedView& view,
                         const QRectF& box, double scale,
                         bool draw_hidden, bool label) {
  if (view.bounds.isEmpty()) return;
  const QPointF center = box.center();
  const QPointF model_center = view.bounds.center();
  QPen hidden_pen(kHidden);
  hidden_pen.setWidthF(1.0);
  hidden_pen.setStyle(Qt::DashLine);
  QPen visible_pen(kInk);
  visible_pen.setWidthF(1.35);
  if (draw_hidden) {
    painter.setPen(hidden_pen);
    for (const auto& polygon : view.hidden)
      painter.drawPolyline(to_screen(polygon, center, model_center, scale));
  }
  painter.setPen(visible_pen);
  for (const auto& polygon : view.visible)
    painter.drawPolyline(to_screen(polygon, center, model_center, scale));
  if (label) {
    QFont font;
    font.setPixelSize(18);
    font.setBold(true);
    font.setLetterSpacing(QFont::AbsoluteSpacing, 1.5);
    painter.setFont(font);
    painter.setPen(kInk);
    const QRectF label_rect(box.left(), box.top() - 34, box.width(), 24);
    painter.drawText(label_rect, Qt::AlignCenter, "FRONT");
  }
}

void draw_arrow_head(QPainter& painter, const QPointF& tip,
                     const QPointF& toward, double size) {
  QPointF direction = toward - tip;
  const double length = std::hypot(direction.x(), direction.y());
  if (length < 1e-9) return;
  direction /= length;
  const QPointF normal(-direction.y(), direction.x());
  QPolygonF arrow;
  arrow << tip << tip + direction * size + normal * (size * 0.28)
        << tip + direction * size - normal * (size * 0.28);
  painter.save();
  painter.setBrush(kDimension);
  painter.setPen(Qt::NoPen);
  painter.drawPolygon(arrow);
  painter.restore();
}

QString dimension_label(const QString& name, double value) {
  return name + " " + QString::number(value, 'f', 1);
}

void draw_orthographic_dimensions(QPainter& painter, const QRectF& box,
                                  const QPointF& view_center, double scale,
                                  double horizontal_min, double horizontal_max,
                                  double vertical_min, double vertical_max,
                                  const QString& horizontal_label,
                                  const QString& vertical_label,
                                  const QFont& font, bool draw_vertical) {
  const auto screen_x = [&](double x) {
    return box.center().x() + (x - view_center.x()) * scale;
  };
  const auto screen_y = [&](double y) {
    return box.center().y() - (y - view_center.y()) * scale;
  };
  QPen pen(kDimension);
  pen.setWidthF(1.1);
  QPen extension = pen;
  extension.setWidthF(0.8);
  painter.setFont(font);
  painter.setPen(pen);
  const double left = screen_x(horizontal_min);
  const double right = screen_x(horizontal_max);
  const double bottom = screen_y(vertical_min);
  const double dimension_y = bottom + 44.0;
  painter.setPen(extension);
  painter.drawLine(QPointF(left, bottom), QPointF(left, dimension_y + 6));
  painter.drawLine(QPointF(right, bottom), QPointF(right, dimension_y + 6));
  painter.setPen(pen);
  painter.drawLine(QPointF(left, dimension_y), QPointF(right, dimension_y));
  draw_arrow_head(painter, QPointF(left, dimension_y),
                  QPointF(right, dimension_y), 11.0);
  draw_arrow_head(painter, QPointF(right, dimension_y),
                  QPointF(left, dimension_y), 11.0);
  painter.drawText(QRectF((left + right) / 2.0 - 90, dimension_y - 27, 180, 22),
                   Qt::AlignCenter,
                   dimension_label(horizontal_label,
                                   horizontal_max - horizontal_min));
  if (!draw_vertical) return;
  const double top = screen_y(vertical_max);
  const double dimension_x = left - 54.0;
  painter.setPen(extension);
  painter.drawLine(QPointF(left, top), QPointF(dimension_x - 6, top));
  painter.drawLine(QPointF(left, bottom),
                   QPointF(dimension_x - 6, bottom));
  painter.setPen(pen);
  painter.drawLine(QPointF(dimension_x, top), QPointF(dimension_x, bottom));
  draw_arrow_head(painter, QPointF(dimension_x, top),
                  QPointF(dimension_x, bottom), 11.0);
  draw_arrow_head(painter, QPointF(dimension_x, bottom),
                  QPointF(dimension_x, top), 11.0);
  painter.save();
  painter.translate(dimension_x - 18, (top + bottom) / 2.0);
  painter.rotate(-90);
  painter.drawText(QRectF(-90, -12, 180, 24), Qt::AlignCenter,
                   dimension_label(vertical_label,
                                   vertical_max - vertical_min));
  painter.restore();
}

void draw_title_block(QPainter& painter, const QRectF& sheet, const QRectF& area,
                      const std::array<double, 6>& bounds, const QFont& font) {
  painter.save();
  painter.setPen(QPen(kInk, 1.2));
  painter.setBrush(kPaper);
  painter.drawRect(area);
  const double x = area.left();
  const double y = area.top();
  const double row = area.height() / 3.0;
  painter.setPen(QPen(kInk, 1.0));
  painter.drawLine(QPointF(x, y + row), QPointF(area.right(), y + row));
  painter.drawLine(QPointF(x, y + 2 * row), QPointF(area.right(), y + 2 * row));
  painter.setPen(kInk);
  QFont title = font;
  title.setPixelSize(22);
  title.setBold(true);
  painter.setFont(title);
  painter.drawText(QRectF(x + 16, y + 6, area.width() - 32, row - 12),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   "SketchCAD · PART DRAWING");
  QFont small = font;
  small.setPixelSize(15);
  painter.setFont(small);
  const QString size = QString("X %1 × Y %2 × Z %3 mm")
                           .arg(QString::number(bounds[3] - bounds[0], 'f', 1))
                           .arg(QString::number(bounds[4] - bounds[1], 'f', 1))
                           .arg(QString::number(bounds[5] - bounds[2], 'f', 1));
  painter.drawText(QRectF(x + 16, y + row + 6, area.width() - 32, row - 12),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   "Automatic sheet · " + size);
  painter.drawText(QRectF(x + 16, y + 2 * row + 6, area.width() - 32,
                          row - 12),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   "Front / top / right / iso · mm");
  Q_UNUSED(sheet);
  painter.restore();
}

}  // namespace


QString dimension_kind_title(const std::string& kind) {
  if (kind == "extrusion") return "Extrusion";
  if (kind == "cut_depth") return "Cut depth";
  if (kind == "emboss") return "Emboss";
  if (kind == "fillet") return "Fillet";
  if (kind == "text") return "Text";
  if (kind == "circle") return "Hole";
  if (kind == "arc") return "Arc";
  if (kind == "diamond") return "Rhombus";
  if (kind == "helix") return "Helix";
  if (kind == "box") return "Box";
  if (kind == "ellipsoid") return "Ellipsoid";
  if (kind == "cylinder") return "Cylinder";
  if (kind == "torus") return "Torus";
  if (kind == "wool") return "Wool";
  return QString::fromStdString(kind);
}

QString dimension_note(const DimensionObservation& dimension) {
  const QString kind = dimension_kind_title(dimension.kind);
  const QString label = QString::fromStdString(dimension.label);
  const QString unit = QString::fromStdString(dimension.unit);
  QString text = kind + " " + label + " " +
                 QString::number(dimension.value, 'f', 1);
  if (!unit.isEmpty()) text += " " + unit;
  if (!dimension.detail.empty())
    text += " · " + QString::fromStdString(dimension.detail);
  return text;
}

QString gost_number(double value) {
  const double rounded = std::round(value * 100.0) / 100.0;
  if (std::abs(rounded - std::round(rounded)) < 1e-9)
    return QString::number(static_cast<long long>(std::llround(rounded)));
  QString text = QString::number(rounded, 'f', 2);
  while (text.endsWith('0')) text.chop(1);
  if (text.endsWith('.')) text.chop(1);
  return text.replace('.', ',');
}

void draw_local_horizontal_dimension(QPainter& painter,
                                     const QPointF& left_vertex,
                                     const QPointF& right_vertex,
                                     double dimension_y, const QString& text,
                                     const QFont& font) {
  constexpr double kOvershoot = 5.0;
  QPen extension(kDimension);
  extension.setWidthF(0.8);
  painter.setPen(extension);
  painter.drawLine(left_vertex,
                   QPointF(left_vertex.x(), dimension_y - kOvershoot));
  painter.drawLine(right_vertex,
                   QPointF(right_vertex.x(), dimension_y - kOvershoot));
  QPen pen(kDimension);
  pen.setWidthF(1.1);
  painter.setPen(pen);
  const QPointF left(left_vertex.x(), dimension_y);
  const QPointF right(right_vertex.x(), dimension_y);
  painter.drawLine(left, right);
  draw_arrow_head(painter, left, right, 7.0);
  draw_arrow_head(painter, right, left, 7.0);
  painter.setFont(font);
  const double middle = (left.x() + right.x()) / 2.0;
  painter.drawText(QRectF(middle - 40, dimension_y - 27, 80, 20),
                   Qt::AlignCenter, text);
}

void draw_local_vertical_dimension(QPainter& painter,
                                   const QPointF& top_vertex,
                                   const QPointF& bottom_vertex,
                                   double dimension_x, const QString& text,
                                   const QFont& font) {
  constexpr double kOvershoot = 5.0;
  QPen extension(kDimension);
  extension.setWidthF(0.8);
  painter.setPen(extension);
  painter.drawLine(top_vertex,
                   QPointF(dimension_x - kOvershoot, top_vertex.y()));
  painter.drawLine(bottom_vertex,
                   QPointF(dimension_x - kOvershoot, bottom_vertex.y()));
  QPen pen(kDimension);
  pen.setWidthF(1.1);
  painter.setPen(pen);
  const QPointF top(dimension_x, top_vertex.y());
  const QPointF bottom(dimension_x, bottom_vertex.y());
  painter.drawLine(top, bottom);
  draw_arrow_head(painter, top, bottom, 7.0);
  draw_arrow_head(painter, bottom, top, 7.0);
  painter.save();
  painter.translate(dimension_x - 16, (top.y() + bottom.y()) / 2.0);
  painter.rotate(-90);
  painter.setFont(font);
  painter.drawText(QRectF(-40, -11, 80, 22), Qt::AlignCenter, text);
  painter.restore();
}

void draw_diamond_dimensions(QPainter& painter, const PartDefinition& definition,
                             const PartBuild& build, double scale,
                             const QRectF& front_box, const QRectF& top_box,
                             const QRectF& right_box,
                             std::vector<std::string>& dimensions) {
  if (build.bodies.size() != 1) return;
  QFont font;
  font.setPixelSize(15);
  for (const auto& feature : definition.features) {
    const auto* polygon = std::get_if<PartSketch>(&feature.operation);
    if (!polygon || !polygon->support.is_body()) continue;
    QRectF box;
    double sign_x = 1.0;
    double sign_y = 1.0;
    switch (polygon->support.face) {
      case BodyFace::kTop:
        box = top_box;
        break;
      case BodyFace::kBottom:
        box = top_box;
        sign_y = -1.0;
        break;
      case BodyFace::kFront:
        box = front_box;
        break;
      case BodyFace::kBack:
        box = front_box;
        sign_y = -1.0;
        break;
      case BodyFace::kRight:
        box = right_box;
        break;
      case BodyFace::kLeft:
        box = right_box;
        sign_x = -1.0;
        break;
      default:
        continue;
    }
    const auto groups = detect_diamond_groups(polygon->sketch);
    double extra = 0.0;
    for (const auto& group : groups) {
      if (group.centers.empty()) continue;
      const auto map = [&](Position local) {
        return QPointF(box.center().x() + sign_x * local.x * scale,
                       box.center().y() - sign_y * local.y * scale);
      };
      QPointF chosen;
      double best_y = std::numeric_limits<double>::infinity();
      double best_x = std::numeric_limits<double>::infinity();
      for (const auto& center : group.centers) {
        const QPointF point = map(center);
        if (point.y() < best_y - 0.5 ||
            (std::abs(point.y() - best_y) <= 0.5 && point.x() < best_x)) {
          chosen = point;
          best_y = point.y();
          best_x = point.x();
        }
      }
      const double half_width = group.width / 2.0 * scale;
      const double half_height = group.height / 2.0 * scale;
      const double dimension_y = chosen.y() - half_height - 20.0 - extra;
      draw_local_horizontal_dimension(
          painter, QPointF(chosen.x() - half_width, chosen.y()),
          QPointF(chosen.x() + half_width, chosen.y()), dimension_y,
          gost_number(group.width), font);
      const double dimension_x = chosen.x() - half_width - 20.0 - extra;
      draw_local_vertical_dimension(
          painter, QPointF(chosen.x(), chosen.y() - half_height),
          QPointF(chosen.x(), chosen.y() + half_height), dimension_x,
          gost_number(group.height), font);
      dimensions.push_back(gost_number(group.width).toStdString());
      dimensions.push_back(gost_number(group.height).toStdString());
      extra += 26.0;
    }
  }
}

void draw_feature_dimensions(QPainter& painter, const QRectF& box,
                             const std::vector<std::string>& notes,
                             const QFont& base_font) {
  if (notes.empty()) return;
  constexpr std::size_t kMaxLines = 6;
  const std::size_t shown = notes.size() > kMaxLines ? kMaxLines - 1
                                                     : notes.size();
  const bool more = notes.size() > kMaxLines;
  const int lines = static_cast<int>(shown) + (more ? 1 : 0);
  painter.save();
  painter.setPen(QPen(kInk, 1.1));
  painter.setBrush(kPaper);
  painter.drawRect(box);
  QFont title = base_font;
  title.setPixelSize(14);
  title.setBold(true);
  painter.setFont(title);
  painter.setPen(kInk);
  painter.drawText(QRectF(box.left() + 10, box.top() + 4, box.width() - 20,
                          20),
                   Qt::AlignLeft | Qt::AlignVCenter, "FEATURE DIMENSIONS");
  QFont line_font = base_font;
  line_font.setPixelSize(13);
  painter.setFont(line_font);
  for (int index = 0; index < lines; ++index) {
    const QString line =
        (more && index == static_cast<int>(shown))
            ? QStringLiteral("…")
            : QString::fromStdString(notes[static_cast<std::size_t>(index)]);
    painter.drawText(QRectF(box.left() + 10, box.top() + 28 + index * 16,
                            box.width() - 20, 16),
                     Qt::AlignLeft | Qt::AlignVCenter, line);
  }
  painter.restore();
}

std::optional<PartDrawing> render_part_drawing(const PartDefinition& definition,
                                               int width, int height) {
  if (width < 640 || height < 480 || width > 4096 || height > 4096)
    return std::nullopt;
  const auto built = rebuild_part(definition);
  if (!std::holds_alternative<PartBuild>(built)) return std::nullopt;
  const auto& build = std::get<PartBuild>(built);
  if (build.body.shape.IsNull()) return std::nullopt;
  const auto bounds = build.body.bounds;
  const double span_x = bounds[3] - bounds[0];
  const double span_y = bounds[4] - bounds[1];
  const double span_z = bounds[5] - bounds[2];
  if (!std::isfinite(span_x) || !std::isfinite(span_y) ||
      !std::isfinite(span_z) || span_x <= 0 || span_y <= 0 || span_z <= 0)
    return std::nullopt;
  try {
    const gp_Pnt origin(0, 0, 0);
    const ProjectedView front = project_view(
        build.body.shape, gp_Ax2(origin, gp_Dir(0, -1, 0), gp_Dir(1, 0, 0)),
        true);
    const ProjectedView top = project_view(
        build.body.shape, gp_Ax2(origin, gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)),
        true);
    const ProjectedView right = project_view(
        build.body.shape, gp_Ax2(origin, gp_Dir(1, 0, 0), gp_Dir(0, 1, 0)),
        true);
    const ProjectedView iso = project_view(
        build.body.shape, gp_Ax2(origin, gp_Dir(1, -1, 1), gp_Dir(1, 1, 0)),
        false);
    if (front.bounds.isEmpty() || top.bounds.isEmpty() ||
        right.bounds.isEmpty())
      return std::nullopt;
    std::vector<std::string> notes;
    std::vector<std::string> view_dimensions;
    for (const auto& dimension :
         collect_dimensions(definition, {}, bounds)) {
      if (dimension.kind == "overall_x" || dimension.kind == "overall_y" ||
          dimension.kind == "overall_z" || dimension.kind == "sketch")
        continue;
      notes.push_back(dimension_note(dimension).toStdString());
    }

    QImage image(width, height, QImage::Format_RGB32);
    image.fill(kPaper);
    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    QFont base_font;
    base_font.setPixelSize(16);

    const double margin = std::max(28.0, width * 0.032);
    const QRectF sheet(margin, margin, width - 2 * margin, height - 2 * margin);
    painter.setPen(QPen(kInk, 2.0));
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(sheet);

    const double x0 = sheet.left() + width * 0.04;
    const double y0 = sheet.top() + height * 0.045;
    const double left_width = width * 0.38;
    const double ortho_height = height * 0.27;
    const QRectF front_box(x0, y0, left_width, ortho_height);
    const QRectF top_box(x0, y0 + ortho_height + height * 0.08, left_width,
                         ortho_height);
    const QRectF right_box(x0 + left_width + width * 0.06, y0,
                           width * 0.24, ortho_height);
    const QRectF iso_box(right_box.left(), top_box.top(), width * 0.27,
                         height * 0.28);
    const QRectF title_box(sheet.right() - width * 0.31,
                           sheet.bottom() - height * 0.125, width * 0.31,
                           height * 0.125);

    const auto fit = [](const QRectF& box, double span_a, double span_b) {
      return std::min(box.width() * 0.78 / span_a,
                      box.height() * 0.78 / span_b);
    };
    double ortho_scale = std::min({fit(front_box, span_x, span_z),
                                   fit(top_box, span_x, span_y),
                                   fit(right_box, span_y, span_z)});
    if (!std::isfinite(ortho_scale) || ortho_scale <= 0) return std::nullopt;

    draw_projected_view(painter, front, front_box, ortho_scale, true, true);
    draw_projected_view(painter, top, top_box, ortho_scale, true, false);
    draw_projected_view(painter, right, right_box, ortho_scale, true, false);
    if (!iso.bounds.isEmpty()) {
      const double iso_scale =
          0.78 * std::min(iso_box.width() / iso.bounds.width(),
                          iso_box.height() / iso.bounds.height());
      if (std::isfinite(iso_scale) && iso_scale > 0) {
        const QPointF iso_center = iso_box.center();
        const QPointF model_center = iso.bounds.center();
        QPen pen(kInk);
        pen.setWidthF(1.2);
        painter.setPen(pen);
        for (const auto& polygon : iso.visible)
          painter.drawPolyline(
              to_screen(polygon, iso_center, model_center, iso_scale));
      }
    }

    QFont label_font;
    label_font.setPixelSize(18);
    label_font.setBold(true);
    label_font.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
    painter.setFont(label_font);
    painter.setPen(kInk);
    painter.drawText(QRectF(front_box.left(), front_box.top() - 34,
                            front_box.width(), 24),
                     Qt::AlignCenter, "FRONT");
    painter.drawText(QRectF(top_box.left(), top_box.top() - 34,
                            top_box.width(), 24),
                     Qt::AlignCenter, "TOP");
    painter.drawText(QRectF(right_box.left(), right_box.top() - 34,
                            right_box.width(), 24),
                     Qt::AlignCenter, "RIGHT");
    painter.drawText(QRectF(iso_box.left(), iso_box.top() - 34,
                            iso_box.width(), 24),
                     Qt::AlignCenter, "ISO");

    QFont dim_font;
    dim_font.setPixelSize(18);
    draw_orthographic_dimensions(
        painter, front_box, front.bounds.center(), ortho_scale, bounds[0],
        bounds[3], bounds[2], bounds[5], "X", "Z", dim_font, true);
    draw_orthographic_dimensions(
        painter, top_box, top.bounds.center(), ortho_scale, bounds[0],
        bounds[3], bounds[1], bounds[4], "X", "Y", dim_font, true);
    draw_diamond_dimensions(painter, definition, build, ortho_scale, front_box,
                            top_box, right_box, view_dimensions);
    draw_title_block(painter, sheet, title_box, bounds, base_font);
    if (!notes.empty()) {
      const int visible = std::min<int>(6, static_cast<int>(notes.size()));
      const QRectF notes_box(x0,
                             sheet.bottom() - height * 0.02 -
                                 (32.0 + visible * 16.0),
                             width * 0.58, 32.0 + visible * 16.0);
      draw_feature_dimensions(painter, notes_box, notes, base_font);
    }
    painter.end();
    return PartDrawing{image, bounds, notes, view_dimensions};
  } catch (const Standard_Failure&) {
    return std::nullopt;
  }
}

std::optional<std::string> render_part_drawing_data_url(
    const PartDefinition& definition, int width, int height) {
  const auto drawing = render_part_drawing(definition, width, height);
  if (!drawing) return std::nullopt;
  QByteArray bytes;
  QBuffer buffer(&bytes);
  if (!buffer.open(QIODevice::WriteOnly)) return std::nullopt;
  if (!drawing->image.save(&buffer, "PNG")) return std::nullopt;
  return "data:image/png;base64," + bytes.toBase64().toStdString();
}

}  // namespace sketchcad
