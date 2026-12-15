#include "sketchcad/image_trace.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <utility>
#include <vector>

namespace sketchcad {
namespace {

using Loop = std::vector<Position>;

int key_of(int x, int y, int stride) { return y * stride + x; }

Position position_of(int key, int stride) {
  return {static_cast<double>(key % stride),
          static_cast<double>(key / stride)};
}

double signed_area(const Loop& loop) {
  double area = 0;
  for (std::size_t i = 0; i < loop.size(); ++i) {
    const Position& a = loop[i];
    const Position& b = loop[(i + 1) % loop.size()];
    area += a.x * b.y - b.x * a.y;
  }
  return 0.5 * area;
}

double point_segment_distance(Position p, Position a, Position b) {
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  const double length2 = dx * dx + dy * dy;
  if (length2 <= 0.0) return std::hypot(p.x - a.x, p.y - a.y);
  const double t =
      std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length2, 0.0, 1.0);
  return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

Loop simplify(const Loop& loop, double tolerance) {
  if (loop.size() < 4 || tolerance <= 0.0) return loop;
  // Close the loop for Douglas-Peucker, then drop the repeated first point.
  Loop closed = loop;
  closed.push_back(loop.front());
  const std::size_t count = closed.size();
  std::vector<std::uint8_t> keep(count, 0);
  keep.front() = keep.back() = 1;
  std::vector<std::pair<std::size_t, std::size_t>> stack{{0, count - 1}};
  while (!stack.empty()) {
    const auto [first, last] = stack.back();
    stack.pop_back();
    if (last <= first + 1) continue;
    double farthest = -1;
    std::size_t farthest_index = first;
    for (std::size_t i = first + 1; i < last; ++i) {
      const double distance =
          point_segment_distance(closed[i], closed[first], closed[last]);
      if (distance > farthest) {
        farthest = distance;
        farthest_index = i;
      }
    }
    if (farthest > tolerance) {
      keep[farthest_index] = 1;
      stack.push_back({first, farthest_index});
      stack.push_back({farthest_index, last});
    }
  }
  Loop result;
  for (std::size_t i = 0; i + 1 < count; ++i)
    if (keep[i]) result.push_back(closed[i]);
  return result;
}

}  // namespace

std::vector<std::uint8_t> otsu_foreground_mask(
    std::span<const std::uint8_t> gray, int width, int height) {
  if (width <= 0 || height <= 0 ||
      gray.size() != static_cast<std::size_t>(width) *
                          static_cast<std::size_t>(height))
    return {};
  std::array<double, 256> histogram{};
  for (const std::uint8_t value : gray) ++histogram[value];
  const double total = static_cast<double>(gray.size());
  double total_sum = 0;
  for (int value = 0; value < 256; ++value)
    total_sum += value * histogram[value];
  double background_sum = 0;
  double background_weight = 0;
  double best_variance = -1;
  int threshold = 127;
  for (int value = 0; value < 256; ++value) {
    background_weight += histogram[value];
    if (background_weight <= 0) continue;
    const double foreground_weight = total - background_weight;
    if (foreground_weight <= 0) break;
    background_sum += value * histogram[value];
    const double background_mean = background_sum / background_weight;
    const double foreground_mean =
        (total_sum - background_sum) / foreground_weight;
    const double variance = background_weight * foreground_weight *
                            (background_mean - foreground_mean) *
                            (background_mean - foreground_mean);
    if (variance > best_variance) {
      best_variance = variance;
      threshold = value;
    }
  }
  int dark_border = 0;
  int light_border = 0;
  const auto sample = [&](int x, int y) {
    (gray[static_cast<std::size_t>(y) * width + x] <= threshold
         ? dark_border
         : light_border)++;
  };
  for (int x = 0; x < width; ++x) {
    sample(x, 0);
    sample(x, height - 1);
  }
  for (int y = 0; y < height; ++y) {
    sample(0, y);
    sample(width - 1, y);
  }
  // The background owns the image border; the object is the other polarity.
  const bool foreground_is_light = light_border <= dark_border;
  std::vector<std::uint8_t> mask(gray.size(), 0);
  for (std::size_t i = 0; i < gray.size(); ++i) {
    const bool light = gray[i] > threshold;
    mask[i] = (light == foreground_is_light) ? 1 : 0;
  }
  return mask;
}

namespace {

std::vector<std::vector<int>> foreground_components(
    std::span<const std::uint8_t> mask, int width, int height) {
  std::vector<std::vector<int>> components;
  if (width <= 0 || height <= 0 ||
      mask.size() != static_cast<std::size_t>(width) *
                          static_cast<std::size_t>(height))
    return components;
  std::vector<std::uint8_t> visited(mask.size(), 0);
  std::vector<int> stack;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const int start = key_of(x, y, width);
      if (!mask[start] || visited[start]) continue;
      std::vector<int> pixels;
      stack.clear();
      stack.push_back(start);
      visited[start] = 1;
      while (!stack.empty()) {
        const int current = stack.back();
        stack.pop_back();
        pixels.push_back(current);
        const int cx = current % width;
        const int cy = current / width;
        for (int dy = -1; dy <= 1; ++dy) {
          for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int nx = cx + dx;
            const int ny = cy + dy;
            if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
            const int next = key_of(nx, ny, width);
            if (!mask[next] || visited[next]) continue;
            visited[next] = 1;
            stack.push_back(next);
          }
        }
      }
      components.push_back(std::move(pixels));
    }
  }
  return components;
}

TraceContours trace_component_mask(const std::vector<std::uint8_t>& component,
                                   int width, int height,
                                   double simplify_tolerance_px,
                                   double min_hole_area_px) {
  TraceContours result;
  const auto in_component = [&](int x, int y) {
    return x >= 0 && y >= 0 && x < width && y < height &&
           component[static_cast<std::size_t>(y) * width + x] != 0;
  };
  const auto background = [&](int x, int y) { return !in_component(x, y); };

  // Clockwise boundary of every foreground pixel, as directed pixel corners.
  const int stride = width + 1;
  std::map<int, std::vector<int>> edges;
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      if (!in_component(x, y)) continue;
      if (background(x, y - 1))
        edges[key_of(x, y, stride)].push_back(key_of(x + 1, y, stride));
      if (background(x + 1, y))
        edges[key_of(x + 1, y, stride)].push_back(key_of(x + 1, y + 1, stride));
      if (background(x, y + 1))
        edges[key_of(x + 1, y + 1, stride)].push_back(key_of(x, y + 1, stride));
      if (background(x - 1, y))
        edges[key_of(x, y + 1, stride)].push_back(key_of(x, y, stride));
    }
  }

  std::vector<Loop> loops;
  while (!edges.empty()) {
    const int start = edges.begin()->first;
    Loop loop;
    int current = start;
    bool closed = false;
    for (;;) {
      auto it = edges.find(current);
      if (it == edges.end() || it->second.empty()) break;
      const int next = it->second.back();
      it->second.pop_back();
      if (it->second.empty()) edges.erase(it);
      loop.push_back(position_of(current, stride));
      current = next;
      if (current == start) {
        closed = true;
        break;
      }
    }
    if (closed && loop.size() >= 3) loops.push_back(std::move(loop));
  }
  if (loops.empty()) return result;

  // The largest loop is the outer contour; the rest are holes (or noise).
  std::size_t outer_index = 0;
  double outer_area = 0;
  for (std::size_t i = 0; i < loops.size(); ++i) {
    const double area = std::abs(signed_area(loops[i]));
    if (area > outer_area) {
      outer_area = area;
      outer_index = i;
    }
  }
  result.outer = simplify(loops[outer_index], simplify_tolerance_px);
  if (result.outer.size() < 3) return {};

  for (std::size_t i = 0; i < loops.size(); ++i) {
    if (i == outer_index) continue;
    if (std::abs(signed_area(loops[i])) < min_hole_area_px) continue;
    Loop hole = simplify(loops[i], simplify_tolerance_px);
    if (hole.size() >= 3) result.holes.push_back(std::move(hole));
  }
  return result;
}

}  // namespace

TraceContours trace_foreground_mask(std::span<const std::uint8_t> mask,
                                    int width, int height,
                                    double simplify_tolerance_px,
                                    double min_hole_area_px) {
  const auto components = foreground_components(mask, width, height);
  if (components.empty()) return {};
  const auto best = std::max_element(
      components.begin(), components.end(),
      [](const std::vector<int>& a, const std::vector<int>& b) {
        return a.size() < b.size();
      });
  if (best == components.end() || best->empty()) return {};
  std::vector<std::uint8_t> component(mask.size(), 0);
  for (const int pixel : *best) component[pixel] = 1;
  return trace_component_mask(component, width, height,
                              simplify_tolerance_px, min_hole_area_px);
}

std::vector<TraceContours> trace_mask_regions(
    std::span<const std::uint8_t> mask, int width, int height,
    double simplify_tolerance_px, double min_component_area_px,
    double min_hole_area_px, bool exclude_border_components) {
  auto components = foreground_components(mask, width, height);
  std::stable_sort(components.begin(), components.end(),
                   [](const std::vector<int>& a, const std::vector<int>& b) {
                     return a.size() > b.size();
                   });
  std::vector<TraceContours> regions;
  for (const auto& pixels : components) {
    if (static_cast<double>(pixels.size()) < min_component_area_px) continue;
    bool touches_border = false;
    for (const int pixel : pixels) {
      const int x = pixel % width;
      const int y = pixel / width;
      if (x == 0 || y == 0 || x == width - 1 || y == height - 1) {
        touches_border = true;
        break;
      }
    }
    if (exclude_border_components && touches_border) continue;
    std::vector<std::uint8_t> component(mask.size(), 0);
    for (const int pixel : pixels) component[pixel] = 1;
    TraceContours contours = trace_component_mask(
        component, width, height, simplify_tolerance_px, min_hole_area_px);
    if (contours.outer.size() >= 3) regions.push_back(std::move(contours));
  }
  return regions;
}

}  // namespace sketchcad
