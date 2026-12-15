#include "sketchcad/sketch_import.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <numbers>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <string_view>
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

struct Affine {
  double a = 1;
  double b = 0;
  double c = 0;
  double d = 1;
  double e = 0;
  double f = 0;

  Position apply(Position point) const {
    return {a * point.x + c * point.y + e, b * point.x + d * point.y + f};
  }
};

Affine compose(const Affine& outer, const Affine& inner) {
  return {outer.a * inner.a + outer.c * inner.b,
          outer.b * inner.a + outer.d * inner.b,
          outer.a * inner.c + outer.c * inner.d,
          outer.b * inner.c + outer.d * inner.d,
          outer.a * inner.e + outer.c * inner.f + outer.e,
          outer.b * inner.e + outer.d * inner.f + outer.f};
}

std::vector<double> transform_numbers(std::string text) {
  std::replace(text.begin(), text.end(), ',', ' ');
  std::istringstream input(text);
  std::vector<double> numbers;
  double value = 0;
  while (input >> value)
    if (std::isfinite(value)) numbers.push_back(value);
  return numbers;
}

std::optional<Affine> parse_transform(std::string_view text) {
  Affine result;
  const std::string source(text);
  const std::regex function(R"(([A-Za-z]+)\s*\(([^)]*)\))");
  for (std::sregex_iterator it(source.begin(), source.end(), function), end;
       it != end; ++it) {
    const std::string name = (*it)[1].str();
    const auto values = transform_numbers((*it)[2].str());
    Affine operation;
    if (name == "translate" && (values.size() == 1 || values.size() == 2)) {
      operation.e = values[0];
      operation.f = values.size() == 2 ? values[1] : 0;
    } else if (name == "scale" && (values.size() == 1 || values.size() == 2)) {
      operation.a = values[0];
      operation.d = values.size() == 2 ? values[1] : values[0];
    } else if (name == "rotate" && (values.size() == 1 || values.size() == 3)) {
      const double angle = values[0] * std::numbers::pi / 180.0;
      const double cx = values.size() == 3 ? values[1] : 0;
      const double cy = values.size() == 3 ? values[2] : 0;
      const double cosine = std::cos(angle);
      const double sine = std::sin(angle);
      operation = {cosine, sine, -sine, cosine,
                   cx - cosine * cx + sine * cy,
                   cy - sine * cx - cosine * cy};
    } else if (name == "matrix" && values.size() == 6) {
      operation = {values[0], values[1], values[2],
                   values[3], values[4], values[5]};
    } else if (name == "skewX" && values.size() == 1) {
      operation.c = std::tan(values[0] * std::numbers::pi / 180.0);
    } else if (name == "skewY" && values.size() == 1) {
      operation.b = std::tan(values[0] * std::numbers::pi / 180.0);
    } else {
      return std::nullopt;
    }
    result = compose(result, operation);
  }
  return result;
}

std::string declared_fill(const std::string& attributes) {
  std::string value;
  const std::string style = attribute(attributes, "style");
  std::size_t start = 0;
  while (start <= style.size()) {
    const std::size_t end = style.find(';', start);
    const std::string part =
        trim(style.substr(start, end == std::string::npos ? std::string::npos
                                                         : end - start));
    const std::size_t colon = part.find(':');
    if (colon != std::string::npos &&
        trim(part.substr(0, colon)) == "fill") {
      value = trim(part.substr(colon + 1));
      break;
    }
    if (end == std::string::npos) break;
    start = end + 1;
  }
  if (value.empty()) value = trim(attribute(attributes, "fill"));
  std::transform(value.begin(), value.end(), value.begin(),
                 [](unsigned char c) { return std::tolower(c); });
  return value;
}

struct SvgTag {
  std::string name;
  std::string attributes;
  bool closing = false;
  bool self_closing = false;
};

std::vector<SvgTag> scan_svg_tags(std::string_view text) {
  std::vector<SvgTag> tags;
  std::size_t cursor = 0;
  while (cursor < text.size()) {
    const std::size_t open = text.find('<', cursor);
    if (open == std::string_view::npos) break;
    if (text.substr(open, 4) == "<!--") {
      const std::size_t end = text.find("-->", open + 4);
      if (end == std::string_view::npos) break;
      cursor = end + 3;
      continue;
    }
    if (text.substr(open, 9) == "<![CDATA[") {
      const std::size_t end = text.find("]]>", open + 9);
      if (end == std::string_view::npos) break;
      cursor = end + 3;
      continue;
    }
    if (open + 1 < text.size() && (text[open + 1] == '?' ||
                                   text[open + 1] == '!')) {
      const std::size_t end = text.find('>', open + 2);
      if (end == std::string_view::npos) break;
      cursor = end + 1;
      continue;
    }
    bool single = false, quote = false;
    std::size_t close = open + 1;
    for (; close < text.size(); ++close) {
      const char c = text[close];
      if (c == '\'' && !quote) single = !single;
      else if (c == '"' && !single) quote = !quote;
      else if (c == '>' && !single && !quote) break;
    }
    if (close >= text.size()) break;
    std::string raw = trim(std::string(text.substr(open + 1, close - open - 1)));
    cursor = close + 1;
    if (raw.empty()) continue;
    SvgTag tag;
    if (raw.front() == '/') {
      tag.closing = true;
      raw = trim(raw.substr(1));
    }
    if (!raw.empty() && raw.back() == '/' && !tag.closing) {
      tag.self_closing = true;
      raw = trim(raw.substr(0, raw.size() - 1));
    }
    const std::size_t space = raw.find_first_of(" \t\r\n");
    tag.name = raw.substr(0, space);
    if (space != std::string::npos) tag.attributes = trim(raw.substr(space + 1));
    const std::size_t colon = tag.name.find(':');
    if (colon != std::string::npos) tag.name = tag.name.substr(colon + 1);
    if (!tag.name.empty()) tags.push_back(std::move(tag));
  }
  return tags;
}

struct SvgBuilder {
  Sketch sketch;
  ImportOptions options;
  Affine transform;

  Position map_point(Position point) const {
    const Position mapped = transform.apply(point);
    return {mapped.x * options.scale,
            mapped.y * options.scale * (options.flip_y ? -1 : 1)};
  }

  std::optional<EntityId> point(double x, double y) {
    return sketch.create_point(map_point({x, y}));
  }

  bool add_polyline(std::vector<Position> points, bool closed) {
    if (points.size() < 2) return true;
    for (auto& point : points) point = map_point(point);
    return sketch.create_polyline(points, closed).has_value();
  }
};

bool similar_scale(const Affine& transform, double& scale) {
  const double first = std::hypot(transform.a, transform.b);
  const double second = std::hypot(transform.c, transform.d);
  if (!(first > 1e-12) || !(second > 1e-12)) return false;
  if (std::abs(first - second) > 1e-6 * std::max(first, second)) return false;
  const double dot = transform.a * transform.c + transform.b * transform.d;
  if (std::abs(dot) > 1e-6 * first * second) return false;
  scale = (first + second) / 2.0;
  return true;
}

bool svg_path(SvgBuilder& builder, const std::string& data) {
  Position start{}, cursor{};
  bool active = false;
  EntityId start_id = 0;
  EntityId current_id = 0;
  int segments = 0;
  char command = 'M';
  std::size_t index = 0;
  constexpr int kCurveSamples = 16;
  constexpr double kPointEpsilon = 1e-7;
  constexpr double kCurveSpacing = 2e-6;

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
  const auto same = [](Position a, Position b, double epsilon) {
    return std::hypot(a.x - b.x, a.y - b.y) <= epsilon;
  };
  const auto create_mapped = [&](Position local) -> std::optional<EntityId> {
    return builder.sketch.create_point(builder.map_point(local));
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
        if (!builder.sketch.create_line(current_id, start_id)) return false;
    }
    active = false;
    start_id = 0;
    current_id = 0;
    segments = 0;
    return true;
  };
  const auto begin = [&](Position local) -> bool {
    if (!finish(false)) return false;
    start = local;
    cursor = local;
    active = true;
    start_id = 0;
    current_id = 0;
    segments = 0;
    return true;
  };
  const auto ensure_active = [&]() -> bool {
    if (active) return true;
    return begin(cursor);
  };
  const auto add_line = [&](Position target) -> bool {
    if (!ensure_active() || !ensure_start()) return false;
    if (same(cursor, target, kPointEpsilon)) {
      cursor = target;
      return true;
    }
    EntityId target_id = 0;
    if (start_id != 0 && same(target, start, kPointEpsilon)) {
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
    if (!builder.sketch.create_line(current_id, target_id)) return false;
    current_id = target_id;
    cursor = target;
    ++segments;
    return true;
  };
  const auto add_curve = [&](const std::vector<Position>& samples) -> bool {
    if (!ensure_active() || !ensure_start()) return false;
    if (samples.empty()) return true;
    std::vector<EntityId> ids;
    ids.push_back(current_id);
    Position last = cursor;
    for (std::size_t sample = 0; sample < samples.size(); ++sample) {
      const Position position = samples[sample];
      const bool last_sample = sample + 1 == samples.size();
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
    if (ids.size() < 2) return true;
    if (!builder.sketch.create_spline_from_points(ids, false)) return false;
    current_id = ids.back();
    cursor = samples.back();
    ++segments;
    return true;
  };

  while (index < data.size()) {
    skip();
    if (index >= data.size()) break;
    if (std::isalpha(static_cast<unsigned char>(data[index]))) {
      command = data[index++];
      if (command == 'Z' || command == 'z') {
        if (!finish(true)) return false;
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
        if (!begin({a, b})) return false;
        command = command == 'm' ? 'l' : 'L';
        break;
      case 'L':
      case 'l':
        if (!read(a) || !read(b)) return false;
        if (command == 'l') {
          a += cursor.x;
          b += cursor.y;
        }
        if (!add_line({a, b})) return false;
        break;
      case 'H':
      case 'h':
        if (!read(a)) return false;
        if (command == 'h') a += cursor.x;
        if (!add_line({a, cursor.y})) return false;
        break;
      case 'V':
      case 'v':
        if (!read(a)) return false;
        if (command == 'v') a += cursor.y;
        if (!add_line({cursor.x, a})) return false;
        break;
      case 'Q':
      case 'q': {
        if (!read(a) || !read(b) || !read(c) || !read(d)) return false;
        const Position control{command == 'q' ? cursor.x + a : a,
                               command == 'q' ? cursor.y + b : b};
        const Position end{command == 'q' ? cursor.x + c : c,
                           command == 'q' ? cursor.y + d : d};
        std::vector<Position> samples;
        samples.reserve(kCurveSamples);
        for (int step = 1; step <= kCurveSamples; ++step) {
          const double t = step / static_cast<double>(kCurveSamples);
          const double u = 1 - t;
          samples.push_back(
              {u * u * cursor.x + 2 * u * t * control.x + t * t * end.x,
               u * u * cursor.y + 2 * u * t * control.y + t * t * end.y});
        }
        if (!add_curve(samples)) return false;
        cursor = end;
        break;
      }
      case 'C':
      case 'c': {
        if (!read(a) || !read(b) || !read(c) || !read(d) || !read(e) ||
            !read(f))
          return false;
        const Position first{command == 'c' ? cursor.x + a : a,
                             command == 'c' ? cursor.y + b : b};
        const Position second{command == 'c' ? cursor.x + c : c,
                              command == 'c' ? cursor.y + d : d};
        const Position end{command == 'c' ? cursor.x + e : e,
                           command == 'c' ? cursor.y + f : f};
        std::vector<Position> samples;
        samples.reserve(kCurveSamples);
        for (int step = 1; step <= kCurveSamples; ++step) {
          const double t = step / static_cast<double>(kCurveSamples);
          const double u = 1 - t;
          samples.push_back(
              {u * u * u * cursor.x + 3 * u * u * t * first.x +
                   3 * u * t * t * second.x + t * t * t * end.x,
               u * u * u * cursor.y + 3 * u * u * t * first.y +
                   3 * u * t * t * second.y + t * t * t * end.y});
        }
        if (!add_curve(samples)) return false;
        cursor = end;
        break;
      }
      default: return false;
    }
  }
  return finish(false);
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


bool svg_circle_shape(SvgBuilder& builder, const std::string& attributes) {
  const auto x = number(attribute(attributes, "cx"));
  const auto y = number(attribute(attributes, "cy"));
  const auto radius = number(attribute(attributes, "r"));
  if (!x || !y || !radius || !finite_positive(*radius)) return false;
  double scale = 0;
  if (similar_scale(builder.transform, scale)) {
    const auto center = builder.point(*x, *y);
    if (!center) return false;
    return builder.sketch
        .create_circle(*center, *radius * scale * builder.options.scale)
        .has_value();
  }
  std::vector<Position> points;
  points.reserve(96);
  for (int index = 0; index < 96; ++index) {
    const double angle = 2.0 * std::numbers::pi * index / 96.0;
    points.push_back({*x + *radius * std::cos(angle),
                      *y + *radius * std::sin(angle)});
  }
  return builder.add_polyline(std::move(points), true);
}

bool svg_rect_shape(SvgBuilder& builder, const std::string& attributes) {
  const auto x = number(attribute(attributes, "x"));
  const auto y = number(attribute(attributes, "y"));
  const auto width = number(attribute(attributes, "width"));
  const auto height = number(attribute(attributes, "height"));
  if (!x || !y || !width || !height || !finite_positive(*width) ||
      !finite_positive(*height))
    return false;
  return builder.add_polyline({{*x, *y},
                               {*x + *width, *y},
                               {*x + *width, *y + *height},
                               {*x, *y + *height}},
                              true);
}

struct SvgContext {
  Affine transform;
  std::string fill = "#000000";
  bool hidden = false;
};

RegionImportResult svg_regions_import(std::string_view text,
                                      const ImportOptions& options) {
  if (!finite_positive(options.scale)) return std::string("invalid scale");
  const auto tags = scan_svg_tags(text);
  if (tags.empty()) return std::string("SVG has no tags");
  std::vector<SvgContext> stack{SvgContext{}};
  std::map<std::string, Sketch> regions;
  std::vector<std::string> order;
  bool any = false;
  for (const SvgTag& tag : tags) {
    if (tag.name == "g" || tag.name == "svg") {
      if (tag.closing) {
        if (stack.size() > 1) stack.pop_back();
        continue;
      }
      if (tag.self_closing) continue;
      const SvgContext parent = stack.back();
      Affine element;
      if (!tag.attributes.empty()) {
        const std::string transform = attribute(tag.attributes, "transform");
        if (!transform.empty()) {
          const auto parsed = parse_transform(transform);
          if (!parsed) return std::string("invalid SVG transform");
          element = *parsed;
        }
      }
      SvgContext child;
      child.transform = compose(parent.transform, element);
      child.hidden = parent.hidden;
      const std::string declared = declared_fill(tag.attributes);
      child.fill = !declared.empty() && declared != "inherit"
                       ? declared
                       : parent.fill;
      stack.push_back(std::move(child));
      continue;
    }
    if (tag.name == "defs" || tag.name == "clipPath" ||
        tag.name == "mask" || tag.name == "symbol") {
      if (tag.closing) {
        if (stack.size() > 1) stack.pop_back();
      } else if (!tag.self_closing) {
        SvgContext child = stack.back();
        child.hidden = true;
        stack.push_back(std::move(child));
      }
      continue;
    }
    if (tag.closing || (tag.name != "path" && tag.name != "circle" &&
                        tag.name != "rect"))
      continue;
    const SvgContext& context = stack.back();
    if (context.hidden) continue;
    std::string fill = context.fill;
    const std::string declared = declared_fill(tag.attributes);
    if (!declared.empty() && declared != "inherit") fill = declared;
    if (fill.empty() || fill == "none") continue;
    Affine element;
    if (!tag.attributes.empty()) {
      const std::string transform = attribute(tag.attributes, "transform");
      if (!transform.empty()) {
        const auto parsed = parse_transform(transform);
        if (!parsed) return std::string("invalid SVG transform");
        element = *parsed;
      }
    }
    SvgBuilder builder;
    builder.options = options;
    builder.transform = compose(context.transform, element);
    bool built = false;
    if (tag.name == "path") {
      const std::string data = attribute(tag.attributes, "d");
      if (data.empty()) continue;
      if (!svg_path(builder, data)) return std::string("invalid SVG path");
      built = true;
    } else if (tag.name == "circle") {
      if (!svg_circle_shape(builder, tag.attributes))
        return std::string("invalid SVG circle");
      built = true;
    } else {
      if (!svg_rect_shape(builder, tag.attributes))
        return std::string("invalid SVG rect");
      built = true;
    }
    if (!built || builder.sketch.entities().empty()) continue;
    auto [found, inserted] = regions.try_emplace(fill, Sketch{});
    if (inserted) order.push_back(fill);
    if (!append_sketch(found->second, builder.sketch))
      return std::string("cannot combine SVG regions");
    any = true;
  }
  if (!any || order.empty()) return std::string("SVG has no filled shapes");
  std::vector<ImportedRegion> result;
  result.reserve(order.size());
  for (const std::string& color : order) {
    auto found = regions.find(color);
    if (found == regions.end()) continue;
    result.push_back({color, std::move(found->second)});
  }
  return result;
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

RegionImportResult import_svg_regions(std::string_view text,
                                      const ImportOptions& options) {
  return svg_regions_import(text, options);
}

}  // namespace sketchcad
