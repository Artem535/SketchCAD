#include "font_outline.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QPainterPath>
#include <QRectF>

namespace sketchcad {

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
  // Glyph curves are sampled at a large pixel size before scaling to mm.
  font.setPixelSize(1000);
  QPainterPath path;
  path.addText(0, 0, font, text);
  QFontDatabase::removeApplicationFont(font_id);
  if (path.isEmpty()) return std::nullopt;
  const QRectF box = path.boundingRect();
  if (!(box.height() > 0) || !(box.width() > 0)) return std::nullopt;
  const double scale = height / box.height();
  constexpr int kCurveSamples = 16;
  constexpr double kPointEpsilon = 1e-7;
  constexpr double kCurveSpacing = 2e-6;
  Sketch sketch;
  Position start{}, cursor{};
  bool active = false;
  EntityId start_id = 0;
  EntityId current_id = 0;
  int segments = 0;

  const auto map = [&](const QPointF& point) {
    return Position{(point.x() - box.center().x()) * scale,
                    -(point.y() - box.center().y()) * scale};
  };
  const auto same = [](Position a, Position b, double epsilon) {
    return std::hypot(a.x - b.x, a.y - b.y) <= epsilon;
  };
  const auto create_mapped = [&](Position local) -> std::optional<EntityId> {
    return sketch.create_point(local);
  };
  const auto ensure_start = [&]() -> bool {
    if (start_id != 0) return true;
    const auto point = create_mapped(start);
    if (!point) return false;
    start_id = *point;
    current_id = *point;
    return true;
  };
  const auto finish = [&](bool close) -> bool {
    if (!active) return true;
    if (segments > 0) {
      if (!ensure_start()) return false;
      if (close && !same(cursor, start, kPointEpsilon))
        if (!sketch.create_line(current_id, start_id)) return false;
    }
    active = false;
    start_id = 0;
    current_id = 0;
    segments = 0;
    return true;
  };
  const auto begin = [&](Position local) -> bool {
    start = local;
    cursor = local;
    active = true;
    start_id = 0;
    current_id = 0;
    segments = 0;
    return true;
  };
  const auto ensure_active = [&]() -> bool { return active || begin(cursor); };
  const auto add_line = [&](Position target) -> bool {
    if (!ensure_active() || !ensure_start()) return false;
    if (same(cursor, target, kPointEpsilon)) {
      cursor = target;
      return true;
    }
    EntityId target_id = 0;
    if (same(target, start, kPointEpsilon)) {
      target_id = start_id;
    } else {
      const auto point = create_mapped(target);
      if (!point) return false;
      target_id = *point;
    }
    if (current_id == target_id) {
      cursor = target;
      return true;
    }
    if (!sketch.create_line(current_id, target_id)) return false;
    current_id = target_id;
    cursor = target;
    ++segments;
    return true;
  };
  const auto add_curve = [&](const std::vector<Position>& samples) -> bool {
    if (!ensure_active() || !ensure_start()) return false;
    std::vector<EntityId> ids;
    ids.push_back(current_id);
    Position last = cursor;
    for (std::size_t index = 0; index < samples.size(); ++index) {
      const Position position = samples[index];
      const bool last_sample = index + 1 == samples.size();
      const bool duplicate = same(position, last, kCurveSpacing);
      if (last_sample && same(position, start, kPointEpsilon)) {
        if (!duplicate && ids.back() != start_id) ids.push_back(start_id);
        continue;
      }
      if (duplicate) continue;
      const auto point = create_mapped(position);
      if (!point) return false;
      ids.push_back(*point);
      last = position;
    }
    if (ids.size() < 2) {
      current_id = ids.back();
      return true;
    }
    if (!sketch.create_spline_from_points(ids, false)) return false;
    current_id = ids.back();
    ++segments;
    return true;
  };

  for (int index = 0; index < path.elementCount(); ++index) {
    const QPainterPath::Element element = path.elementAt(index);
    if (element.type == QPainterPath::MoveToElement) {
      if (!finish(true)) return std::nullopt;
      if (!begin(map(element))) return std::nullopt;
    } else if (element.type == QPainterPath::LineToElement) {
      if (!add_line(map(element))) return std::nullopt;
    } else if (element.type == QPainterPath::CurveToElement) {
      if (index + 2 >= path.elementCount()) return std::nullopt;
      const QPainterPath::Element second = path.elementAt(index + 1);
      const QPainterPath::Element end = path.elementAt(index + 2);
      if (second.type != QPainterPath::CurveToDataElement ||
          end.type != QPainterPath::CurveToDataElement)
        return std::nullopt;
      if (!ensure_active() || !ensure_start()) return std::nullopt;
      const Position first = map(element);
      const Position control = map(second);
      const Position target = map(end);
      const Position origin = cursor;
      std::vector<Position> samples;
      samples.reserve(kCurveSamples);
      for (int step = 1; step <= kCurveSamples; ++step) {
        const double t = step / static_cast<double>(kCurveSamples);
        const double u = 1 - t;
        samples.push_back(
            {u * u * u * origin.x + 3 * u * u * t * first.x +
                 3 * u * t * t * control.x + t * t * t * target.x,
             u * u * u * origin.y + 3 * u * u * t * first.y +
                 3 * u * t * t * control.y + t * t * t * target.y});
      }
      if (!add_curve(samples)) return std::nullopt;
      cursor = target;
      index += 2;
    } else {
      return std::nullopt;
    }
  }
  if (!finish(true)) return std::nullopt;
  if (sketch.entities().empty()) return std::nullopt;
  return sketch;
}

}  // namespace sketchcad
