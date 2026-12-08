#include "reference_trace.h"

#include <QImage>
#include <QImageReader>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace {

std::optional<sketchcad::TraceContours> scale_contours(
    const sketchcad::TraceContours& pixels, double width_mm) {
  if (pixels.outer.size() < 3 || !std::isfinite(width_mm) || width_mm <= 0)
    return std::nullopt;
  double min_x = pixels.outer.front().x;
  double max_x = min_x;
  double min_y = pixels.outer.front().y;
  double max_y = min_y;
  for (const auto& point : pixels.outer) {
    min_x = std::min(min_x, point.x);
    max_x = std::max(max_x, point.x);
    min_y = std::min(min_y, point.y);
    max_y = std::max(max_y, point.y);
  }
  const double extent = max_x - min_x;
  if (!std::isfinite(extent) || extent <= 1.0) return std::nullopt;
  const double scale = width_mm / extent;
  const double center_x = 0.5 * (min_x + max_x);
  const double center_y = 0.5 * (min_y + max_y);
  const auto map = [&](const sketchcad::Position& point) {
    return sketchcad::Position{(point.x - center_x) * scale,
                               (center_y - point.y) * scale};
  };
  sketchcad::TraceContours result;
  result.outer.reserve(pixels.outer.size());
  for (const auto& point : pixels.outer) result.outer.push_back(map(point));
  result.holes.reserve(pixels.holes.size());
  for (const auto& hole : pixels.holes) {
    if (hole.size() < 3) continue;
    std::vector<sketchcad::Position> mapped;
    mapped.reserve(hole.size());
    for (const auto& point : hole) mapped.push_back(map(point));
    result.holes.push_back(std::move(mapped));
  }
  return result;
}

}  // namespace

std::optional<sketchcad::TraceContours> trace_reference_image(
    const QString& path, double width_mm) {
  QImageReader reader(path);
  reader.setAutoTransform(true);
  const QImage image = reader.read();
  if (image.isNull()) return std::nullopt;
  const QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
  if (gray.isNull()) return std::nullopt;
  std::vector<std::uint8_t> pixels(
      static_cast<std::size_t>(gray.width()) * gray.height());
  for (int y = 0; y < gray.height(); ++y)
    std::copy(gray.constScanLine(y), gray.constScanLine(y) + gray.width(),
              pixels.begin() + static_cast<std::ptrdiff_t>(y) * gray.width());
  const auto mask =
      sketchcad::otsu_foreground_mask(pixels, gray.width(), gray.height());
  if (mask.empty()) return std::nullopt;
  const auto contours = sketchcad::trace_foreground_mask(
      mask, gray.width(), gray.height(), 2.0, 20.0);
  return scale_contours(contours, width_mm);
}
