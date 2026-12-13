#include "sketchcad/sketch_import.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <numbers>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

namespace sketchcad {
namespace {

std::string trim(std::string value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string::npos) return {};
  const auto last = value.find_last_not_of(" \t\r\n");
  return value.substr(first, last - first + 1);
}

bool finite_positive(double value) {
  return std::isfinite(value) && value > 0;
}

std::optional<double> number(std::string_view value) {
  std::string text(value);
  char* end = nullptr;
  const double parsed = std::strtod(text.c_str(), &end);
  if (end == text.c_str() || !std::isfinite(parsed)) return std::nullopt;
  while (end && *end && std::isspace(static_cast<unsigned char>(*end))) ++end;
  if (end && *end) return std::nullopt;
  return parsed;
}

struct ImportBuilder {
  Sketch sketch;
  ImportOptions options;

  std::optional<EntityId> point(double x, double y) {
    return sketch.create_point({x * options.scale,
                                y * options.scale * (options.flip_y ? -1 : 1)});
  }

  std::optional<EntityId> circle(double x, double y, double radius) {
    if (!finite_positive(radius)) return std::nullopt;
    const auto center = point(x, y);
    if (!center) return std::nullopt;
    return sketch.create_circle(*center, radius * options.scale);
  }
};

ImportResult dxf_import(std::string_view text, const ImportOptions& options) {
  if (!finite_positive(options.scale)) return std::string("invalid scale");
  std::istringstream input{std::string(text)};
  std::vector<std::pair<int, std::string>> pairs;
  std::string code_line;
  while (std::getline(input, code_line)) {
    std::string value_line;
    if (!std::getline(input, value_line)) break;
    char* end = nullptr;
    const long code = std::strtol(trim(code_line).c_str(), &end, 10);
    if (end == trim(code_line).c_str()) continue;
    pairs.emplace_back(static_cast<int>(code), trim(value_line));
  }
  auto entities = std::find_if(
      pairs.begin(), pairs.end(),
      [](const auto& pair) { return pair.first == 2 && pair.second == "ENTITIES"; });
  if (entities == pairs.end()) return std::string("DXF has no ENTITIES section");
  ImportBuilder builder;
  builder.options = options;
  bool any = false;
  std::size_t index = static_cast<std::size_t>(entities - pairs.begin()) + 1;
  while (index < pairs.size()) {
    if (pairs[index].first != 0) {
      ++index;
      continue;
    }
    const std::string type = pairs[index].second;
    if (type == "ENDSEC") break;
    ++index;
    std::map<int, std::vector<std::string>> fields;
    while (index < pairs.size() && pairs[index].first != 0) {
      fields[pairs[index].first].push_back(pairs[index].second);
      ++index;
    }
    const auto first = [&](int code) -> std::optional<double> {
      const auto found = fields.find(code);
      if (found == fields.end() || found->second.empty()) return std::nullopt;
      return number(found->second.front());
    };
    if (type == "LINE") {
      const auto x1 = first(10), y1 = first(20), x2 = first(11), y2 = first(21);
      if (!x1 || !y1 || !x2 || !y2) return std::string("invalid DXF LINE");
      const auto a = builder.point(*x1, *y1);
      const auto b = builder.point(*x2, *y2);
      if (!a || !b || !builder.sketch.create_line(*a, *b))
        return std::string("invalid DXF LINE");
      any = true;
    } else if (type == "CIRCLE") {
      const auto x = first(10), y = first(20), radius = first(40);
      if (!x || !y || !radius || !builder.circle(*x, *y, *radius))
        return std::string("invalid DXF CIRCLE");
      any = true;
    } else if (type == "ARC") {
      const auto x = first(10), y = first(20), radius = first(40);
      const auto start = first(50), end = first(51);
      if (!x || !y || !radius || !start || !end || !finite_positive(*radius))
        return std::string("invalid DXF ARC");
      const auto center = builder.point(*x, *y);
      if (!center) return std::string("invalid DXF ARC");
      double sweep = std::fmod(*end - *start + 360.0, 360.0);
      if (sweep <= 0) sweep += 360.0;
      double start_rad = *start * std::numbers::pi / 180.0;
      double sweep_rad = sweep * std::numbers::pi / 180.0;
      if (options.flip_y) {
        start_rad = -start_rad;
        sweep_rad = -sweep_rad;
      }
      if (!builder.sketch.create_arc(*center, *radius * options.scale,
                                     start_rad, sweep_rad))
        return std::string("invalid DXF ARC");
      any = true;
    } else if (type == "LWPOLYLINE") {
      const auto count = first(90);
      if (!count || *count < 2 || *count > 10000)
        return std::string("invalid DXF LWPOLYLINE");
      bool closed = false;
      if (const auto flag = first(70)) closed = (static_cast<int>(*flag) & 1) != 0;
      std::vector<Position> points;
      for (const auto& value : fields[10]) {
        points.push_back({});
        const auto parsed = number(value);
        if (!parsed) return std::string("invalid DXF LWPOLYLINE");
        points.back().x = *parsed;
      }
      std::size_t row = 0;
      for (const auto& value : fields[20]) {
        const auto parsed = number(value);
        if (!parsed || row >= points.size())
          return std::string("invalid DXF LWPOLYLINE");
        points[row].y = *parsed;
        ++row;
      }
      if (points.size() < 2) return std::string("invalid DXF LWPOLYLINE");
      for (auto& point : points) {
        point.x *= options.scale;
        point.y *= options.scale * (options.flip_y ? -1 : 1);
      }
      if (!builder.sketch.create_polyline(points, closed))
        return std::string("invalid DXF LWPOLYLINE");
      any = true;
    }
  }
  if (!any) return std::string("DXF has no supported entities");
  return std::move(builder.sketch);
}

std::string attribute(const std::string& tag, const std::string& name) {
  const std::regex pattern(name + R"(\s*=\s*["']([^"']*)["'])");
  std::smatch match;
  if (!std::regex_search(tag, match, pattern)) return {};
  return match[1].str();
}

struct SvgBuilder {
  Sketch sketch;
  ImportOptions options;

  std::optional<EntityId> point(double x, double y) {
    return sketch.create_point({x * options.scale,
                                y * options.scale * (options.flip_y ? -1 : 1)});
  }

  bool add_polyline(std::vector<Position> points, bool closed) {
    if (points.size() < 2) return true;
    for (auto& point : points) {
      point.x *= options.scale;
      point.y *= options.scale * (options.flip_y ? -1 : 1);
    }
    return sketch.create_polyline(points, closed).has_value();
  }
};

bool svg_path(SvgBuilder& builder, const std::string& data) {
  std::vector<Position> current;
  Position start{}, cursor{};
  char command = 'M';
  std::size_t index = 0;
  const auto skip = [&] {
    while (index < data.size() &&
           (std::isspace(static_cast<unsigned char>(data[index])) ||
            data[index] == ','))
      ++index;
  };
  const auto read = [&](double& value) {
    skip();
    if (index >= data.size()) return false;
    char* end = nullptr;
    value = std::strtod(data.c_str() + index, &end);
    if (end == data.c_str() + index || !std::isfinite(value)) return false;
    index = static_cast<std::size_t>(end - data.c_str());
    return true;
  };
  const auto flush = [&](bool closed) {
    if (current.size() >= 2 && !builder.add_polyline(current, closed)) return false;
    current.clear();
    return true;
  };
  while (index < data.size()) {
    skip();
    if (index >= data.size()) break;
    if (std::isalpha(static_cast<unsigned char>(data[index]))) {
      command = data[index++];
      if (command == 'Z' || command == 'z') {
        if (!flush(true)) return false;
        cursor = start;
        continue;
      }
    }
    double a = 0, b = 0, c = 0, d = 0, e = 0, f = 0;
    switch (command) {
      case 'M':
      case 'm':
        if (!read(a) || !read(b)) return false;
        if (command == 'm') {
          a += cursor.x;
          b += cursor.y;
        }
        if (!flush(false)) return false;
        cursor = {a, b};
        start = cursor;
        current.push_back(cursor);
        command = command == 'm' ? 'l' : 'L';
        break;
      case 'L':
      case 'l':
        if (!read(a) || !read(b)) return false;
        if (command == 'l') {
          a += cursor.x;
          b += cursor.y;
        }
        cursor = {a, b};
        current.push_back(cursor);
        break;
      case 'H':
      case 'h':
        if (!read(a)) return false;
        cursor.x = command == 'h' ? cursor.x + a : a;
        current.push_back(cursor);
        break;
      case 'V':
      case 'v':
        if (!read(a)) return false;
        cursor.y = command == 'v' ? cursor.y + a : a;
        current.push_back(cursor);
        break;
      case 'Q':
      case 'q':
        if (!read(a) || !read(b) || !read(c) || !read(d)) return false;
        if (command == 'q') {
          a += cursor.x; b += cursor.y; c += cursor.x; d += cursor.y;
        }
        for (int step = 1; step <= 8; ++step) {
          const double t = step / 8.0;
          const double u = 1 - t;
          current.push_back({u * u * cursor.x + 2 * u * t * a + t * t * c,
                             u * u * cursor.y + 2 * u * t * b + t * t * d});
        }
        cursor = {c, d};
        break;
      case 'C':
      case 'c':
        if (!read(a) || !read(b) || !read(c) || !read(d) || !read(e) ||
            !read(f))
          return false;
        if (command == 'c') {
          a += cursor.x; b += cursor.y; c += cursor.x; d += cursor.y;
          e += cursor.x; f += cursor.y;
        }
        for (int step = 1; step <= 8; ++step) {
          const double t = step / 8.0;
          const double u = 1 - t;
          current.push_back({u * u * u * cursor.x + 3 * u * u * t * a +
                                 3 * u * t * t * c + t * t * t * e,
                             u * u * u * cursor.y + 3 * u * u * t * b +
                                 3 * u * t * t * d + t * t * t * f});
        }
        cursor = {e, f};
        break;
      default: return false;
    }
  }
  return flush(false);
}

ImportResult svg_import(std::string_view text, const ImportOptions& options) {
  if (!finite_positive(options.scale)) return std::string("invalid scale");
  SvgBuilder builder;
  builder.options = options;
  const std::string body(text);
  bool any = false;
  const std::regex path_tag(R"(<path\b([^>]*)>)");
  for (std::sregex_iterator it(body.begin(), body.end(), path_tag), end;
       it != end; ++it) {
    const std::string data = attribute((*it)[1].str(), "d");
    if (data.empty()) continue;
    if (!svg_path(builder, data)) return std::string("invalid SVG path");
    any = true;
  }
  const std::regex circle_tag(R"(<circle\b([^>]*)>)");
  for (std::sregex_iterator it(body.begin(), body.end(), circle_tag), end;
       it != end; ++it) {
    const std::string tag = (*it)[1].str();
    const auto x = number(attribute(tag, "cx"));
    const auto y = number(attribute(tag, "cy"));
    const auto radius = number(attribute(tag, "r"));
    if (!x || !y || !radius || !finite_positive(*radius))
      return std::string("invalid SVG circle");
    const auto center = builder.point(*x, *y);
    if (!center ||
        !builder.sketch.create_circle(*center, *radius * options.scale))
      return std::string("invalid SVG circle");
    any = true;
  }
  const std::regex rect_tag(R"(<rect\b([^>]*)>)");
  for (std::sregex_iterator it(body.begin(), body.end(), rect_tag), end;
       it != end; ++it) {
    const std::string tag = (*it)[1].str();
    const auto x = number(attribute(tag, "x"));
    const auto y = number(attribute(tag, "y"));
    const auto width = number(attribute(tag, "width"));
    const auto height = number(attribute(tag, "height"));
    if (!x || !y || !width || !height || !finite_positive(*width) ||
        !finite_positive(*height))
      return std::string("invalid SVG rect");
    if (!builder.add_polyline({{*x, *y}, {*x + *width, *y},
                               {*x + *width, *y + *height}, {*x, *y + *height}},
                              true))
      return std::string("invalid SVG rect");
    any = true;
  }
  if (!any) return std::string("SVG has no supported shapes");
  return std::move(builder.sketch);
}

}  // namespace

bool append_sketch(Sketch& target, const Sketch& source) {
  Sketch candidate = target;
  std::map<EntityId, EntityId> points;
  for (const auto& [id, entity] : source.entities()) {
    const auto* point = std::get_if<SketchPoint>(&entity);
    if (!point) continue;
    const auto next = candidate.create_point(point->position, point->construction);
    if (!next) return false;
    points[id] = *next;
  }
  for (const auto& [id, entity] : source.entities()) {
    (void)id;
    if (const auto* line = std::get_if<SketchLine>(&entity)) {
      const auto start = points.find(line->start);
      const auto end = points.find(line->end);
      if (start == points.end() || end == points.end() ||
          !candidate.create_line(start->second, end->second, line->construction))
        return false;
    } else if (const auto* circle = std::get_if<SketchCircle>(&entity)) {
      const auto center = points.find(circle->center);
      if (center == points.end() ||
          !candidate.create_circle(center->second, circle->radius,
                                   circle->construction))
        return false;
    } else if (const auto* arc = std::get_if<SketchArc>(&entity)) {
      const auto center = points.find(arc->center);
      if (center == points.end() ||
          !candidate.create_arc(center->second, arc->radius, arc->start_angle,
                                arc->sweep_angle, arc->construction))
        return false;
    } else if (const auto* spline = std::get_if<SketchSpline>(&entity)) {
      std::vector<EntityId> mapped;
      for (const EntityId point : spline->points) {
        const auto found = points.find(point);
        if (found == points.end()) return false;
        mapped.push_back(found->second);
      }
      if (!candidate.create_spline_from_points(mapped, spline->closed,
                                               spline->construction))
        return false;
    }
  }
  target = std::move(candidate);
  return true;
}

ImportResult import_dxf(std::string_view text, const ImportOptions& options) {
  return dxf_import(text, options);
}

ImportResult import_svg(std::string_view text, const ImportOptions& options) {
  return svg_import(text, options);
}

}  // namespace sketchcad
