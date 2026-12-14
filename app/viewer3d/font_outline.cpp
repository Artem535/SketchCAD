#include "font_outline.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QPainterPath>
#include <QPolygonF>
#include <QRectF>

namespace sketchcad {
namespace {

bool same_point(Position a, Position b) {
  return std::abs(a.x - b.x) <= 1e-9 && std::abs(a.y - b.y) <= 1e-9;
}

}  // namespace

std::optional<Sketch> font_text_sketch(const QString& font_path,
                                       const QString& text, double height) {
  if (font_path.isEmpty() || text.trimmed().isEmpty() ||
      !std::isfinite(height) || !(height > 0) ||
      text.contains(QLatin1Char('\n')) || text.contains(QLatin1Char('\r')) ||
      !QFileInfo::exists(font_path))
    return std::nullopt;
  const int font_id = QFontDatabase::addApplicationFont(font_path);
  if (font_id < 0) return std::nullopt;
  const QStringList families = QFontDatabase::applicationFontFamilies(font_id);
  if (families.isEmpty()) {
    QFontDatabase::removeApplicationFont(font_id);
    return std::nullopt;
  }
  QFont font(families.front());
  // The glyphs are built at a large pixel size so QPainterPath tessellates
  // curves finely before we scale them to millimetres.
  font.setPixelSize(1000);
  QPainterPath path;
  path.addText(0, 0, font, text);
  QFontDatabase::removeApplicationFont(font_id);
  if (path.isEmpty()) return std::nullopt;
  const QRectF box = path.boundingRect();
  if (!(box.height() > 0) || !(box.width() > 0)) return std::nullopt;
  const double scale = height / box.height();
  const QList<QPolygonF> polygons = path.toSubpathPolygons();
  if (polygons.isEmpty()) return std::nullopt;
  Sketch sketch;
  for (const QPolygonF& polygon : polygons) {
    std::vector<Position> points;
    points.reserve(static_cast<std::size_t>(polygon.size()));
    for (const QPointF& point : polygon) {
      const Position mapped{(point.x() - box.center().x()) * scale,
                            -(point.y() - box.center().y()) * scale};
      if (!points.empty() && same_point(points.back(), mapped)) continue;
      points.push_back(mapped);
    }
    if (points.size() >= 2 && same_point(points.front(), points.back()))
      points.pop_back();
    if (points.size() < 3) continue;
    if (!sketch.create_polyline(points, true)) return std::nullopt;
  }
  if (sketch.entities().empty()) return std::nullopt;
  return sketch;
}

}  // namespace sketchcad
