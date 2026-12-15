#include "image_regions.h"

#include <QImage>
#include <QImageReader>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace {

std::vector<sketchcad::TraceContours> scale_regions(
    const std::vector<sketchcad::TraceContours>& pixels, double width_mm) {
  if (pixels.empty() || !std::isfinite(width_mm) || !(width_mm > 0))
    return {};
  double min_x = 0, max_x = 0, min_y = 0, max_y = 0;
  bool first = true;
  for (const auto& region : pixels) {
    for (const auto& point : region.outer) {
      if (first) {
        min_x = max_x = point.x;
        min_y = max_y = point.y;
        first = false;
      } else {
        min_x = std::min(min_x, point.x);
        max_x = std::max(max_x, point.x);
        min_y = std::min(min_y, point.y);
        max_y = std::max(max_y, point.y);
      }
    }
  }
  if (first) return {};
  const double extent = max_x - min_x;
  if (!std::isfinite(extent) || extent <= 1.0) return {};
  const double scale = width_mm / extent;
  const double center_x = 0.5 * (min_x + max_x);
  const double center_y = 0.5 * (min_y + max_y);
  const auto map = [&](const sketchcad::Position& point) {
    return sketchcad::Position{(point.x - center_x) * scale,
                               (center_y - point.y) * scale};
  };
  std::vector<sketchcad::TraceContours> result;
  result.reserve(pixels.size());
  for (const auto& region : pixels) {
    sketchcad::TraceContours scaled;
    scaled.outer.reserve(region.outer.size());
    for (const auto& point : region.outer) scaled.outer.push_back(map(point));
    scaled.holes.reserve(region.holes.size());
    for (const auto& hole : region.holes) {
      std::vector<sketchcad::Position> mapped;
      mapped.reserve(hole.size());
      for (const auto& point : hole) mapped.push_back(map(point));
      scaled.holes.push_back(std::move(mapped));
    }
    result.push_back(std::move(scaled));
  }
  return result;
}

}  // namespace

std::vector<sketchcad::TraceContours> trace_image_regions(
    const QString& path, const ImageRegionTraceOptions& options) {
  if (!std::isfinite(options.width_mm) || !(options.width_mm > 0) ||
      !(options.width_mm <= 1e6))
    return {};
  QImageReader reader(path);
  reader.setAutoTransform(true);
  const QImage image = reader.read();
  if (image.isNull()) return {};
  const QImage gray = image.convertToFormat(QImage::Format_Grayscale8);
  if (gray.isNull()) return {};
  std::vector<std::uint8_t> pixels(
      static_cast<std::size_t>(gray.width()) * gray.height());
  for (int y = 0; y < gray.height(); ++y)
    std::copy(gray.constScanLine(y), gray.constScanLine(y) + gray.width(),
              pixels.begin() + static_cast<std::ptrdiff_t>(y) * gray.width());
  auto mask = sketchcad::otsu_foreground_mask(pixels, gray.width(), gray.height());
  if (mask.empty()) return {};
  if (options.invert)
    for (auto& value : mask) value = value ? 0 : 1;
  auto regions = sketchcad::trace_mask_regions(
      mask, gray.width(), gray.height(), 2.0, 20.0, 20.0,
      options.exclude_border);
  if (!options.all_components && regions.size() > 1) regions.resize(1);
  return scale_regions(regions, options.width_mm);
}
