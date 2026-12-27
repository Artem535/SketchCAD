#include "sketchcad/house_declarative.h"

#include "sketchcad/house_materials.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "sketchcad/house_plan.h"
#include "sketchcad/sketch.h"

namespace sketchcad {
namespace {

std::string parameter_text(double value) {
  std::ostringstream out;
  out << std::setprecision(15) << value;
  return out.str();
}

std::vector<Position> clip_polygon_x(const std::vector<Position>& polygon,
                                     double lo, double hi) {
  if (polygon.empty()) return {};
  const auto clip = [](const std::vector<Position>& input, double bound,
                       bool keep_greater) {
    std::vector<Position> output;
    for (std::size_t index = 0; index < input.size(); ++index) {
      const Position& a = input[index];
      const Position& b = input[(index + 1) % input.size()];
      const bool a_in =
          keep_greater ? a.x >= bound - 1e-9 : a.x <= bound + 1e-9;
      const bool b_in =
          keep_greater ? b.x >= bound - 1e-9 : b.x <= bound + 1e-9;
      if (a_in && b_in) {
        output.push_back(b);
      } else if (a_in && !b_in) {
        const double t = (bound - a.x) / (b.x - a.x);
        output.push_back(Position{bound, a.y + t * (b.y - a.y)});
      } else if (!a_in && b_in) {
        const double t = (bound - a.x) / (b.x - a.x);
        output.push_back(Position{bound, a.y + t * (b.y - a.y)});
        output.push_back(b);
      }
    }
    return output;
  };
  std::vector<Position> result = clip(polygon, lo, true);
  result = clip(result, hi, false);
  return result;
}

struct WindowSpec {
  std::string side;
  int wall = -1;
  double offset = 0.0;
  double width = 0.0;
  double height = 0.0;
  double sill = 0.0;
  int columns = 2;
  int rows = 2;
  int layers = 2;
  double frame = 50.0;
  bool curtain = false;
  bool arched = false;
};

struct ChimneySpec {
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double depth = 0.0;
  double height = 0.0;
  double cap_width = 0.0;
  double cap_height = 0.0;
};

struct DormerSpec {
  double offset = 0.0;
  double width = 0.0;
  double depth = 0.0;
  double rise = 0.0;
  double sill = 0.0;
};

struct CarportSpec {
  std::string side;
  double width = 0.0;
  double depth = 0.0;
  double center_y = 0.0;
  int columns = 0;
  bool separate = false;
  double rise = 700.0;
  double overhang = 350.0;
  double thickness = 140.0;
};

struct RoofSegmentSpec {
  std::string kind;
  std::string ridge = "y";
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double depth = 0.0;
  double rise = 0.0;
  double overhang = 0.0;
  double thickness = 180.0;
  std::string high;
  std::vector<std::string> gable_walls;
  std::vector<std::string> gable_wall_sides;
};

struct DoorSpec {
  std::string side;
  int wall = -1;
  double offset = 0.0;
  double width = 0.0;
  double height = 0.0;
  double sill = 0.0;
  bool arched = false;
};

struct PorchSpec {
  std::string side;
  int wall = -1;
  double offset = 0.0;
  double width = 0.0;
  double depth = 0.0;
  double top = 0.0;
  double thickness = 0.0;
  double column_height = 0.0;
  int steps = 0;
  bool railing = false;
  std::string roof = "gable";
  double roof_rise = 0.0;
  double roof_overhang = -1.0;
  std::string steps_side = "center";
  double steps_width = 0.0;
  int columns = 0;
  bool terrace = false;
  bool canopy = false;
  bool brackets = false;
};

struct PavingSpec {
  double margin = 0.0;
  double thickness = 0.0;
};

constexpr double kPorchColumnSize = 220.0;
constexpr double kPorchInset = 100.0;
constexpr double kPorchCanopyOverhang = 180.0;
constexpr double kPorchCanopyThickness = 100.0;
constexpr double kPorchStepRun = 300.0;
constexpr double kPorchRailingHeight = 1000.0;
constexpr double kPorchRailingThickness = 100.0;
constexpr double kPorchRailingPost = 100.0;
constexpr double kPorchRailingRail = 120.0;
constexpr double kRoofTrimDrop = 100.0;
constexpr double kRoofTrimBoard = 60.0;
constexpr double kRoofTrimProtrusion = 20.0;
constexpr double kRoofTrimSoffit = 30.0;
constexpr double kPorchTrimDrop = 80.0;
constexpr double kPorchTrimBoard = 50.0;
constexpr double kPorchTrimProtrusion = 15.0;
constexpr double kPorchTrimSoffit = 30.0;
constexpr double kCarportTrimDrop = 80.0;
constexpr double kCarportTrimBoard = 50.0;
constexpr double kCarportTrimProtrusion = 15.0;
constexpr double kCarportTrimSoffit = 30.0;
constexpr double kCarportColumnInset = 100.0;
constexpr double kCarportColumnSize = 160.0;
constexpr double kCarportColumnBase = 320.0;
constexpr double kCarportColumnBaseHeight = 450.0;
constexpr double kCarportFloorThickness = 80.0;
constexpr double kCombinedRoofTrimDrop = 60.0;

bool valid_side(const std::string& side) {
  return side == "front" || side == "right" || side == "back" ||
         side == "left";
}

bool parse_number(const std::string& token, double& value) {
  std::istringstream stream(token);
  if (!(stream >> value)) return false;
  char rest = 0;
  if (stream >> rest) return false;
  return std::isfinite(value);
}

bool parse_int(const std::string& token, int& value) {
  std::istringstream stream(token);
  if (!(stream >> value)) return false;
  char rest = 0;
  if (stream >> rest) return false;
  return true;
}

std::vector<std::string> split_words(const std::string& line) {
  std::istringstream stream(line);
  std::vector<std::string> words;
  std::string word;
  while (stream >> word) words.push_back(word);
  return words;
}

std::string error_at(int line, const char* message) {
  return "house declaration line " + std::to_string(line) + ": " + message;
}

double coordinate(const PlanWall& wall, bool x, int which) {
  return x ? (which == 0 ? wall.start.x : wall.end.x)
           : (which == 0 ? wall.start.y : wall.end.y);
}

bool same_segment(const PlanWall& wall, double x0, double y0, double x1,
                  double y1) {
  const auto close = [](double a, double b) { return std::abs(a - b) < 1e-6; };
  const bool forward = close(wall.start.x, x0) && close(wall.start.y, y0) &&
                       close(wall.end.x, x1) && close(wall.end.y, y1);
  const bool reverse = close(wall.start.x, x1) && close(wall.start.y, y1) &&
                       close(wall.end.x, x0) && close(wall.end.y, y0);
  return forward || reverse;
}

int wall_index_for_side(const HouseWalls& walls, const std::string& side,
                        double width, double depth) {
  double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
  if (side == "front") {
    x0 = 0; y0 = 0; x1 = width; y1 = 0;
  } else if (side == "right") {
    x0 = width; y0 = 0; x1 = width; y1 = depth;
  } else if (side == "back") {
    x0 = width; y0 = depth; x1 = 0; y1 = depth;
  } else if (side == "left") {
    x0 = 0; y0 = depth; x1 = 0; y1 = 0;
  } else {
    return -1;
  }
  for (std::size_t index = 0; index < walls.walls.size(); ++index)
    if (same_segment(walls.walls[index], x0, y0, x1, y1))
      return static_cast<int>(index);
  return -1;
}

bool positive(double value) { return std::isfinite(value) && value > 0.0; }

}  // namespace

HouseDeclarationResult compile_house_declaration(std::string_view text) {
  HouseDeclarationResult result;
  double width = 0.0;
  double depth = 0.0;
  bool has_footprint = false;
  bool polygon_footprint = false;
  std::vector<Position> polygon;
  int storeys = 1;
  std::map<int, std::pair<double, double>> floor_footprints;
  double wall_height = 3000.0;
  double wall_thickness = 200.0;
  std::string wall_finish = "plaster";
  std::string wall_color = "#f5f1e8";
  std::string roof_color = "#6f6a64";
  std::string trim_color = "#f0ede6";
  std::string panel_color;
  std::string plinth_color = "#6f6a60";
  std::string view_preset = "iso";
  bool has_roof = false;
  std::string roof_type = "gable";
  std::string roof_ridge = "y";
  double roof_rise = 2200.0;
  double roof_overhang = 700.0;
  double roof_center = 0.0;
  double roof_thickness = 180.0;
  bool has_plinth = false;
  bool has_front_gable = false;
  bool has_quoins = false;
  double quoin_size = 400.0;
  std::vector<std::string> gable_sides;
  std::vector<std::string> gable_flush_sides;
  std::vector<std::string> shed_sides;
  std::vector<std::string> shed_flush_sides;
  bool has_gutters = false;
  bool has_roof_trim = false;
  double plinth_height = 500.0;
  std::vector<WindowSpec> windows;
  std::vector<DoorSpec> doors;
  std::optional<ChimneySpec> chimney;
  std::optional<DormerSpec> dormer;
  std::optional<CarportSpec> carport;
  std::vector<PorchSpec> porches;
  std::vector<PorchSpec> balconies;
  std::vector<PorchSpec> stoops;
  std::vector<RoofSegmentSpec> roof_segments;
  std::optional<PavingSpec> paving;
  std::map<std::string, std::string> material_assignments;
  std::optional<HousePhotoBrief> photo_brief;
  std::vector<HouseSceneObject> scene_objects;

  std::istringstream input{std::string(text)};
  std::string line;
  int line_number = 0;
  while (std::getline(input, line)) {
    ++line_number;
    std::size_t comment = std::string::npos;
    for (std::size_t index = 0; index < line.size(); ++index) {
      if (line[index] != '#') continue;
      const bool left = index == 0 || line[index - 1] == ' ' ||
                        line[index - 1] == '\t';
      const bool right = index + 1 == line.size() || line[index + 1] == ' ' ||
                         line[index + 1] == '\t';
      if (left && right) {
        comment = index;
        break;
      }
    }
    if (comment != std::string::npos) line.erase(comment);
    const auto words = split_words(line);
    if (words.empty() || words.front() == "{" || words.front() == "}") continue;
    const std::string& command = words.front();
    if (command == "house" || command == "units") {
      continue;
    }
    if (command == "storeys") {
      if (words.size() != 2 || !parse_int(words[1], storeys) || storeys < 1 ||
          storeys > 10) {
        result.error = error_at(line_number, "storeys needs 1..10");
        return result;
      }
      continue;
    }
    if (command == "floor") {
      int index = 0;
      double floor_width = 0.0;
      double floor_depth = 0.0;
      if (words.size() != 5 || words[2] != "footprint" ||
          !parse_int(words[1], index) || index < 2 || index > 10 ||
          !parse_number(words[3], floor_width) || !positive(floor_width) ||
          !parse_number(words[4], floor_depth) || !positive(floor_depth)) {
        result.error = error_at(
            line_number, "floor needs INDEX footprint W D, INDEX 2..10");
        return result;
      }
      floor_footprints[index] = {floor_width, floor_depth};
      continue;
    }
    if (command == "footprint") {
      if (words.size() >= 2 && words[1] == "polygon") {
        const std::size_t coordinate_count = words.size() - 2;
        if (coordinate_count < 6 || coordinate_count % 2 != 0) {
          result.error = error_at(line_number,
                                  "footprint polygon needs at least 3 x y points");
          return result;
        }
        std::vector<Position> points;
        for (std::size_t index = 2; index < words.size(); index += 2) {
          double x = 0.0, y = 0.0;
          if (!parse_number(words[index], x) ||
              !parse_number(words[index + 1], y) || !std::isfinite(x) ||
              !std::isfinite(y)) {
            result.error = error_at(line_number, "invalid polygon point");
            return result;
          }
          points.push_back(Position{x, y});
        }
        if (points.size() > 1 &&
            std::abs(points.back().x - points.front().x) < 1e-6 &&
            std::abs(points.back().y - points.front().y) < 1e-6)
          points.pop_back();
        if (points.size() < 3) {
          result.error = error_at(line_number, "footprint polygon needs 3 points");
          return result;
        }
        for (std::size_t index = 0; index < points.size(); ++index) {
          const Position& a = points[index];
          const Position& b = points[(index + 1) % points.size()];
          const double dx = std::abs(a.x - b.x), dy = std::abs(a.y - b.y);
          if (dx < 1e-6 && dy < 1e-6) {
            result.error = error_at(line_number, "footprint polygon has duplicate point");
            return result;
          }
        }
        double min_x = points.front().x, max_x = points.front().x;
        double min_y = points.front().y, max_y = points.front().y;
        for (const Position& point : points) {
          min_x = std::min(min_x, point.x);
          max_x = std::max(max_x, point.x);
          min_y = std::min(min_y, point.y);
          max_y = std::max(max_y, point.y);
        }
        width = max_x - min_x;
        depth = max_y - min_y;
        if (!positive(width) || !positive(depth)) {
          result.error = error_at(line_number, "footprint polygon is degenerate");
          return result;
        }
        polygon = std::move(points);
        polygon_footprint = true;
      } else if (words.size() != 3 || !parse_number(words[1], width) ||
                 !parse_number(words[2], depth) || !positive(width) ||
                 !positive(depth)) {
        result.error = error_at(line_number, "footprint needs width and depth");
        return result;
      }
      has_footprint = true;
      continue;
    }
    if (command == "walls") {
      if (words.size() < 3) {
        result.error = error_at(line_number, "walls needs properties");
        return result;
      }
      for (std::size_t index = 1; index + 1 < words.size(); index += 2) {
        if (words[index] == "height") {
          if (!parse_number(words[index + 1], wall_height) ||
              !positive(wall_height)) {
            result.error = error_at(line_number, "invalid wall height");
            return result;
          }
        } else if (words[index] == "thickness") {
          if (!parse_number(words[index + 1], wall_thickness) ||
              !positive(wall_thickness)) {
            result.error = error_at(line_number, "invalid wall thickness");
            return result;
          }
        } else if (words[index] == "finish") {
          std::string finish = words[index + 1];
          if (finish == "panel") finish = "panels";
          if (finish != "panels" && finish != "brick" &&
              finish != "plaster" && finish != "stone" &&
              finish != "wood" && finish != "siding") {
            result.error = error_at(
                line_number,
                "unknown wall finish (use brick, panel, plaster, stone, wood or siding)");
            return result;
          }
          wall_finish = std::move(finish);
        } else {
          result.error = error_at(line_number, "unknown walls property");
          return result;
        }
      }
      continue;
    }
    if (command == "roof_segment") {
      if (words.size() < 3 ||
          (words[1] != "hip" && words[1] != "gable" &&
           words[1] != "lean-to")) {
        result.error = error_at(
            line_number, "roof_segment needs hip, gable or lean-to and properties");
        return result;
      }
      RoofSegmentSpec value;
      value.kind = words[1];
      bool has_x = false, has_y = false, has_width = false, has_depth = false;
      bool has_rise = false, has_overhang = false;
      for (std::size_t index = 2; index + 1 < words.size(); index += 2) {
        const std::string& name = words[index];
        const std::string& token = words[index + 1];
        bool parsed = true;
        if (name == "x") {
          parsed = parse_number(token, value.x) && std::isfinite(value.x);
          has_x = parsed;
        } else if (name == "y") {
          parsed = parse_number(token, value.y) && std::isfinite(value.y);
          has_y = parsed;
        } else if (name == "width") {
          parsed = parse_number(token, value.width) && positive(value.width);
          has_width = parsed;
        } else if (name == "depth") {
          parsed = parse_number(token, value.depth) && positive(value.depth);
          has_depth = parsed;
        } else if (name == "rise") {
          parsed = parse_number(token, value.rise) && positive(value.rise);
          has_rise = parsed;
        } else if (name == "overhang") {
          parsed = parse_number(token, value.overhang) && value.overhang >= 0.0;
          has_overhang = parsed;
        } else if (name == "thickness") {
          parsed = parse_number(token, value.thickness) && positive(value.thickness);
        } else if (name == "ridge") {
          if (token != "x" && token != "y") {
            result.error = error_at(line_number, "roof_segment ridge must be x or y");
            return result;
          }
          value.ridge = token;
        } else if (name == "high") {
          if (token != "front" && token != "back" &&
              token != "left" && token != "right") {
            result.error = error_at(
                line_number,
                "roof_segment high must be front, back, left or right");
            return result;
          }
          value.high = token;
        } else if (name == "gable" || name == "gable_wall") {
          if (token != "front" && token != "back" &&
              token != "left" && token != "right") {
            result.error = error_at(
                line_number,
                "roof_segment gable must be front, back, left or right");
            return result;
          }
          if (name == "gable")
            value.gable_walls.push_back(token);
          else
            value.gable_wall_sides.push_back(token);
        } else {
          result.error = error_at(line_number, "unknown roof_segment property");
          return result;
        }
        if (!parsed) {
          result.error = error_at(line_number, "invalid roof_segment property");
          return result;
        }
      }
      if (!has_x || !has_y || !has_width || !has_depth || !has_rise ||
          !has_overhang) {
        result.error = error_at(
            line_number,
            "roof_segment needs x y width depth rise overhang");
        return result;
      }
      if (!value.gable_walls.empty() && value.kind != "gable") {
        result.error = error_at(
            line_number, "roof_segment gable panels require a gable segment");
        return result;
      }
      if (!value.gable_wall_sides.empty() && value.kind != "gable" &&
          value.kind != "lean-to") {
        result.error = error_at(
            line_number, "roof_segment gable_wall requires a gable or lean-to segment");
        return result;
      }
      for (const std::string& side : value.gable_walls) {
        if (value.ridge == "x" && side != "left" && side != "right") {
          result.error = error_at(
              line_number, "roof_segment gable side must be left or right for ridge x");
          return result;
        }
        if (value.ridge == "y" && side != "front" && side != "back") {
          result.error = error_at(
              line_number, "roof_segment gable side must be front or back for ridge y");
          return result;
        }
      }
      for (const std::string& side : value.gable_wall_sides) {
        if (value.ridge == "x" && side != "left" && side != "right") {
          result.error = error_at(
              line_number, "roof_segment gable side must be left or right for ridge x");
          return result;
        }
        if (value.ridge == "y" && side != "front" && side != "back") {
          result.error = error_at(
              line_number, "roof_segment gable side must be front or back for ridge y");
          return result;
        }
      }
      if (!value.high.empty()) {
        if (value.kind != "lean-to") {
          result.error = error_at(
              line_number, "roof_segment high requires a lean-to segment");
          return result;
        }
        if (value.ridge == "y" && value.high != "left" &&
            value.high != "right") {
          result.error = error_at(
              line_number, "lean-to high must be left or right for ridge y");
          return result;
        }
        if (value.ridge == "x" && value.high != "front" &&
            value.high != "back") {
          result.error = error_at(
              line_number, "lean-to high must be front or back for ridge x");
          return result;
        }
      }
      roof_segments.push_back(std::move(value));
      continue;
    }
    if (command == "attic") {
      if (words.size() != 1) {
        result.error = error_at(line_number, "attic takes no arguments");
        return result;
      }
      continue;
    }
    if (command == "roof") {
      if (words.size() < 2 || words[1] != "gable") {
        result.error = error_at(line_number, "only gable roof is supported");
        return result;
      }
      has_roof = true;
      for (std::size_t index = 2; index + 1 < words.size(); index += 2) {
        if (words[index] == "ridge") {
          roof_ridge = words[index + 1];
          if (roof_ridge != "x" && roof_ridge != "y") {
            result.error = error_at(line_number, "only ridge x or y is supported");
            return result;
          }
        } else if (words[index] == "rise") {
          if (!parse_number(words[index + 1], roof_rise) ||
              !positive(roof_rise)) {
            result.error = error_at(line_number, "invalid roof rise");
            return result;
          }
        } else if (words[index] == "overhang") {
          if (!parse_number(words[index + 1], roof_overhang) ||
              roof_overhang < 0.0) {
            result.error = error_at(line_number, "invalid roof overhang");
            return result;
          }
        } else if (words[index] == "center") {
          if (!parse_number(words[index + 1], roof_center)) {
            result.error = error_at(line_number, "invalid roof center");
            return result;
          }
        } else if (words[index] == "thickness") {
          if (!parse_number(words[index + 1], roof_thickness) ||
              !positive(roof_thickness)) {
            result.error = error_at(line_number, "invalid roof thickness");
            return result;
          }
        } else {
          result.error = error_at(line_number, "unknown roof property");
          return result;
        }
      }
      continue;
    }
    if (command == "colors") {
      for (std::size_t index = 1; index + 1 < words.size(); index += 2) {
        if (words[index] == "wall") wall_color = words[index + 1];
        else if (words[index] == "roof") roof_color = words[index + 1];
        else if (words[index] == "trim") trim_color = words[index + 1];
        else if (words[index] == "panel") panel_color = words[index + 1];
        else if (words[index] == "plinth") plinth_color = words[index + 1];
        else {
          result.error = error_at(line_number, "unknown color property");
          return result;
        }
      }
      continue;
    }
    if (command == "gutters") {
      has_gutters = true;
      continue;
    }
    if (command == "roof_trim") {
      if (words.size() != 1) {
        result.error = error_at(line_number, "roof_trim takes no arguments");
        return result;
      }
      has_roof_trim = true;
      continue;
    }
    if (command == "view") {
      if (words.size() != 2 ||
          (words[1] != "iso" && words[1] != "iso_left" &&
           words[1] != "photo_left" && words[1] != "photo_right" &&
           words[1] != "photo_front_left" &&
           words[1] != "photo_front_right" &&
           words[1] != "photo_left_high" &&
           words[1] != "photo_right_high" && words[1] != "front")) {
        result.error = error_at(
            line_number,
            "view must be iso, iso_left, photo_left, photo_right, "
            "photo_front_left, photo_front_right, photo_left_high, "
            "photo_right_high or front");
        return result;
      }
      view_preset = words[1];
      continue;
    }
    if (command == "plinth") {
      if (words.size() != 2 || !parse_number(words[1], plinth_height) ||
          !positive(plinth_height)) {
        result.error = error_at(line_number, "plinth needs height");
        return result;
      }
      has_plinth = true;
      continue;
    }
    if (command == "quoins") {
      if (words.size() == 1) {
        has_quoins = true;
        continue;
      }
      if (words.size() == 3 && words[1] == "size" &&
          parse_number(words[2], quoin_size) && positive(quoin_size)) {
        has_quoins = true;
        continue;
      }
      result.error = error_at(line_number, "quoins takes optional size S");
      return result;
    }
    if (command == "window") {
      const bool by_wall = words.size() >= 2 && words[1] == "wall";
      const bool labeled_wall =
          by_wall && words.size() >= 4 && words[3] == "offset";
      const bool labeled_side =
          !by_wall && words.size() >= 3 && words[2] == "offset";
      const std::size_t first_property =
          by_wall ? (labeled_wall ? 11 : 7) : (labeled_side ? 10 : 6);
      if (words.size() < first_property) {
        result.error = error_at(line_number, "window needs side and four sizes");
        return result;
      }
      WindowSpec window;
      if (by_wall) {
        if (!parse_int(words[2], window.wall) || window.wall < 0) {
          result.error = error_at(line_number, "invalid window wall index");
          return result;
        }
        if (labeled_wall) {
          if (words[5] != "width" || words[7] != "height" ||
              words[9] != "sill") {
            result.error = error_at(line_number, "invalid window labels");
            return result;
          }
          if (!parse_number(words[4], window.offset) ||
              !parse_number(words[6], window.width) ||
              !parse_number(words[8], window.height) ||
              !parse_number(words[10], window.sill) || window.offset < 0.0 ||
              !positive(window.width) || !positive(window.height) ||
              window.sill < 0.0) {
            result.error = error_at(line_number, "invalid window sizes");
            return result;
          }
        } else if (!parse_number(words[3], window.offset) ||
                   !parse_number(words[4], window.width) ||
                   !parse_number(words[5], window.height) ||
                   !parse_number(words[6], window.sill) || window.offset < 0.0 ||
                   !positive(window.width) || !positive(window.height) ||
                   window.sill < 0.0) {
          result.error = error_at(line_number, "invalid window sizes");
          return result;
        }
      } else {
        window.side = words[1];
        if (labeled_side) {
          if (!valid_side(window.side) || words[4] != "width" ||
              words[6] != "height" || words[8] != "sill" ||
              !parse_number(words[3], window.offset) ||
              !parse_number(words[5], window.width) ||
              !parse_number(words[7], window.height) ||
              !parse_number(words[9], window.sill) || window.offset < 0.0 ||
              !positive(window.width) || !positive(window.height) ||
              window.sill < 0.0) {
            result.error = error_at(line_number, "invalid window sizes");
            return result;
          }
        } else if (!valid_side(window.side) ||
                   !parse_number(words[2], window.offset) ||
                   !parse_number(words[3], window.width) ||
                   !parse_number(words[4], window.height) ||
                   !parse_number(words[5], window.sill) ||
                   window.offset < 0.0 || !positive(window.width) ||
                   !positive(window.height) || window.sill < 0.0) {
          result.error = error_at(line_number, "invalid window sizes");
          return result;
        }
      }
      for (std::size_t index = first_property; index < words.size();) {
        if (words[index] == "arch") {
          window.arched = true;
          ++index;
          continue;
        }
        if (words[index] == "curtain") {
          window.curtain = true;
          ++index;
          continue;
        }
        if (index + 1 >= words.size()) {
          result.error = error_at(line_number, "window property needs a value");
          return result;
        }
        if (words[index] == "columns") {
          if (!parse_int(words[index + 1], window.columns) ||
              window.columns < 2 || window.columns > 8) {
            result.error = error_at(line_number, "invalid window columns");
            return result;
          }
        } else if (words[index] == "rows") {
          if (!parse_int(words[index + 1], window.rows) || window.rows < 1 ||
              window.rows > 8) {
            result.error = error_at(line_number, "invalid window rows");
            return result;
          }
        } else if (words[index] == "layers") {
          if (!parse_int(words[index + 1], window.layers) ||
              window.layers < 1 || window.layers > 3) {
            result.error = error_at(line_number, "invalid glazing layers");
            return result;
          }
        } else if (words[index] == "frame") {
          if (!parse_number(words[index + 1], window.frame) ||
              window.frame < 10.0 || window.frame > 200.0) {
            result.error = error_at(line_number, "invalid window frame width");
            return result;
          }
        } else {
          result.error = error_at(line_number, "unknown window property");
          return result;
        }
        index += 2;
      }
      if (window.arched &&
          window.height < window.width / 2.0 + window.frame) {
        result.error = error_at(line_number, "arched window is too short");
        return result;
      }
      windows.push_back(std::move(window));
      continue;
    }
    if (command == "door") {
      const bool by_wall = words.size() >= 2 && words[1] == "wall";
      const bool labeled_wall =
          by_wall && words.size() >= 4 && words[3] == "offset";
      const bool labeled_side =
          !by_wall && words.size() >= 3 && words[2] == "offset";
      const std::size_t minimum =
          by_wall ? (labeled_wall ? 11 : 7) : (labeled_side ? 10 : 6);
      if (words.size() < minimum) {
        result.error =
            error_at(line_number, "door needs side offset width height sill");
        return result;
      }
      DoorSpec door;
      if (by_wall) {
        if (!parse_int(words[2], door.wall) || door.wall < 0) {
          result.error = error_at(line_number, "invalid door wall index");
          return result;
        }
        if (labeled_wall) {
          if (words[5] != "width" || words[7] != "height" ||
              words[9] != "sill") {
            result.error = error_at(line_number, "invalid door labels");
            return result;
          }
          if (!parse_number(words[4], door.offset) ||
              !parse_number(words[6], door.width) ||
              !parse_number(words[8], door.height) ||
              !parse_number(words[10], door.sill) || door.offset < 0.0 ||
              !positive(door.width) || !positive(door.height) ||
              door.sill < 0.0) {
            result.error = error_at(line_number, "invalid door");
            return result;
          }
        } else if (!parse_number(words[3], door.offset) ||
                   !parse_number(words[4], door.width) ||
                   !parse_number(words[5], door.height) ||
                   !parse_number(words[6], door.sill) || door.offset < 0.0 ||
                   !positive(door.width) || !positive(door.height) ||
                   door.sill < 0.0) {
          result.error = error_at(line_number, "invalid door");
          return result;
        }
      } else {
        door.side = words[1];
        if (labeled_side) {
          if (!valid_side(door.side) || words[4] != "width" ||
              words[6] != "height" || words[8] != "sill" ||
              !parse_number(words[3], door.offset) ||
              !parse_number(words[5], door.width) ||
              !parse_number(words[7], door.height) ||
              !parse_number(words[9], door.sill) || door.offset < 0.0 ||
              !positive(door.width) || !positive(door.height) ||
              door.sill < 0.0) {
            result.error = error_at(line_number, "invalid door");
            return result;
          }
        } else if (!valid_side(door.side) ||
                   !parse_number(words[2], door.offset) ||
                   !parse_number(words[3], door.width) ||
                   !parse_number(words[4], door.height) ||
                   !parse_number(words[5], door.sill) || door.offset < 0.0 ||
                   !positive(door.width) || !positive(door.height) ||
                   door.sill < 0.0) {
          result.error = error_at(line_number, "invalid door");
          return result;
        }
      }
      if (!words.empty() && words.back() == "arch") door.arched = true;
      if (door.arched && door.height < door.width / 2.0 + 50.0) {
        result.error = error_at(line_number, "arched door is too short");
        return result;
      }
      doors.push_back(std::move(door));
      continue;
    }
    if (command == "canopy") {
      if (words.size() < 2 || words[1] != "front") {
        result.error = error_at(line_number,
                                "only canopy front is supported");
        return result;
      }
      PorchSpec value;
      value.side = "front";
      value.canopy = true;
      value.roof = "shed";
      value.column_height = 0.0;
      value.steps = 0;
      bool has_offset = false, has_width = false, has_depth = false;
      bool has_top = false, has_rise = false;
      for (std::size_t index = 2; index < words.size();) {
        if (index + 1 >= words.size()) {
          result.error = error_at(line_number, "canopy property needs a value");
          return result;
        }
        const std::string& name = words[index];
        const std::string& token = words[index + 1];
        bool parsed = true;
        if (name == "offset") {
          parsed = parse_number(token, value.offset) && value.offset >= 0.0;
          has_offset = parsed;
        } else if (name == "width") {
          parsed = parse_number(token, value.width) && positive(value.width);
          has_width = parsed;
        } else if (name == "depth") {
          parsed = parse_number(token, value.depth) && positive(value.depth);
          has_depth = parsed;
        } else if (name == "top") {
          parsed = parse_number(token, value.top) && value.top >= 0.0;
          has_top = parsed;
        } else if (name == "rise") {
          parsed = parse_number(token, value.roof_rise) && positive(value.roof_rise);
          has_rise = parsed;
        } else if (name == "roof") {
          if (token != "gable" && token != "shed" && token != "hip") {
            result.error = error_at(line_number,
                                    "canopy roof must be gable, shed or hip");
            return result;
          }
          value.roof = token;
        } else if (name == "overhang") {
          parsed = parse_number(token, value.roof_overhang) &&
                   value.roof_overhang >= 0.0;
        } else if (name == "thickness") {
          parsed = parse_number(token, value.thickness) && positive(value.thickness);
        } else {
          result.error = error_at(line_number, "unknown canopy property");
          return result;
        }
        if (!parsed) {
          result.error = error_at(line_number, "invalid canopy property");
          return result;
        }
        index += 2;
      }
      if (!has_offset || !has_width || !has_depth || !has_top || !has_rise) {
        result.error = error_at(
            line_number,
            "canopy needs offset width depth top rise [roof]");
        return result;
      }
      porches.push_back(std::move(value));
      continue;
    }
    if (command == "stoop") {
      const bool by_wall = words.size() >= 2 && words[1] == "wall";
      if (!by_wall && (words.size() < 2 || words[1] != "front")) {
        result.error = error_at(line_number,
                                "only stoop front or stoop wall N is supported");
        return result;
      }
      PorchSpec value;
      std::size_t first = 2;
      if (by_wall) {
        if (words.size() < 3 || !parse_int(words[2], value.wall) ||
            value.wall < 0) {
          result.error = error_at(line_number, "invalid stoop wall index");
          return result;
        }
        first = 3;
      } else {
        value.side = words[1];
      }
      bool has_offset = false, has_width = false, has_depth = false;
      bool has_top = false, has_thickness = false, has_steps = false;
      for (std::size_t index = first; index < words.size();) {
        if (words[index] == "terrace") {
          value.terrace = true;
          ++index;
          continue;
        }
        if (words[index] == "brackets") {
          value.brackets = true;
          ++index;
          continue;
        }
        if (index + 1 >= words.size()) {
          result.error = error_at(line_number, "stoop property needs a value");
          return result;
        }
        const std::string& name = words[index];
        const std::string& token = words[index + 1];
        bool parsed = true;
        if (name == "offset") {
          parsed = parse_number(token, value.offset) && value.offset >= 0.0;
          has_offset = parsed;
        } else if (name == "width") {
          parsed = parse_number(token, value.width) && positive(value.width);
          has_width = parsed;
        } else if (name == "depth") {
          parsed = parse_number(token, value.depth) && positive(value.depth);
          has_depth = parsed;
        } else if (name == "top") {
          parsed = parse_number(token, value.top);
          has_top = parsed;
        } else if (name == "thickness") {
          parsed = parse_number(token, value.thickness) && positive(value.thickness);
          has_thickness = parsed;
        } else if (name == "steps") {
          parsed = parse_int(token, value.steps) && value.steps >= 0 && value.steps <= 10;
          has_steps = parsed;
        } else {
          result.error = error_at(line_number, "unknown stoop property");
          return result;
        }
        if (!parsed) {
          result.error = error_at(line_number, "invalid stoop property");
          return result;
        }
        index += 2;
      }
      if (!has_offset || !has_width || !has_depth || !has_top ||
          !has_thickness || !has_steps) {
        result.error = error_at(
            line_number,
            "stoop needs offset width depth top thickness steps");
        return result;
      }
      stoops.push_back(std::move(value));
      continue;
    }
    if (command == "porch") {
      if (words.size() < 2) {
        result.error = error_at(line_number, "porch needs front or wall N");
        return result;
      }
      PorchSpec value;
      std::size_t first_property = 2;
      if (words[1] == "front") {
        value.side = "front";
      } else if (words[1] == "wall") {
        if (words.size() < 3 || !parse_int(words[2], value.wall) ||
            value.wall < 0) {
          result.error = error_at(line_number, "invalid porch wall index");
          return result;
        }
        value.side = "front";
        first_property = 3;
      } else {
        result.error = error_at(
            line_number, "only porch front or wall N is supported");
        return result;
      }
      bool has_offset = false;
      bool has_width = false;
      bool has_depth = false;
      bool has_top = false;
      bool has_thickness = false;
      bool has_column_height = false;
      bool has_steps = false;
      for (std::size_t index = first_property; index < words.size();) {
        if (words[index] == "railing") {
          value.railing = true;
          ++index;
          continue;
        }
        if (words[index] == "terrace") {
          value.terrace = true;
          ++index;
          continue;
        }
        if (words[index] == "brackets") {
          value.brackets = true;
          ++index;
          continue;
        }
        if (index + 1 >= words.size()) {
          result.error = error_at(line_number, "porch property needs a value");
          return result;
        }
        const std::string& name = words[index];
        const std::string& token = words[index + 1];
        bool parsed = false;
        if (name == "offset") {
          parsed = parse_number(token, value.offset) && value.offset >= 0.0;
          has_offset = parsed;
        } else if (name == "width") {
          parsed = parse_number(token, value.width) && positive(value.width);
          has_width = parsed;
        } else if (name == "depth") {
          parsed = parse_number(token, value.depth) && positive(value.depth);
          has_depth = parsed;
        } else if (name == "top") {
          parsed = parse_number(token, value.top);
          has_top = parsed;
        } else if (name == "thickness") {
          parsed = parse_number(token, value.thickness) &&
                   positive(value.thickness);
          has_thickness = parsed;
        } else if (name == "column_height") {
          parsed = parse_number(token, value.column_height) &&
                   positive(value.column_height);
          has_column_height = parsed;
        } else if (name == "steps") {
          parsed = parse_int(token, value.steps) && value.steps >= 0 &&
                   value.steps <= 10;
          has_steps = parsed;
        } else if (name == "columns") {
          parsed = parse_int(token, value.columns) && value.columns >= 2 &&
                   value.columns <= 8;
        } else if (name == "roof") {
          if (token != "gable" && token != "shed" && token != "shed_x" &&
              token != "hip" && token != "none") {
            result.error = error_at(
                line_number,
                "porch roof must be gable, shed, shed_x, hip or none");
            return result;
          }
          value.roof = token;
          parsed = true;
        } else if (name == "roof_rise") {
          parsed = parse_number(token, value.roof_rise) &&
                   positive(value.roof_rise);
        } else if (name == "roof_overhang") {
          parsed = parse_number(token, value.roof_overhang) &&
                   value.roof_overhang >= 0.0;
        } else if (name == "steps_side") {
          if (token != "left" && token != "right" && token != "center") {
            result.error = error_at(line_number,
                                    "porch steps_side must be left, right or center");
            return result;
          }
          value.steps_side = token;
          parsed = true;
        } else if (name == "steps_width") {
          parsed = parse_number(token, value.steps_width) &&
                   positive(value.steps_width);
        } else {
          result.error = error_at(line_number, "unknown porch property");
          return result;
        }
        if (!parsed) {
          result.error = error_at(line_number, "invalid porch property");
          return result;
        }
        index += 2;
      }
      if (!has_offset || !has_width || !has_depth || !has_top ||
          !has_thickness || !has_column_height || !has_steps) {
        result.error = error_at(
            line_number,
            "porch needs: front|wall N offset width depth top thickness "
            "column_height steps [railing]");
        return result;
      }
      porches.push_back(std::move(value));
      continue;
    }
    if (command == "balcony") {
      if (words.size() < 2 || words[1] != "front") {
        result.error = error_at(line_number, "only balcony front is supported");
        return result;
      }
      PorchSpec value;
      value.side = "front";
      bool has_offset = false, has_width = false, has_depth = false;
      bool has_top = false, has_thickness = false;
      for (std::size_t index = 2; index < words.size();) {
        if (words[index] == "railing") {
          value.railing = true;
          ++index;
          continue;
        }
        if (words[index] == "terrace") {
          value.terrace = true;
          ++index;
          continue;
        }
        if (words[index] == "brackets") {
          value.brackets = true;
          ++index;
          continue;
        }
        if (index + 1 >= words.size()) {
          result.error = error_at(line_number, "balcony property needs a value");
          return result;
        }
        const std::string& name = words[index];
        const std::string& token = words[index + 1];
        bool parsed = false;
        if (name == "offset") {
          parsed = parse_number(token, value.offset) && value.offset >= 0.0;
          has_offset = parsed;
        } else if (name == "width") {
          parsed = parse_number(token, value.width) && positive(value.width);
          has_width = parsed;
        } else if (name == "depth") {
          parsed = parse_number(token, value.depth) && positive(value.depth);
          has_depth = parsed;
        } else if (name == "top") {
          parsed = parse_number(token, value.top) && positive(value.top);
          has_top = parsed;
        } else if (name == "thickness") {
          parsed = parse_number(token, value.thickness) &&
                   positive(value.thickness);
          has_thickness = parsed;
        } else if (name == "columns") {
          parsed = parse_int(token, value.columns) && value.columns >= 0 &&
                   value.columns <= 2;
        } else {
          result.error = error_at(line_number, "unknown balcony property");
          return result;
        }
        if (!parsed) {
          result.error = error_at(line_number, "invalid balcony property");
          return result;
        }
        index += 2;
      }
      if (!has_offset || !has_width || !has_depth || !has_top ||
          !has_thickness) {
        result.error = error_at(
            line_number,
            "balcony needs: front offset width depth top thickness [railing]");
        return result;
      }
      balconies.push_back(std::move(value));
      continue;
    }
    if (command == "paving") {
      PavingSpec value;
      if (words.size() != 3 || !parse_number(words[1], value.margin) ||
          !parse_number(words[2], value.thickness) || value.margin < 0.0 ||
          !positive(value.thickness)) {
        result.error = error_at(line_number,
                                "paving needs non-negative margin and thickness");
        return result;
      }
      paving = value;
      continue;
    }
    if (command == "scene") {
      if (words.size() < 2) {
        result.error = error_at(line_number, "scene needs a kind");
        return result;
      }
      HouseSceneObject value;
      value.kind = words[1];
      if (value.kind != "tree" && value.kind != "shrub" &&
          value.kind != "boulder" && value.kind != "path" &&
          value.kind != "fence" && value.kind != "garden") {
        result.error = error_at(line_number, "unknown scene kind");
        return result;
      }
      bool has_x = false, has_y = false, has_width = false, has_depth = false;
      for (std::size_t index = 2; index + 1 < words.size(); index += 2) {
        const std::string& name = words[index];
        const std::string& token = words[index + 1];
        bool parsed = true;
        if (name == "x") {
          parsed = parse_number(token, value.x) && std::isfinite(value.x);
          has_x = parsed;
        } else if (name == "y") {
          parsed = parse_number(token, value.y) && std::isfinite(value.y);
          has_y = parsed;
        } else if (name == "width") {
          parsed = parse_number(token, value.width) && positive(value.width);
          has_width = parsed;
        } else if (name == "depth") {
          parsed = parse_number(token, value.depth) && positive(value.depth);
          has_depth = parsed;
        } else if (name == "scale") {
          parsed = parse_number(token, value.scale) && positive(value.scale);
        } else if (name == "rotation") {
          parsed = parse_number(token, value.rotation) &&
                   std::isfinite(value.rotation);
        } else {
          result.error = error_at(line_number, "unknown scene property");
          return result;
        }
        if (!parsed) {
          result.error = error_at(line_number, "invalid scene property");
          return result;
        }
      }
      const bool point_object = value.kind == "tree" || value.kind == "shrub" ||
                                value.kind == "boulder";
      const bool line_object = value.kind == "fence";
      if (!has_x || !has_y ||
          ((point_object || line_object) ? false
                                         : (!has_width || !has_depth)) ||
          (line_object && !has_width)) {
        result.error = error_at(
            line_number,
            "scene needs x y width depth for path/garden, or x y width for fence");
        return result;
      }
      scene_objects.push_back(std::move(value));
      continue;
    }
    if (command == "photo") {
      if (words.size() != 3) {
        result.error = error_at(line_number, "photo needs key and value");
        return result;
      }
      HousePhotoBrief value = photo_brief.value_or(HousePhotoBrief{});
      const std::string& key = words[1];
      const std::string& setting = words[2];
      if (key == "sky") {
        if (setting != "partly_cloudy" && setting != "clear") {
          result.error = error_at(line_number,
                                  "photo sky must be partly_cloudy or clear");
          return result;
        }
        value.sky = setting;
      } else if (key == "light") {
        if (setting != "daylight" && setting != "golden" &&
            setting != "overcast") {
          result.error = error_at(line_number,
                                  "photo light must be daylight, golden or overcast");
          return result;
        }
        value.light = setting;
      } else if (key == "grass") {
        if (setting != "mixed" && setting != "lush" &&
            setting != "olive" && setting != "dry" && setting != "dark") {
          result.error = error_at(
              line_number, "photo grass must be mixed, lush, olive, dry or dark");
          return result;
        }
        value.grass = setting;
      } else if (key == "trees") {
        double count = 0.0;
        if (!parse_number(setting, count) || count < 0.0 || count > 8.0 ||
            std::floor(count) != count) {
          result.error = error_at(line_number,
                                  "photo trees must be an integer 0..8");
          return result;
        }
        value.trees = static_cast<int>(count);
      } else if (key == "fence" || key == "garden") {
        if (setting != "on" && setting != "off") {
          result.error = error_at(
              line_number,
              key == "fence" ? "photo fence must be on or off"
                             : "photo garden must be on or off");
          return result;
        }
        const bool enabled = setting == "on";
        if (key == "fence") value.fence = enabled;
        else value.garden = enabled;
      } else if (key == "environment") {
        if (setting != "garden" && setting != "none") {
          result.error = error_at(line_number,
                                  "photo environment must be garden or none");
          return result;
        }
        value.environment = setting;
      } else {
        result.error = error_at(line_number, "unknown photo key");
        return result;
      }
      photo_brief = value;
      continue;
    }
    if (command == "material") {
      if (words.size() != 3) {
        result.error = error_at(line_number, "material needs slot and id");
        return result;
      }
      if (!find_house_material_slot(words[1])) {
        result.error = error_at(line_number, "unknown material slot");
        return result;
      }
      if (words[2].empty() || words[2].size() > 64 ||
          !find_house_material(words[2])) {
        result.error = error_at(line_number,
                                "unknown material id (use catalog id)");
        return result;
      }
      material_assignments[words[1]] = words[2];
      continue;
    }
    if (command == "gable") {
      std::string side;
      bool wall_infill = false;
      bool flush = false;
      if (words.size() >= 3 && words[1] == "wall") {
        if (!(words.size() == 3 ||
              (words.size() == 4 && words[3] == "flush"))) {
          result.error = error_at(
              line_number, "gable wall side may end with flush");
          return result;
        }
        side = words[2];
        wall_infill = true;
        flush = words.size() == 4;
      } else if (words.size() == 2) {
        side = words[1];
      } else {
        result.error = error_at(
            line_number, "gable must be front, right, left or back");
        return result;
      }
      if (!valid_side(side)) {
        result.error = error_at(
            line_number, "gable must be front, right, left or back");
        return result;
      }
      if (wall_infill || side != "front") {
        gable_sides.push_back(side);
        if (flush) gable_flush_sides.push_back(side);
      } else {
        has_front_gable = true;
      }
      continue;
    }
    if (command == "shed") {
      if (!(words.size() == 3 ||
            (words.size() == 4 && words[3] == "flush")) ||
          words[1] != "wall" || !valid_side(words[2])) {
        result.error = error_at(
            line_number, "shed must be: shed wall front|back|left|right [flush]");
        return result;
      }
      shed_sides.push_back(words[2]);
      if (words.size() == 4) shed_flush_sides.push_back(words[2]);
      continue;
    }
    if (command == "dormer") {
      if (words.size() < 2 || words[1] != "front") {
        result.error = error_at(line_number, "only dormer front is supported");
        return result;
      }
      DormerSpec value;
      bool has_offset = false, has_width = false, has_depth = false;
      bool has_rise = false, has_sill = false;
      for (std::size_t index = 2; index + 1 < words.size(); index += 2) {
        const std::string& name = words[index];
        const std::string& token = words[index + 1];
        bool parsed = false;
        if (name == "offset") {
          parsed = parse_number(token, value.offset) && value.offset >= 0.0;
          has_offset = parsed;
        } else if (name == "width") {
          parsed = parse_number(token, value.width) && positive(value.width);
          has_width = parsed;
        } else if (name == "depth") {
          parsed = parse_number(token, value.depth) && positive(value.depth);
          has_depth = parsed;
        } else if (name == "rise") {
          parsed = parse_number(token, value.rise) && positive(value.rise);
          has_rise = parsed;
        } else if (name == "sill") {
          parsed = parse_number(token, value.sill) && value.sill >= 0.0;
          has_sill = parsed;
        } else {
          result.error = error_at(line_number, "unknown dormer property");
          return result;
        }
        if (!parsed) {
          result.error = error_at(line_number, "invalid dormer property");
          return result;
        }
      }
      if (!has_offset || !has_width || !has_depth || !has_rise || !has_sill) {
        result.error = error_at(
            line_number,
            "dormer needs front offset width depth rise sill");
        return result;
      }
      dormer = std::move(value);
      continue;
    }
    if (command == "chimney") {
      if (words.size() != 8) {
        result.error = error_at(line_number,
                                "chimney needs x y width depth height capWidth capHeight");
        return result;
      }
      ChimneySpec value;
      if (!parse_number(words[1], value.x) || !parse_number(words[2], value.y) ||
          !parse_number(words[3], value.width) ||
          !parse_number(words[4], value.depth) ||
          !parse_number(words[5], value.height) ||
          !parse_number(words[6], value.cap_width) ||
          !parse_number(words[7], value.cap_height) ||
          !positive(value.width) || !positive(value.depth) ||
          !positive(value.height) || !positive(value.cap_width) ||
          !positive(value.cap_height)) {
        result.error = error_at(line_number, "invalid chimney");
        return result;
      }
      chimney = value;
      continue;
    }
    if (command == "carport") {
      if (words.size() < 6 || words[1] != "left") {
        result.error = error_at(
            line_number,
            "carport needs: left width depth centerY columns "
            "[separate] [rise R] [overhang O] [thickness T]");
        return result;
      }
      CarportSpec value;
      if (!parse_number(words[2], value.width) ||
          !parse_number(words[3], value.depth) ||
          !parse_number(words[4], value.center_y) ||
          !parse_int(words[5], value.columns) || !positive(value.width) ||
          !positive(value.depth) || value.columns < 1) {
        result.error = error_at(line_number, "invalid carport");
        return result;
      }
      bool has_rise = false;
      bool has_overhang = false;
      bool has_thickness = false;
      for (std::size_t index = 6; index < words.size();) {
        if (words[index] == "separate") {
          value.separate = true;
          ++index;
          continue;
        }
        if (index + 1 >= words.size()) {
          result.error = error_at(line_number, "carport property needs a value");
          return result;
        }
        const std::string& name = words[index];
        const std::string& token = words[index + 1];
        bool parsed = false;
        if (name == "rise") {
          parsed = parse_number(token, value.rise) && positive(value.rise);
          has_rise = parsed;
        } else if (name == "overhang") {
          parsed = parse_number(token, value.overhang) &&
                   value.overhang >= 0.0;
          has_overhang = parsed;
        } else if (name == "thickness") {
          parsed = parse_number(token, value.thickness) &&
                   positive(value.thickness);
          has_thickness = parsed;
        } else {
          result.error = error_at(line_number, "unknown carport property");
          return result;
        }
        if (!parsed) {
          result.error = error_at(line_number, "invalid carport property");
          return result;
        }
        index += 2;
      }
      if (!value.separate && (has_rise || has_overhang || has_thickness)) {
        result.error = error_at(
            line_number, "carport rise/overhang/thickness require separate");
        return result;
      }
      carport = value;
      continue;
    }
    result.error = error_at(line_number, "unknown command");
    return result;
  }
  for (const PorchSpec& porch : porches) {
    if (porch.side != "front" || porch.top <= 0.0) continue;
    for (DoorSpec& door : doors) {
      const bool overlaps = door.offset < porch.offset + porch.width &&
                            door.offset + door.width > porch.offset;
      if (!overlaps) continue;
      const bool front =
          door.side == "front" || (door.side.empty() && door.wall == 0);
      if (front && door.sill < porch.top) door.sill = porch.top;
    }
  }
  if (!has_footprint) {
    result.error = "house declaration needs footprint";
    return result;
  }
  if (!floor_footprints.empty()) {
    if (polygon_footprint) {
      result.error = "floor footprint requires a rectangular footprint";
      return result;
    }
    if (storeys <= 1) {
      result.error = "floor footprint requires storeys";
      return result;
    }
    for (const auto& [index, dimensions] : floor_footprints) {
      if (index > storeys) {
        result.error = "floor index exceeds storeys";
        return result;
      }
      if (dimensions.first > width + 1e-6 ||
          dimensions.second > depth + 1e-6) {
        result.error = "floor footprint exceeds the house footprint";
        return result;
      }
    }
  }
  bool polygon_porch_allowed = false;
  if (polygon_footprint && (!porches.empty() || !balconies.empty()) && polygon.size() >= 2) {
    const Position& a = polygon[0];
    const Position& b = polygon[1];
    const double x_low = std::min(a.x, b.x);
    const double x_high = std::max(a.x, b.x);
    const bool full_front = std::abs(a.y) < 1e-6 && std::abs(b.y) < 1e-6 &&
                            std::abs(x_low) < 1e-6 &&
                            std::abs(x_high - width) < 1e-6;
    const bool all_porches_by_wall =
        balconies.empty() && !porches.empty() &&
        std::all_of(porches.begin(), porches.end(),
                    [](const PorchSpec& porch) { return porch.wall >= 0; });
    polygon_porch_allowed = full_front || all_porches_by_wall;
  }
  if (polygon_footprint &&
      (has_roof || has_roof_trim || has_front_gable || !gable_sides.empty() ||
       has_gutters || carport || ((!porches.empty() || !balconies.empty()) && !polygon_porch_allowed) ||
       paving)) {
    if ((!porches.empty() || !balconies.empty()) && !polygon_porch_allowed && !has_roof &&
        !has_roof_trim && !has_front_gable && gable_sides.empty() && !has_gutters &&
        !carport && !paving) {
      result.error =
          "polygon porch requires a full-width front wall at y=0 or porch wall N";
    } else {
      result.error =
          "polygon footprint does not support roof/roof_trim/gable/gutters/"
          "carport/paving; porch is allowed on a full-width front wall at y=0 "
          "or porch wall N; use walls, wall-index openings and roof_segment";
    }
    return result;
  }

  Sketch plan;
  const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
    const auto a = plan.create_point(Position{x0, y0});
    const auto b = plan.create_point(Position{x1, y1});
    if (!a || !b) return false;
    return plan.create_line(*a, *b).has_value();
  };
  if (polygon_footprint) {
    for (std::size_t index = 0; index < polygon.size(); ++index) {
      const Position& a = polygon[index];
      const Position& b = polygon[(index + 1) % polygon.size()];
      if (!add_line(a.x, a.y, b.x, b.y)) {
        result.error = "cannot create polygon footprint plan";
        return result;
      }
    }
  } else if (!add_line(0, 0, width, 0) || !add_line(width, 0, width, depth) ||
             !add_line(width, depth, 0, depth) ||
             !add_line(0, depth, 0, 0)) {
    result.error = "cannot create footprint plan";
    return result;
  }
  HouseLevel level;
  level.plan = plan;
  level.height = wall_height;
  level.wall_thickness = wall_thickness;
  const HouseWalls walls = build_level_walls(level);
  if (!walls.ok()) {
    result.error = "footprint walls invalid: " + walls.error;
    return result;
  }
  if (polygon_footprint) {
    for (const WindowSpec& window : windows) {
      if (window.wall < 0) {
        result.error = "polygon footprint requires window wall <index>";
        return result;
      }
    }
    for (const DoorSpec& door : doors) {
      if (door.wall < 0) {
        result.error = "polygon footprint requires door wall <index>";
        return result;
      }
    }
  }
  for (const WindowSpec& window : windows) {
    if (window.wall >= static_cast<int>(walls.walls.size())) {
      result.error = "window wall index out of range";
      return result;
    }
  }
  for (const DoorSpec& door : doors) {
    if (door.wall >= static_cast<int>(walls.walls.size())) {
      result.error = "door wall index out of range";
      return result;
    }
  }
  if (storeys > 1) {
    const auto fits_storey = [&](double sill, double height) {
      const double level_index = std::floor(sill / wall_height);
      if (level_index < 0.0 || level_index >= storeys) return false;
      const double relative = sill - level_index * wall_height;
      return relative + height <= wall_height + 1e-6;
    };
    for (const WindowSpec& window : windows) {
      if (!fits_storey(window.sill, window.height)) {
        result.error = "window crosses a storey boundary";
        return result;
      }
    }
    for (const DoorSpec& door : doors) {
      if (!fits_storey(door.sill, door.height)) {
        result.error = "door crosses a storey boundary";
        return result;
      }
    }
  }
  const RoofSegmentSpec* lean_to_segment = nullptr;
  for (const RoofSegmentSpec& segment : roof_segments) {
    if (segment.kind == "lean-to") {
      lean_to_segment = &segment;
      break;
    }
  }
  if (!shed_sides.empty()) {
    if (lean_to_segment == nullptr) {
      result.error = "shed wall requires roof_segment lean-to";
      return result;
    }
    if (shed_sides.size() > 1) {
      result.error = "only one shed wall is supported";
      return result;
    }
    const std::string expected_high =
        lean_to_segment->ridge == "x"
            ? (lean_to_segment->high == "front" ? "front" : "back")
            : (lean_to_segment->high == "left" ? "left" : "right");
    if (shed_sides.front() != expected_high) {
      result.error =
          "shed wall must be on the high side (front/back for ridge x, "
          "left/right for ridge y as chosen by high)";
      return result;
    }
  }
  if (!roof_segments.empty() &&
      (has_roof || has_roof_trim || has_front_gable || !gable_sides.empty() ||
       has_gutters || carport)) {
    result.error =
        "roof_segment cannot be combined with roof/roof_trim/gable/gutters/carport";
    return result;
  }
  for (const PorchSpec& value : stoops) {
    if (polygon_footprint && value.wall < 0) {
      result.error = "polygon footprint requires stoop wall <index>";
      return result;
    }
    if (value.wall >= static_cast<int>(walls.walls.size())) {
      result.error = "stoop wall index out of range";
      return result;
    }
  }
  HouseConceptSettings& settings = result.house.settings;
  settings.wall_color = wall_color;
  settings.roof_color = roof_color;
  settings.trim_color = trim_color;
  settings.plinth_color = plinth_color;
  settings.wall_finish = wall_finish;
  settings.panel_color = panel_color.empty() ? wall_color : panel_color;
  settings.roof_enabled = has_roof && storeys == 1;
  settings.roof_type = roof_type;
  settings.roof_height = roof_rise;
  settings.roof_overhang = roof_overhang;
  settings.view_preset = view_preset;
  settings.plinth_enabled = has_plinth && storeys == 1;
  settings.plinth_height = plinth_height;
  settings.plinth_thickness = 80.0;
  settings.plinth_color = plinth_color;
  settings.chimney_enabled = false;
  settings.material_assignments = material_assignments;
  if (!scene_objects.empty()) {
    if (!photo_brief) photo_brief = HousePhotoBrief{};
    photo_brief->objects = scene_objects;
  }
  settings.photo_brief = photo_brief;

  const auto add_wall_object = [&](const std::string& type, const std::string& side,
                                   double offset, double object_width,
                                   double object_height, double object_sill,
                                   const std::string& label,
                                   const std::map<std::string, std::string>& overrides = {},
                                   int explicit_wall = -1) {
    const int wall = explicit_wall >= 0
                         ? explicit_wall
                         : wall_index_for_side(walls, side, width, depth);
    if (wall < 0 || wall >= static_cast<int>(walls.walls.size())) return false;
    HousePlanObject object;
    object.type_id = type;
    object.wall = wall;
    object.offset = offset;
    object.width = object_width;
    object.height = object_height;
    object.sill = object_sill;
    object.label = label;
    object.parameter_overrides = overrides;
    if (!valid_house_plan_object(object)) return false;
    level.objects.push_back(std::move(object));
    return true;
  };
  const auto add_floor_object = [&](const std::string& type, double x, double y,
                                    double object_width, double object_depth,
                                    double object_height, double object_sill,
                                    const std::string& label,
                                    const std::map<std::string, std::string>& overrides = {}) {
    HousePlanObject object;
    object.type_id = type;
    object.wall = -1;
    object.x = x;
    object.y = y;
    object.width = object_width;
    object.height = object_height;
    object.depth = object_depth;
    object.sill = object_sill;
    object.label = label;
    object.parameter_overrides = overrides;
    if (!valid_house_plan_object(object)) return false;
    level.objects.push_back(std::move(object));
    return true;
  };
  for (const WindowSpec& window : windows) {
    const auto overrides = std::map<std::string, std::string>{
        {"columns", parameter_text(window.columns)},
        {"rows", parameter_text(window.rows)},
        {"frame_width", parameter_text(window.frame)}};
    const char* window_type = window.arched ? "window_arch" : "window";
    const char* trim_type =
        window.arched ? "window_trim_arch" : "window_trim";
    const char* glazing_type = window.arched ? "glazing_arch" : "glazing";
    if (!add_wall_object(window_type, window.side, window.offset,
                         window.width, window.height, window.sill, "Окно",
                         overrides, window.wall) ||
        !add_wall_object(trim_type, window.side, window.offset - 50.0,
                         window.width + 100.0, window.height + 100.0,
                         window.sill - 50.0, "Наличник", {}, window.wall) ||
        !add_wall_object("window_sill", window.side, window.offset - 50.0,
                         window.width + 100.0, 100.0, window.sill - 50.0,
                         "Подоконник", {}, window.wall)) {
      result.error = "cannot place window object";
      return result;
    }
    if (!add_wall_object(
            glazing_type, window.side, window.offset, window.width,
            window.height, window.sill, "Стеклопакет",
            {{"glazing_layers", parameter_text(window.layers)}}, window.wall)) {
      result.error = "cannot place window object";
      return result;
    }
    if (window.curtain) {
      // The white curtain is inset from the frame: a narrow strip of real
      // glass remains visible around it, which gives the window depth and a
      // sky reflection instead of a flat white panel.
      const double border = window.frame + 80.0;
      const double curtain_width = window.width - 2.0 * border;
      const double curtain_height = window.height - 2.0 * border;
      if (curtain_width > 0.0 && curtain_height > 0.0) {
        if (!add_wall_object("window_curtain", window.side,
                             window.offset + border, curtain_width,
                             curtain_height, window.sill + border,
                             "Занавески", {{"depth", "60"}})) {
          result.error = "cannot place window curtain";
          return result;
        }
      }
    }
  }
  for (const DoorSpec& door : doors) {
    if (!add_wall_object("entry_door", door.side, door.offset, door.width,
                         door.height, door.sill, "Дверь", {}, door.wall)) {
      result.error = "cannot place door object";
      return result;
    }
    if (door.arched &&
        !add_wall_object("window_arch", door.side, door.offset, door.width,
                         door.height, door.sill, "Арочная голова двери", {},
                         door.wall)) {
      result.error = "cannot place arched door head";
      return result;
    }
  }
  double roof_drop = 0.0;
  if (has_roof) {
    if (roof_ridge == "x") {
      if (carport) {
        result.error = "carport continuation requires ridge y";
        return result;
      }
      if (!add_floor_object(
              "roof_gable_x", width / 2.0, depth / 2.0,
              width + 2.0 * roof_overhang, depth + 2.0 * roof_overhang,
              roof_rise, wall_height, "Двускатная кровля",
              {{"width", parameter_text(width)},
               {"depth", parameter_text(depth)},
               {"height", parameter_text(roof_rise)},
               {"overhang", parameter_text(roof_overhang)},
               {"thickness", parameter_text(roof_thickness)}})) {
        result.error = "cannot place roof object";
        return result;
      }
    } else if (carport && !carport->separate) {
      const double ridge_half = width / 2.0 + roof_center;
      if (ridge_half <= 0.0) {
        result.error = "roof center leaves no left slope";
        return result;
      }
      roof_drop = roof_rise * carport->width / ridge_half;
      if (roof_drop >= wall_height) {
        result.error = "roof drop exceeds wall height";
        return result;
      }
      if (!add_floor_object(
              "roof_gable_carport",
              (width + roof_overhang - carport->width) / 2.0, depth / 2.0,
              carport->width + width + roof_overhang,
              depth + 2.0 * roof_overhang,
              roof_drop + roof_rise + roof_thickness,
              wall_height - roof_drop, "Кровля с навесом",
              {{"width", parameter_text(width)},
               {"depth", parameter_text(depth)},
               {"height", parameter_text(roof_rise)},
               {"overhang", parameter_text(roof_overhang)},
               {"center", parameter_text(roof_center)},
               {"thickness", parameter_text(roof_thickness)},
               {"carport_width", parameter_text(carport->width)}})) {
        result.error = "cannot place combined roof object";
        return result;
      }
    } else if (!add_floor_object(
                   "roof_gable_y", width / 2.0, depth / 2.0,
                   width + 2.0 * roof_overhang, depth + 2.0 * roof_overhang,
                   roof_rise, wall_height, "Двускатная кровля",
                   {{"width", parameter_text(width)},
                    {"depth", parameter_text(depth)},
                    {"height", parameter_text(roof_rise)},
                    {"overhang", parameter_text(roof_overhang)},
                    {"thickness", parameter_text(roof_thickness)}})) {
      result.error = "cannot place roof object";
      return result;
    }
  }
  for (const RoofSegmentSpec& segment : roof_segments) {
    const double full_width = segment.width + 2.0 * segment.overhang;
    const double full_depth = segment.depth + 2.0 * segment.overhang;
    if (segment.kind == "hip") {
      if (!add_floor_object(
              "roof", segment.x, segment.y, full_width, full_depth,
              segment.rise, wall_height, "Кровля",
              {{"width", parameter_text(full_width)},
               {"depth", parameter_text(full_depth)},
               {"height", parameter_text(segment.rise)}})) {
        result.error = "cannot place roof segment";
        return result;
      }
    } else if (segment.kind == "gable") {
      const std::string type =
          segment.ridge == "x" ? "roof_gable_x" : "roof_gable_y";
      if (!add_floor_object(
              type, segment.x, segment.y, full_width, full_depth,
              segment.rise, wall_height, "Кровля",
              {{"width", parameter_text(segment.width)},
               {"depth", parameter_text(segment.depth)},
               {"height", parameter_text(segment.rise)},
               {"overhang", parameter_text(segment.overhang)},
               {"thickness", parameter_text(segment.thickness)}})) {
        result.error = "cannot place roof segment";
        return result;
      }
    } else {
      if (segment.ridge == "x") {
        if (!add_floor_object(
                segment.high == "front" ? "roof_lean_to_x_flip"
                                        : "roof_lean_to_x",
                segment.x, segment.y,
                segment.width + 2.0 * segment.overhang, segment.depth,
                segment.rise, wall_height, "Кровля",
                {{"width", parameter_text(segment.depth)},
                 {"depth", parameter_text(segment.width)},
                 {"rise", parameter_text(segment.rise)},
                 {"overhang", parameter_text(segment.overhang)},
                 {"thickness", parameter_text(segment.thickness)}})) {
          result.error = "cannot place roof segment";
          return result;
        }
      } else if (!add_floor_object(
                     segment.high == "left" ? "roof_lean_to_flip"
                                            : "roof_lean_to",
                     segment.x, segment.y, segment.width,
                     segment.depth + 2.0 * segment.overhang, segment.rise,
                     wall_height, "Кровля",
                     {{"width", parameter_text(segment.width)},
                      {"depth", parameter_text(segment.depth)},
                      {"rise", parameter_text(segment.rise)},
                      {"overhang", parameter_text(segment.overhang)},
                      {"thickness", parameter_text(segment.thickness)}})) {
        result.error = "cannot place roof segment";
        return result;
      }
    }
    for (const std::string& side : segment.gable_walls) {
      if (segment.ridge == "x") {
        const double gx = side == "left" ? segment.x - segment.width / 2.0
                                         : segment.x + segment.width / 2.0;
        if (!add_floor_object(
                "gable_segment_wall_x", gx, segment.y, 100.0, segment.depth,
                segment.rise, wall_height, "Фронтон сегмента",
                {{"width", parameter_text(segment.depth)},
                 {"height", parameter_text(segment.rise)},
                 {"thickness", parameter_text(100.0)}})) {
          result.error = "cannot place roof segment gable wall";
          return result;
        }
      } else {
        const double gy = side == "front" ? segment.y - segment.depth / 2.0
                                          : segment.y + segment.depth / 2.0;
        if (!add_floor_object(
                "gable_segment_wall_y", segment.x, gy, segment.width, 100.0,
                segment.rise, wall_height, "Фронтон сегмента",
                {{"width", parameter_text(segment.width)},
                 {"height", parameter_text(segment.rise)},
                 {"thickness", parameter_text(100.0)}})) {
          result.error = "cannot place roof segment gable wall";
          return result;
        }
      }
    }
    for (const std::string& side : segment.gable_wall_sides) {
      const bool along_x = segment.ridge == "y";
      const double plane = along_x
                               ? segment.y +
                                     (side == "front" ? -segment.depth / 2.0
                                                      : segment.depth / 2.0)
                               : segment.x +
                                     (side == "left" ? -segment.width / 2.0
                                                     : segment.width / 2.0);
      if (segment.kind == "lean-to") {
        const double roof_low =
            along_x ? segment.x - segment.width / 2.0
                    : segment.y - segment.depth / 2.0;
        const double roof_span = along_x ? segment.width : segment.depth;
        const bool high_positive =
            along_x ? segment.high != "left" : segment.high != "front";
        for (std::size_t wall_index = 0; wall_index < walls.walls.size();
             ++wall_index) {
          const PlanWall& wall = walls.walls[wall_index];
          double length = 0.0;
          double direction = 1.0;
          if (along_x) {
            if (std::abs(wall.start.y - plane) > 1e-6 ||
                std::abs(wall.end.y - plane) > 1e-6)
              continue;
            const double dx = wall.end.x - wall.start.x;
            const double dy = wall.end.y - wall.start.y;
            if (std::abs(dy) > 1e-6 || std::abs(dx) < 1e-6) continue;
            length = std::abs(dx);
            direction = dx > 0 ? 1.0 : -1.0;
          } else {
            if (std::abs(wall.start.x - plane) > 1e-6 ||
                std::abs(wall.end.x - plane) > 1e-6)
              continue;
            const double dx = wall.end.x - wall.start.x;
            const double dy = wall.end.y - wall.start.y;
            if (std::abs(dx) > 1e-6 || std::abs(dy) < 1e-6) continue;
            length = std::abs(dy);
            direction = dy > 0 ? 1.0 : -1.0;
          }
          const double roof_high = roof_low + roof_span;
          const double low_local =
              ((along_x ? wall.start.x : wall.start.y) - roof_low) / direction;
          const double high_local = (roof_high -
                                     (along_x ? wall.start.x : wall.start.y)) /
                                    direction;
          const double lo = std::max(0.0, std::min(low_local, high_local));
          const double hi = std::min(length, std::max(low_local, high_local));
          if (hi - lo < 1e-3) continue;
          const auto top_at = [&](double local) {
            const double world = (along_x ? wall.start.x : wall.start.y) +
                                 direction * local;
            const double t = (world - roof_low) / roof_span;
            return std::clamp(
                segment.rise * (high_positive ? t : 1.0 - t), 0.0,
                segment.rise);
          };
          const double top_lo = top_at(lo);
          const double top_hi = top_at(hi);
          const double height = std::max(top_lo, top_hi);
          if (height < 1e-3) continue;
          std::vector<Position> polygon = {
              Position{lo, 0.0}, Position{hi, 0.0}, Position{hi, top_hi}};
          if (top_lo > 1e-3) polygon.push_back(Position{lo, top_lo});
          std::ostringstream script;
          script << "linear_extrude(height=100) polygon([";
          for (const Position& point : polygon) {
            script << "[" << parameter_text(point.x) << ","
                   << parameter_text(point.y) << "],";
          }
          script << "]);";
          HousePlanObject object;
          object.type_id = "gable_segment_infill";
          object.wall = static_cast<int>(wall_index);
          object.offset = lo;
          object.width = hi - lo;
          object.height = height;
          object.sill = wall_height;
          object.label = "Подскатная стена сегмента";
          object.script = script.str();
          if (!valid_house_plan_object(object)) {
            result.error = "cannot place lean-to wall infill";
            return result;
          }
          level.objects.push_back(std::move(object));
        }
        continue;
      }
      for (std::size_t wall_index = 0; wall_index < walls.walls.size();
           ++wall_index) {
        const PlanWall& wall = walls.walls[wall_index];
        double length = 0.0;
        double direction = 1.0;
        std::vector<Position> triangle;
        if (along_x) {
          if (std::abs(wall.start.y - plane) > 1e-6 ||
              std::abs(wall.end.y - plane) > 1e-6)
            continue;
          const double dx = wall.end.x - wall.start.x;
          const double dy = wall.end.y - wall.start.y;
          if (std::abs(dy) > 1e-6 || std::abs(dx) < 1e-6) continue;
          length = std::abs(dx);
          direction = dx > 0 ? 1.0 : -1.0;
          const double x0 = segment.x - segment.width / 2.0;
          const double x1 = segment.x + segment.width / 2.0;
          const double lx0 = (x0 - wall.start.x) / direction;
          const double lx1 = (x1 - wall.start.x) / direction;
          const double apex = (segment.x - wall.start.x) / direction;
          triangle = {Position{lx0, 0.0}, Position{lx1, 0.0},
                      Position{apex, segment.rise}};
        } else {
          if (std::abs(wall.start.x - plane) > 1e-6 ||
              std::abs(wall.end.x - plane) > 1e-6)
            continue;
          const double dx = wall.end.x - wall.start.x;
          const double dy = wall.end.y - wall.start.y;
          if (std::abs(dx) > 1e-6 || std::abs(dy) < 1e-6) continue;
          length = std::abs(dy);
          direction = dy > 0 ? 1.0 : -1.0;
          const double y0 = segment.y - segment.depth / 2.0;
          const double y1 = segment.y + segment.depth / 2.0;
          const double ly0 = (y0 - wall.start.y) / direction;
          const double ly1 = (y1 - wall.start.y) / direction;
          const double apex = (segment.y - wall.start.y) / direction;
          triangle = {Position{ly0, 0.0}, Position{ly1, 0.0},
                      Position{apex, segment.rise}};
        }
        const std::vector<Position> clipped =
            clip_polygon_x(triangle, 0.0, length);
        if (clipped.size() < 3) continue;
        double min_x = clipped.front().x, max_x = clipped.front().x;
        double min_y = clipped.front().y, max_y = clipped.front().y;
        double area = 0.0;
        for (std::size_t index = 0; index < clipped.size(); ++index) {
          const Position& a = clipped[index];
          const Position& b = clipped[(index + 1) % clipped.size()];
          min_x = std::min(min_x, a.x);
          max_x = std::max(max_x, a.x);
          min_y = std::min(min_y, a.y);
          max_y = std::max(max_y, a.y);
          area += a.x * b.y - b.x * a.y;
        }
        if (std::abs(area) < 1e-3 || max_y - min_y < 1e-3 ||
            max_x - min_x < 1e-3 || min_y > 1e-3)
          continue;
        std::ostringstream script;
        script << "linear_extrude(height=100) polygon([";
        for (const Position& point : clipped) {
          script << "[" << parameter_text(point.x) << ","
                 << parameter_text(point.y) << "],";
        }
        script << "]);";
        HousePlanObject object;
        object.type_id = "gable_segment_infill";
        object.wall = static_cast<int>(wall_index);
        object.offset = min_x;
        object.width = max_x - min_x;
        object.height = max_y - min_y;
        object.sill = wall_height;
        object.label = "Фронтон сегмента";
        object.script = script.str();
        if (!valid_house_plan_object(object)) {
          result.error = "cannot place roof segment gable wall infill";
          return result;
        }
        level.objects.push_back(std::move(object));
      }
    }
  }
  if (!shed_sides.empty()) {
    const double shed_rise = lean_to_segment ? lean_to_segment->rise : 0.0;
    for (const std::string& side : shed_sides) {
      const bool across_depth = side == "right" || side == "left";
      const double span = across_depth ? depth : width;
      const bool flush = std::find(shed_flush_sides.begin(),
                                   shed_flush_sides.end(),
                                   side) != shed_flush_sides.end();
      if (!add_wall_object(flush ? "shed_infill_flush" : "shed_infill",
                           side, 0.0, span, shed_rise, wall_height,
                           "Высокая стена крыши")) {
        result.error = "cannot place shed wall";
        return result;
      }
    }
  }
  if (has_roof_trim) {
    if (!has_roof) {
      result.error = "roof_trim requires a roof";
      return result;
    }
    if (roof_ridge != "y") {
      result.error = "roof_trim requires ridge y";
      return result;
    }
    if (carport && !carport->separate) {
      // The trim follows the asymmetric combined roof: the left eave is the
      // carport eave, the ridge is offset by center, and the band is lowered
      // by the carport drop plus its own drop.
      const double trim_width = carport->width + width + roof_overhang +
                                2.0 * kRoofTrimProtrusion;
      const double trim_depth =
          depth + 2.0 * roof_overhang + 2.0 * kRoofTrimProtrusion;
      const double trim_height =
          roof_drop + roof_rise + roof_thickness + kCombinedRoofTrimDrop;
      const double trim_sill =
          wall_height - roof_drop - kCombinedRoofTrimDrop + 20.0;
      if (!add_floor_object(
              "roof_trim_gable_carport",
              (width + roof_overhang - carport->width) / 2.0, depth / 2.0,
              trim_width, trim_depth, trim_height, trim_sill, "Трим кровли",
              {{"width", parameter_text(width)},
               {"depth", parameter_text(depth)},
               {"height", parameter_text(roof_rise)},
               {"overhang", parameter_text(roof_overhang)},
               {"center", parameter_text(roof_center)},
               {"thickness", parameter_text(roof_thickness)},
               {"carport_width", parameter_text(carport->width)},
               {"drop", parameter_text(kCombinedRoofTrimDrop)},
               {"board", parameter_text(kRoofTrimBoard)},
               {"protrusion", parameter_text(kRoofTrimProtrusion)},
               {"soffit", parameter_text(kRoofTrimSoffit)}})) {
        result.error = "cannot place roof trim object";
        return result;
      }
    } else {
      const double trim_scale = roof_rise / (roof_rise + roof_thickness);
      const double trim_height = roof_rise + kRoofTrimDrop * trim_scale;
      const double trim_sill = wall_height - kRoofTrimDrop * trim_scale;
      if (!add_floor_object(
              "roof_trim_gable_y", width / 2.0, depth / 2.0,
              width + 2.0 * roof_overhang + 2.0 * kRoofTrimProtrusion,
              depth + 2.0 * roof_overhang + 2.0 * kRoofTrimProtrusion,
              trim_height, trim_sill, "Трим кровли",
              {{"width", parameter_text(width)},
               {"depth", parameter_text(depth)},
               {"height", parameter_text(roof_rise)},
               {"overhang", parameter_text(roof_overhang)},
               {"thickness", parameter_text(roof_thickness)},
               {"drop", parameter_text(kRoofTrimDrop)},
               {"board", parameter_text(kRoofTrimBoard)},
               {"protrusion", parameter_text(kRoofTrimProtrusion)},
               {"soffit", parameter_text(kRoofTrimSoffit)}})) {
        result.error = "cannot place roof trim object";
        return result;
      }
    }
  }
  if (has_front_gable) {
    if (!has_roof ||
        !add_floor_object(
            "gable_panel", width / 2.0, -wall_thickness / 2.0 - 50.0, width,
            100.0, roof_rise, wall_height, "Фронтон",
            {{"width", parameter_text(width)},
             {"height", parameter_text(roof_rise)},
             {"center", parameter_text(roof_center)}})) {
      result.error = "cannot place gable panel";
      return result;
    }
    if (!add_floor_object(
            "gable_band", width / 2.0, -wall_thickness / 2.0 - 60.0, width,
            120.0, 80.0, wall_height - 40.0, "Пояс фронтона")) {
      result.error = "cannot place gable band";
      return result;
    }
  }
  if (!gable_sides.empty() && !has_roof) {
    result.error = "gable requires a roof";
    return result;
  }
  for (const std::string& side : gable_sides) {
    const bool across_depth = side == "right" || side == "left";
    const double span = across_depth ? depth : width;
    const bool flush = std::find(gable_flush_sides.begin(),
                                 gable_flush_sides.end(),
                                 side) != gable_flush_sides.end();
    if (!add_wall_object(flush ? "gable_infill_flush" : "gable_infill",
                         side, 0.0, span, roof_rise, wall_height,
                         "Фронтон")) {
      result.error = "cannot place gable panel";
      return result;
    }
  }
  if (has_plinth) {
    if (polygon_footprint) {
      double area = 0.0;
      for (std::size_t index = 0; index < polygon.size(); ++index) {
        const Position& a = polygon[index];
        const Position& b = polygon[(index + 1) % polygon.size()];
        area += a.x * b.y - b.x * a.y;
      }
      const bool ccw = area > 0.0;
      for (const PlanWall& wall : walls.walls) {
        const double dx = wall.end.x - wall.start.x;
        const double dy = wall.end.y - wall.start.y;
        const double length = std::hypot(dx, dy);
        if (length <= 1e-6) continue;
        const double tx = dx / length, ty = dy / length;
        const double nx = ccw ? ty : -ty;
        const double ny = ccw ? -tx : tx;
        const double band = wall_thickness;
        const double cx = (wall.start.x + wall.end.x) / 2.0 + nx * band / 2.0;
        const double cy = (wall.start.y + wall.end.y) / 2.0 + ny * band / 2.0;
        const bool horizontal = std::abs(tx) > 0.5;
        const double object_width = horizontal ? length + wall_thickness : band;
        const double object_depth = horizontal ? band : length + wall_thickness;
        if (!add_floor_object("plinth", cx, cy, object_width, object_depth,
                              plinth_height, -plinth_height, "Цоколь")) {
          result.error = "cannot place polygon plinth";
          return result;
        }
      }
    } else if (!add_floor_object(
                   "plinth", width / 2.0, depth / 2.0, width + wall_thickness,
                   depth + wall_thickness, plinth_height, -plinth_height,
                   "Цоколь")) {
      result.error = "cannot place plinth object";
      return result;
    }
  }
  const double ground = has_plinth ? -plinth_height : 0.0;
  if (paving) {
    const double margin = paving->margin;
    const double thickness = paving->thickness;
    if (!add_floor_object(
            "paving", width / 2.0, depth / 2.0, width + 2.0 * margin,
            depth + 2.0 * margin, thickness, ground - thickness, "Отмостка",
            {{"width", parameter_text(width + 2.0 * margin)},
             {"depth", parameter_text(depth + 2.0 * margin)},
             {"height", parameter_text(thickness)}})) {
      result.error = "cannot place paving object";
      return result;
    }
  }
  if (has_quoins) {
    std::vector<Position> corners;
    if (polygon_footprint) {
      corners = polygon;
    } else {
      corners = {Position{0, 0}, Position{width, 0}, Position{width, depth},
                 Position{0, depth}};
    }
    for (const Position& corner : corners) {
      if (!add_floor_object("column", corner.x, corner.y, quoin_size, quoin_size,
                            wall_height, 0.0, "Угловой пилястр")) {
        result.error = "cannot place quoin";
        return result;
      }
    }
  }
  for (const PorchSpec& value : stoops) {
    if (!(value.top > ground)) {
      result.error = "stoop top must be above ground";
      return result;
    }
    if (value.wall < 0) {
      if (value.offset + value.width > width + 1e-6) {
        result.error = "stoop exceeds the front wall";
        return result;
      }
      if (!add_floor_object(
              "porch_deck", value.offset + value.width / 2.0,
              -value.depth / 2.0, value.width, value.depth, value.thickness,
              value.top - value.thickness, "Площадка крыльца",
              {{"width", parameter_text(value.width)},
               {"depth", parameter_text(value.depth)},
               {"height", parameter_text(value.thickness)}})) {
        result.error = "cannot place stoop deck";
        return result;
      }
      if (value.steps > 0) {
        const double rise = (value.top - ground) / (value.steps + 1);
        for (int index = 0; index < value.steps; ++index) {
          const double step_top = value.top - rise * (index + 1);
          const double step_height = step_top - ground;
          if (!add_floor_object(
                  "porch_step", value.offset + value.width / 2.0,
                  -value.depth - kPorchStepRun / 2.0 - index * kPorchStepRun,
                  value.width, kPorchStepRun, step_height, ground,
                  "Ступень крыльца",
                  {{"width", parameter_text(value.width)},
                   {"depth", parameter_text(kPorchStepRun)},
                   {"height", parameter_text(step_height)}})) {
            result.error = "cannot place stoop step";
            return result;
          }
        }
      }
    } else {
      const PlanWall& wall = walls.walls[value.wall];
      const double dx = wall.end.x - wall.start.x;
      const double dy = wall.end.y - wall.start.y;
      const double length = std::hypot(dx, dy);
      if (length <= 1e-6 || value.offset + value.width > length + 1e-6) {
        result.error = "stoop exceeds the wall";
        return result;
      }
      double area = 0.0;
      if (polygon_footprint) {
        for (std::size_t index = 0; index < polygon.size(); ++index) {
          const Position& a = polygon[index];
          const Position& b = polygon[(index + 1) % polygon.size()];
          area += a.x * b.y - b.x * a.y;
        }
      } else {
        area = width * depth;
      }
      const bool ccw = area > 0.0;
      const double tx = dx / length, ty = dy / length;
      const double ox = ccw ? ty : -ty;
      const double oy = ccw ? -tx : tx;
      const bool horizontal = std::abs(tx) > 0.5;
      const auto point_at = [&](double along, double out) {
        return Position{wall.start.x + tx * along + ox * out,
                        wall.start.y + ty * along + oy * out};
      };
      const double deck_width = horizontal ? value.width : value.depth;
      const double deck_depth = horizontal ? value.depth : value.width;
      const Position deck = point_at(value.offset + value.width / 2.0,
                                      value.depth / 2.0);
      if (!add_floor_object(
              "porch_deck", deck.x, deck.y, deck_width, deck_depth,
              value.thickness, value.top - value.thickness,
              "Площадка крыльца",
              {{"width", parameter_text(deck_width)},
               {"depth", parameter_text(deck_depth)},
               {"height", parameter_text(value.thickness)}})) {
        result.error = "cannot place stoop deck";
        return result;
      }
      if (value.steps > 0) {
        const double rise = (value.top - ground) / (value.steps + 1);
        for (int index = 0; index < value.steps; ++index) {
          const Position center = point_at(
              value.offset + value.width / 2.0,
              value.depth + kPorchStepRun / 2.0 + index * kPorchStepRun);
          const double step_top = value.top - rise * (index + 1);
          const double step_height = step_top - ground;
          const double step_width = horizontal ? value.width : kPorchStepRun;
          const double step_depth = horizontal ? kPorchStepRun : value.width;
          if (!add_floor_object(
                  "porch_step", center.x, center.y, step_width, step_depth,
                  step_height, ground, "Ступень крыльца",
                  {{"width", parameter_text(step_width)},
                   {"depth", parameter_text(step_depth)},
                   {"height", parameter_text(step_height)}})) {
            result.error = "cannot place stoop step";
            return result;
          }
        }
      }
    }
  }
  for (const PorchSpec& value : porches) {
    if (value.wall >= 0) {
      if (value.wall >= static_cast<int>(walls.walls.size())) {
        result.error = "porch wall index out of range";
        return result;
      }
      const PlanWall& wall = walls.walls[value.wall];
      const double dx = wall.end.x - wall.start.x;
      const double dy = wall.end.y - wall.start.y;
      if (std::abs(dy) > 1e-6) {
        if (value.roof != "none" && value.roof != "shed_x") {
          result.error = "side porch requires roof none or shed_x";
          return result;
        }
        if (value.roof == "shed_x" && std::abs(dx) > 1e-6) {
          result.error = "side porch roof requires a vertical wall";
          return result;
        }
        const double length = std::hypot(dx, dy);
        if (length <= 1e-6 || value.offset + value.width > length + 1e-6) {
          result.error = "porch exceeds the wall";
          return result;
        }
        if (!(value.top > ground)) {
          result.error = "porch top must be above ground";
          return result;
        }
        double area = 0.0;
        if (polygon_footprint) {
          for (std::size_t index = 0; index < polygon.size(); ++index) {
            const Position& a = polygon[index];
            const Position& b = polygon[(index + 1) % polygon.size()];
            area += a.x * b.y - b.x * a.y;
          }
        } else {
          area = width * depth;
        }
        const bool ccw = area > 0.0;
        const double tx = dx / length, ty = dy / length;
        const double ox = ccw ? ty : -ty;
        const double oy = ccw ? -tx : tx;
        const auto point_at = [&](double along, double out) {
          return Position{wall.start.x + tx * along + ox * out,
                          wall.start.y + ty * along + oy * out};
        };
        const Position deck =
            point_at(value.offset + value.width / 2.0, value.depth / 2.0);
        if (!add_floor_object(
                "porch_deck", deck.x, deck.y, value.depth, value.width,
                value.thickness, value.top - value.thickness,
                "Площадка бокового крыльца",
                {{"width", parameter_text(value.depth)},
                 {"depth", parameter_text(value.width)},
                 {"height", parameter_text(value.thickness)}})) {
          result.error = "cannot place side porch deck";
          return result;
        }
        const int column_count = value.columns > 0 ? value.columns : 2;
        const double first_along =
            value.offset + kPorchInset + kPorchColumnSize / 2.0;
        const double last_along = value.offset + value.width - kPorchInset -
                                  kPorchColumnSize / 2.0;
        if (!value.brackets) {
          const double columns_out =
              value.depth - kPorchInset - kPorchColumnSize / 2.0;
          for (int index = 0; index < column_count; ++index) {
            const double t = column_count == 1
                                 ? 0.5
                                 : static_cast<double>(index) /
                                       static_cast<double>(column_count - 1);
            const double along = first_along + (last_along - first_along) * t;
            const Position column = point_at(along, columns_out);
            if (!add_floor_object(
                    "porch_column", column.x, column.y, kPorchColumnSize,
                    kPorchColumnSize, value.column_height, value.top,
                    "Колонна бокового крыльца",
                    {{"width", parameter_text(kPorchColumnSize)},
                     {"depth", parameter_text(kPorchColumnSize)},
                     {"height", parameter_text(value.column_height)}})) {
              result.error = "cannot place side porch column";
              return result;
            }
          }
        }
        if (value.railing) {
          const double rail_length = value.depth - 2.0 * kPorchInset;
          if (!positive(rail_length)) {
            result.error = "porch railing requires a deeper porch";
            return result;
          }
          const double rail_along[2] = {
              value.offset + kPorchInset,
              value.offset + value.width - kPorchInset};
          const double rail_out = value.depth / 2.0 - kPorchInset;
          for (const double along : rail_along) {
            const Position railing = point_at(along, rail_out);
            if (!add_floor_object(
                    "porch_railing_x", railing.x, railing.y, rail_length,
                    kPorchRailingThickness, kPorchRailingHeight, value.top,
                    "Перила бокового крыльца",
                    {{"length", parameter_text(rail_length)},
                     {"height", parameter_text(kPorchRailingHeight)},
                     {"thickness", parameter_text(kPorchRailingThickness)},
                     {"post_width", parameter_text(kPorchRailingPost)},
                     {"rail_height", parameter_text(kPorchRailingRail)}})) {
              result.error = "cannot place side porch railing";
              return result;
            }
          }
        }
        if (value.steps > 0) {
          const double step_width =
              value.steps_width > 0.0 ? value.steps_width : value.width;
          double step_center = value.offset + value.width / 2.0;
          if (value.steps_side == "left")
            step_center = value.offset + step_width / 2.0;
          else if (value.steps_side == "right")
            step_center = value.offset + value.width - step_width / 2.0;
          const double rise = (value.top - ground) / (value.steps + 1);
          for (int index = 0; index < value.steps; ++index) {
            const Position step = point_at(
                step_center,
                value.depth + kPorchStepRun / 2.0 + index * kPorchStepRun);
            const double step_top = value.top - rise * (index + 1);
            const double step_height = step_top - ground;
            if (!add_floor_object(
                    "porch_step", step.x, step.y, kPorchStepRun, step_width,
                    step_height, ground, "Ступень бокового крыльца",
                    {{"width", parameter_text(kPorchStepRun)},
                     {"depth", parameter_text(step_width)},
                     {"height", parameter_text(step_height)}})) {
              result.error = "cannot place side porch step";
              return result;
            }
          }
        }
        if (value.roof == "shed_x") {
          const double side_overhang = value.roof_overhang >= 0.0
                                           ? value.roof_overhang
                                           : kPorchCanopyOverhang;
          const double side_rise =
              value.roof_rise > 0.0 ? value.roof_rise : value.depth / 5.0;
          const double side_width = value.depth + side_overhang;
          const double side_depth = value.width + 2.0 * side_overhang;
          const double side_eave = value.top + value.column_height;
          const Position roof_center = point_at(
              value.offset + value.width / 2.0, side_width / 2.0);
          const char* roof_type =
              ox > 0.0 ? "side_roof_shed_right" : "side_roof_shed_left";
          if (!add_floor_object(
                  roof_type, roof_center.x, roof_center.y, side_width,
                  side_depth, side_rise, side_eave,
                  "Кровля бокового крыльца",
                  {{"width", parameter_text(side_width)},
                   {"depth", parameter_text(side_depth)},
                   {"rise", parameter_text(side_rise)},
                   {"overhang", parameter_text(0.0)},
                   {"thickness", parameter_text(kPorchCanopyThickness)}})) {
            result.error = "cannot place side porch roof";
            return result;
          }
        }
        continue;
      }
    }
    double base_x = 0.0;
    double porch_limit = width;
    if (value.wall >= 0) {
      if (value.wall >= static_cast<int>(walls.walls.size())) {
        result.error = "porch wall index out of range";
        return result;
      }
      const PlanWall& wall = walls.walls[value.wall];
      const double dx = wall.end.x - wall.start.x;
      const double dy = wall.end.y - wall.start.y;
      if (std::abs(dy) > 1e-6 || std::abs(wall.start.y) > 1e-6 ||
          std::abs(wall.end.y) > 1e-6) {
        result.error = "porch wall must be horizontal at y=0";
        return result;
      }
      bool ccw = true;
      if (polygon_footprint) {
        double area = 0.0;
        for (std::size_t index = 0; index < polygon.size(); ++index) {
          const Position& a = polygon[index];
          const Position& b = polygon[(index + 1) % polygon.size()];
          area += a.x * b.y - b.x * a.y;
        }
        ccw = area > 0.0;
      }
      if ((ccw && dx < 0.0) || (!ccw && dx > 0.0)) {
        result.error = "porch wall must face the front at y=0";
        return result;
      }
      base_x = std::min(wall.start.x, wall.end.x);
      porch_limit = std::hypot(dx, dy);
    }
    const double porch_x = base_x + value.offset;
    if (value.offset + value.width > porch_limit + 1e-6) {
      result.error = "porch exceeds the wall";
      return result;
    }
    if (!(value.top > ground)) {
      result.error = "porch top must be above ground";
      return result;
    }
    if (!value.canopy) {
      if (!add_floor_object(
              "porch_deck", porch_x + value.width / 2.0,
              -value.depth / 2.0, value.width, value.depth, value.thickness,
              value.top - value.thickness, "Площадка крыльца",
              {{"width", parameter_text(value.width)},
               {"depth", parameter_text(value.depth)},
               {"height", parameter_text(value.thickness)}})) {
        result.error = "cannot place porch deck";
        return result;
      }
      if (!value.brackets) {
        const int column_count = value.columns > 0 ? value.columns : 2;
        const double first_x =
            porch_x + kPorchInset + kPorchColumnSize / 2.0;
        const double last_x =
            porch_x + value.width - kPorchInset - kPorchColumnSize / 2.0;
        const double column_y =
            -value.depth + kPorchInset + kPorchColumnSize / 2.0;
        for (int index = 0; index < column_count; ++index) {
          const double t = column_count == 1
                               ? 0.5
                               : static_cast<double>(index) /
                                     static_cast<double>(column_count - 1);
          const double column_x = first_x + (last_x - first_x) * t;
          if (!add_floor_object(
                  "porch_column", column_x, column_y, kPorchColumnSize,
                  kPorchColumnSize, value.column_height, value.top,
                  "Колонна крыльца",
                  {{"width", parameter_text(kPorchColumnSize)},
                   {"depth", parameter_text(kPorchColumnSize)},
                   {"height", parameter_text(value.column_height)}})) {
            result.error = "cannot place porch column";
            return result;
          }
        }
      }
    }
    const double eave = value.top + value.column_height;
    if (value.roof != "none") {
      const double canopy_rise =
          value.roof_rise > 0.0 ? value.roof_rise : value.width / 5.0;
      const double canopy_overhang = value.roof_overhang >= 0.0
                                         ? value.roof_overhang
                                         : kPorchCanopyOverhang;
      const double canopy_width = value.width + 2.0 * canopy_overhang;
      const double canopy_depth = value.depth + 2.0 * canopy_overhang;
      const double shed_depth = value.depth + canopy_overhang;
      const bool pitched_shed = value.roof == "shed_x";
      if (value.roof == "gable") {
        if (!add_floor_object(
                "roof_gable_y", porch_x + value.width / 2.0,
                -value.depth / 2.0, canopy_width, canopy_depth, canopy_rise,
                eave, "Кровля крыльца",
                {{"width", parameter_text(value.width)},
                 {"depth", parameter_text(value.depth)},
                 {"height", parameter_text(canopy_rise)},
                 {"overhang", parameter_text(canopy_overhang)},
                 {"thickness", parameter_text(kPorchCanopyThickness)}})) {
          result.error = "cannot place porch canopy";
          return result;
        }
      } else if (value.roof == "shed" || value.roof == "shed_x") {
        const char* shed_roof =
            pitched_shed ? "porch_roof_shed" : "roof_lean_to";
        const double roof_y =
            pitched_shed ? -shed_depth / 2.0 : -value.depth / 2.0;
        const double roof_depth = pitched_shed ? shed_depth : canopy_depth;
        const double roof_width_param =
            pitched_shed ? shed_depth : canopy_width;
        const double roof_depth_param =
            pitched_shed ? canopy_width : canopy_depth;
        const double roof_overhang_param =
            pitched_shed ? 0.0 : canopy_overhang;
        if (!add_floor_object(
                shed_roof, porch_x + value.width / 2.0, roof_y, canopy_width,
                roof_depth, canopy_rise, eave, "Кровля крыльца",
                {{"width", parameter_text(roof_width_param)},
                 {"depth", parameter_text(roof_depth_param)},
                 {"rise", parameter_text(canopy_rise)},
                 {"overhang", parameter_text(roof_overhang_param)},
                 {"thickness", parameter_text(kPorchCanopyThickness)}})) {
          result.error = "cannot place porch canopy";
          return result;
        }
      } else {
        if (!add_floor_object(
                "roof", porch_x + value.width / 2.0,
                -value.depth / 2.0, canopy_width, canopy_depth, canopy_rise,
                eave, "Кровля крыльца",
                {{"width", parameter_text(canopy_width)},
                 {"depth", parameter_text(canopy_depth)},
                 {"height", parameter_text(canopy_rise)}})) {
          result.error = "cannot place porch canopy";
          return result;
        }
      }
      const double canopy_trim_scale =
          canopy_rise / (canopy_rise + kPorchCanopyThickness);
      const double canopy_trim_height =
          canopy_rise + kPorchTrimDrop * canopy_trim_scale;
      const double canopy_trim_sill =
          eave - kPorchTrimDrop * canopy_trim_scale;
      if (value.roof == "gable") {
        if (!add_floor_object(
                "roof_trim_gable_y", porch_x + value.width / 2.0,
                -value.depth / 2.0,
                canopy_width + 2.0 * kPorchTrimProtrusion,
                canopy_depth + 2.0 * kPorchTrimProtrusion, canopy_trim_height,
                canopy_trim_sill, "Трим крыльца",
                {{"width", parameter_text(value.width)},
                 {"depth", parameter_text(value.depth)},
                 {"height", parameter_text(canopy_rise)},
                 {"overhang", parameter_text(canopy_overhang)},
                 {"thickness", parameter_text(kPorchCanopyThickness)},
                 {"drop", parameter_text(kPorchTrimDrop)},
                 {"board", parameter_text(kPorchTrimBoard)},
                 {"protrusion", parameter_text(kPorchTrimProtrusion)},
                 {"soffit", parameter_text(kPorchTrimSoffit)}})) {
          result.error = "cannot place porch roof trim";
          return result;
        }
        if (!add_floor_object(
                "gable_panel", porch_x + value.width / 2.0,
                -(value.depth + canopy_overhang) + 50.0, canopy_width, 100.0,
                canopy_rise, eave, "Фронтон крыльца",
                {{"width", parameter_text(canopy_width)},
                 {"height", parameter_text(canopy_rise)},
                 {"thickness", parameter_text(100.0)},
                 {"center", parameter_text(0.0)}})) {
          result.error = "cannot place porch gable panel";
          return result;
        }
      } else if (value.roof == "shed" || value.roof == "shed_x") {
        const char* shed_trim =
            pitched_shed ? "porch_roof_trim_shed" : "roof_trim_lean_to";
        const double trim_y =
            pitched_shed ? -shed_depth / 2.0 : -value.depth / 2.0;
        const double trim_depth =
            pitched_shed ? shed_depth + 2.0 * kPorchTrimProtrusion
                         : canopy_depth + 2.0 * kPorchTrimProtrusion;
        const double trim_width_param =
            pitched_shed ? shed_depth : canopy_width;
        const double trim_depth_param =
            pitched_shed ? canopy_width : canopy_depth;
        const double trim_overhang_param =
            pitched_shed ? 0.0 : canopy_overhang;
        if (!add_floor_object(
                shed_trim, porch_x + value.width / 2.0, trim_y,
                canopy_width + 2.0 * kPorchTrimProtrusion, trim_depth,
                canopy_trim_height, canopy_trim_sill, "Трим крыльца",
                {{"width", parameter_text(trim_width_param)},
                 {"depth", parameter_text(trim_depth_param)},
                 {"rise", parameter_text(canopy_rise)},
                 {"overhang", parameter_text(trim_overhang_param)},
                 {"thickness", parameter_text(kPorchCanopyThickness)},
                 {"drop", parameter_text(kPorchTrimDrop)},
                 {"board", parameter_text(kPorchTrimBoard)},
                 {"protrusion", parameter_text(kPorchTrimProtrusion)},
                 {"soffit", parameter_text(kPorchTrimSoffit)}})) {
          result.error = "cannot place porch roof trim";
          return result;
        }
      }
    }
    if (value.railing) {
      const double length = value.depth - 2.0 * kPorchInset;
      if (!positive(length)) {
        result.error = "porch railing requires a deeper porch";
        return result;
      }
      const double rail_xs[2] = {porch_x + kPorchInset,
                                 porch_x + value.width - kPorchInset};
      const double rail_y = -value.depth / 2.0 + kPorchInset;
      for (const double rail_x : rail_xs) {
        if (!add_floor_object(
                "porch_railing", rail_x, rail_y, kPorchRailingThickness,
                length, kPorchRailingHeight, value.top, "Перила крыльца",
                {{"length", parameter_text(length)},
                 {"height", parameter_text(kPorchRailingHeight)},
                 {"thickness", parameter_text(kPorchRailingThickness)},
                 {"post_width", parameter_text(kPorchRailingPost)},
                 {"rail_height", parameter_text(kPorchRailingRail)}})) {
          result.error = "cannot place porch railing";
          return result;
        }
      }
      const double front_y = -value.depth + kPorchInset;
      const double start_x = porch_x + kPorchInset;
      const double end_x = porch_x + value.width - kPorchInset;
      std::vector<std::pair<double, double>> runs;
      if (value.steps > 0) {
        const double step_width =
            value.steps_width > 0.0 ? value.steps_width : value.width;
        double step_center = porch_x + value.width / 2.0;
        if (value.steps_side == "left")
          step_center = porch_x + step_width / 2.0;
        else if (value.steps_side == "right")
          step_center = porch_x + value.width - step_width / 2.0;
        const double gap_left = step_center - step_width / 2.0;
        const double gap_right = step_center + step_width / 2.0;
        if (gap_left > start_x + 1e-6)
          runs.emplace_back(start_x, std::min(gap_left, end_x));
        if (gap_right < end_x - 1e-6)
          runs.emplace_back(std::max(gap_right, start_x), end_x);
      } else {
        runs.emplace_back(start_x, end_x);
      }
      for (const auto& run : runs) {
        const double run_length = run.second - run.first;
        if (!(run_length > 1e-6)) continue;
        if (!add_floor_object(
                "porch_railing_x", (run.first + run.second) / 2.0, front_y,
                run_length, kPorchRailingThickness, kPorchRailingHeight,
                value.top, "Передние перила крыльца",
                {{"length", parameter_text(run_length)},
                 {"height", parameter_text(kPorchRailingHeight)},
                 {"thickness", parameter_text(kPorchRailingThickness)},
                 {"post_width", parameter_text(kPorchRailingPost)},
                 {"rail_height", parameter_text(kPorchRailingRail)}})) {
          result.error = "cannot place front porch railing";
          return result;
        }
      }
    }
    if (value.steps > 0) {
      const double step_width =
          value.steps_width > 0.0 ? value.steps_width : value.width;
      double step_center = porch_x + value.width / 2.0;
      if (value.steps_side == "left")
        step_center = porch_x + step_width / 2.0;
      else if (value.steps_side == "right")
        step_center = porch_x + value.width - step_width / 2.0;
      const double rise = (value.top - ground) / (value.steps + 1);
      for (int index = 0; index < value.steps; ++index) {
        const double step_top = value.top - rise * (index + 1);
        const double step_height = step_top - ground;
        if (!add_floor_object(
                "porch_step", step_center,
                -value.depth - kPorchStepRun / 2.0 - index * kPorchStepRun,
                step_width, kPorchStepRun, step_height, ground,
                "Ступень крыльца",
                {{"width", parameter_text(value.width)},
                 {"depth", parameter_text(kPorchStepRun)},
                 {"height", parameter_text(step_height)}})) {
          result.error = "cannot place porch step";
          return result;
        }
      }
    }
  }
  for (const PorchSpec& value : balconies) {
    if (value.offset + value.width > width + 1e-6) {
      result.error = "balcony exceeds the front wall";
      return result;
    }
    if (!add_floor_object(
            "porch_deck", value.offset + value.width / 2.0,
            -value.depth / 2.0, value.width, value.depth, value.thickness,
            value.top - value.thickness, "Балкон",
            {{"width", parameter_text(value.width)},
             {"depth", parameter_text(value.depth)},
             {"height", parameter_text(value.thickness)}})) {
      result.error = "cannot place balcony deck";
      return result;
    }
    if (value.columns > 0) {
      const double column_xs[2] = {
          value.offset + kPorchInset + kPorchColumnSize / 2.0,
          value.offset + value.width - kPorchInset - kPorchColumnSize / 2.0};
      const double column_y =
          -value.depth + kPorchInset + kPorchColumnSize / 2.0;
      const double column_height = value.top - value.thickness;
      for (int index = 0; index < value.columns; ++index) {
        if (!add_floor_object(
                "porch_column", column_xs[index], column_y, kPorchColumnSize,
                kPorchColumnSize, column_height, ground, "Колонна балкона",
                {{"width", parameter_text(kPorchColumnSize)},
                 {"depth", parameter_text(kPorchColumnSize)},
                 {"height", parameter_text(column_height)}})) {
          result.error = "cannot place balcony column";
          return result;
        }
      }
    }
    if (value.railing) {
      const double length = value.depth - 2.0 * kPorchInset;
      if (!positive(length)) {
        result.error = "balcony railing requires a deeper balcony";
        return result;
      }
      const double rail_xs[2] = {value.offset + kPorchInset,
                                 value.offset + value.width - kPorchInset};
      const double rail_y = -value.depth / 2.0 + kPorchInset;
      for (const double rail_x : rail_xs) {
        if (!add_floor_object(
                "porch_railing", rail_x, rail_y, kPorchRailingThickness,
                length, kPorchRailingHeight, value.top, "Перила балкона",
                {{"length", parameter_text(length)},
                 {"height", parameter_text(kPorchRailingHeight)},
                 {"thickness", parameter_text(kPorchRailingThickness)},
                 {"post_width", parameter_text(kPorchRailingPost)},
                 {"rail_height", parameter_text(kPorchRailingRail)}})) {
          result.error = "cannot place balcony railing";
          return result;
        }
      }
      const double front_y = -value.depth + kPorchInset;
      const double start_x = value.offset + kPorchInset;
      const double end_x = value.offset + value.width - kPorchInset;
      if (end_x > start_x + 1e-6) {
        const double run_length = end_x - start_x;
        if (!add_floor_object(
                "porch_railing_x", (start_x + end_x) / 2.0, front_y,
                run_length, kPorchRailingThickness, kPorchRailingHeight,
                value.top, "Передние перила балкона",
                {{"length", parameter_text(run_length)},
                 {"height", parameter_text(kPorchRailingHeight)},
                 {"thickness", parameter_text(kPorchRailingThickness)},
                 {"post_width", parameter_text(kPorchRailingPost)},
                 {"rail_height", parameter_text(kPorchRailingRail)}})) {
          result.error = "cannot place front balcony railing";
          return result;
        }
      }
    }
  }
  if (dormer) {
    const double overhang = 150.0;
    const double full_width = dormer->width + 2.0 * overhang;
    const double full_depth = dormer->depth + 2.0 * overhang;
    if (!add_floor_object(
            "roof_gable_y", dormer->offset + dormer->width / 2.0,
            -dormer->depth / 2.0, full_width, full_depth, dormer->rise,
            dormer->sill, "Кровля слухового окна",
            {{"width", parameter_text(dormer->width)},
             {"depth", parameter_text(dormer->depth)},
             {"height", parameter_text(dormer->rise)},
             {"overhang", parameter_text(overhang)},
             {"thickness", parameter_text(120.0)}}) ||
        !add_floor_object(
            "gable_panel", dormer->offset + dormer->width / 2.0,
            -dormer->depth + 50.0, full_width, 100.0, dormer->rise,
            dormer->sill, "Фронтон слухового окна",
            {{"width", parameter_text(full_width)},
             {"height", parameter_text(dormer->rise)},
             {"thickness", parameter_text(100.0)},
             {"center", parameter_text(0.0)}})) {
      result.error = "cannot place dormer";
      return result;
    }
    const double window_width = dormer->width * 0.36;
    const double window_height = dormer->rise * 0.55;
    const double window_sill = dormer->sill + dormer->rise * 0.08;
    const double window_x = dormer->offset + dormer->width / 2.0;
    const double frame_y = -dormer->depth - 40.0;
    const double glazing_y = -dormer->depth - 60.0;
    if (!add_floor_object(
            "dormer_window", window_x, frame_y, window_width, 80.0,
            window_height, window_sill, "Окно слухового окна",
            {{"width", parameter_text(window_width)},
             {"height", parameter_text(window_height)},
             {"depth", parameter_text(80.0)},
             {"frame_width", parameter_text(60.0)},
             {"bar_width", parameter_text(60.0)}}) ||
        !add_floor_object(
            "dormer_glazing", window_x, glazing_y, window_width, 10.0,
            window_height, window_sill, "Стекло слухового окна",
            {{"width", parameter_text(window_width)},
             {"height", parameter_text(window_height)},
             {"depth", parameter_text(10.0)}})) {
      result.error = "cannot place dormer window";
      return result;
    }
  }
  if (chimney) {
    if (!add_floor_object("chimney", chimney->x, chimney->y, chimney->width,
                          chimney->depth, chimney->height, wall_height,
                          "Труба") ||
        !add_floor_object("chimney_cap", chimney->x, chimney->y,
                          chimney->cap_width, chimney->cap_width,
                          chimney->cap_height, wall_height + chimney->height,
                          "Колпак трубы")) {
      result.error = "cannot place chimney objects";
      return result;
    }
  }
  if (carport) {
    if (!has_roof) {
      result.error = "carport requires a roof";
      return result;
    }
    if (carport->separate) {
      if (!add_floor_object("porch", -carport->width / 2.0,
                            carport->center_y, carport->width,
                            carport->depth, 200.0, -200.0,
                            "Площадка навеса")) {
        result.error = "cannot place carport objects";
        return result;
      }
      if (roof_ridge != "y") {
        result.error = "separate carport requires ridge y roof";
        return result;
      }
      const double roof_width = carport->width + carport->overhang;
      const double roof_depth = carport->depth + 2.0 * carport->overhang;
      const double roof_sill =
          wall_height - carport->rise - carport->thickness;
      if (!add_floor_object(
              "roof_lean_to", -roof_width / 2.0, carport->center_y, roof_width,
              roof_depth, carport->rise + carport->thickness, roof_sill,
              "Кровля навеса",
              {{"width", parameter_text(roof_width)},
               {"depth", parameter_text(carport->depth)},
               {"rise", parameter_text(carport->rise)},
               {"overhang", parameter_text(carport->overhang)},
               {"thickness", parameter_text(carport->thickness)}})) {
        result.error = "cannot place lean-to roof";
        return result;
      }
      const double trim_width = roof_width + kCarportTrimProtrusion;
      const double trim_height =
          carport->rise + carport->thickness + kCarportTrimDrop;
      if (!add_floor_object(
              "roof_trim_lean_to",
              -roof_width / 2.0 - kCarportTrimProtrusion / 2.0,
              carport->center_y, trim_width,
              roof_depth + 2.0 * kCarportTrimProtrusion, trim_height,
              roof_sill - kCarportTrimDrop, "Трим навеса",
              {{"width", parameter_text(roof_width)},
               {"depth", parameter_text(carport->depth)},
               {"rise", parameter_text(carport->rise)},
               {"overhang", parameter_text(carport->overhang)},
               {"thickness", parameter_text(carport->thickness)},
               {"drop", parameter_text(kCarportTrimDrop)},
               {"board", parameter_text(kCarportTrimBoard)},
               {"protrusion", parameter_text(kCarportTrimProtrusion)},
               {"soffit", parameter_text(kCarportTrimSoffit)}})) {
        result.error = "cannot place lean-to roof trim";
        return result;
      }
      const double post_x = -carport->width + kCarportColumnInset;
      const double roof_local_x =
          roof_width - (carport->width - kCarportColumnInset);
      const double column_height =
          roof_sill + roof_local_x / roof_width * carport->rise;
      for (int index = 0; index < carport->columns; ++index) {
        const double t = carport->columns == 1
                             ? 0.5
                             : static_cast<double>(index) /
                                   static_cast<double>(carport->columns - 1);
        const double y = carport->center_y - carport->depth / 2.0 +
                         t * carport->depth;
        if (!add_floor_object("porch_column", post_x, y,
                              kCarportColumnSize, kCarportColumnSize,
                              column_height, 0.0, "Колонна навеса")) {
          result.error = "cannot place carport column";
          return result;
        }
      }
    } else {
      const double floor_top = ground + kCarportFloorThickness;
      if (!add_floor_object("porch", -carport->width / 2.0,
                            carport->center_y, carport->width,
                            carport->depth, kCarportFloorThickness, ground,
                            "Площадка навеса")) {
        result.error = "cannot place carport objects";
        return result;
      }
      const double eave_height = wall_height - roof_drop;
      const double column_x = -carport->width + kCarportColumnInset +
                              kCarportColumnBase / 2.0;
      const double base_top = floor_top + kCarportColumnBaseHeight;
      const double column_height = eave_height - base_top;
      if (!positive(column_height)) {
        result.error = "carport columns are below the roof";
        return result;
      }
      const double y_inset = kCarportColumnInset + kCarportColumnBase / 2.0;
      const double y_span = carport->depth - 2.0 * y_inset;
      if (carport->columns > 1 && !positive(y_span)) {
        result.error = "carport depth is too small for column bases";
        return result;
      }
      for (int index = 0; index < carport->columns; ++index) {
        const double t = carport->columns == 1
                             ? 0.5
                             : static_cast<double>(index) /
                                   static_cast<double>(carport->columns - 1);
        const double y =
            carport->center_y - carport->depth / 2.0 + y_inset +
            t * y_span;
        if (!add_floor_object("column_base", column_x, y,
                              kCarportColumnBase, kCarportColumnBase,
                              kCarportColumnBaseHeight, floor_top,
                              "Тумба колонны") ||
            !add_floor_object("column", column_x, y, kCarportColumnSize,
                              kCarportColumnSize, column_height, base_top,
                              "Колонна навеса")) {
          result.error = "cannot place carport column";
          return result;
        }
      }
    }
  }
  if (has_gutters) {
    if (!has_roof) {
      result.error = "gutters require a roof";
      return result;
    }
    if (carport && carport->separate) {
      result.error = "gutters with separate carport are not supported";
      return result;
    }
    if (roof_ridge == "x") {
      const double carport_width = carport ? carport->width : 0.0;
      const double roof_length = carport_width + width + roof_overhang;
      const double roof_center_x =
          (width + roof_overhang - carport_width) / 2.0;
      if (!add_floor_object("gutter", roof_center_x, -roof_overhang, roof_length,
                            140.0, 100.0, wall_height, "Жёлоб") ||
          !add_floor_object("gutter", roof_center_x, depth + roof_overhang,
                            roof_length, 140.0, 100.0, wall_height, "Жёлоб") ||
          !add_floor_object("downspout", -carport_width, -roof_overhang, 90.0,
                            90.0, wall_height, 0.0, "Водосточная труба") ||
          !add_floor_object("downspout", width + roof_overhang, depth, 90.0,
                            90.0, wall_height, 0.0, "Водосточная труба")) {
        result.error = "cannot place gutters";
        return result;
      }
    } else {
      const double left_eave_x =
          carport ? -carport->width : -roof_overhang;
      const double left_eave_height =
          carport ? wall_height - roof_drop : wall_height;
      double left_downspout_y = 0.0;
      if (carport && !carport->separate) {
        // The left downspout sits at the front carport post line instead of
        // hanging in front of the open carport.
        left_downspout_y = carport->center_y - carport->depth / 2.0 +
                           kCarportColumnInset + kCarportColumnBase / 2.0;
      }
      if (!add_floor_object("gutter_y", left_eave_x, depth / 2.0, 140.0,
                            depth + 2.0 * roof_overhang, 100.0,
                            left_eave_height, "Жёлоб") ||
          !add_floor_object("gutter_y", width + roof_overhang, depth / 2.0,
                            140.0, depth + 2.0 * roof_overhang, 100.0,
                            wall_height, "Жёлоб") ||
          !add_floor_object("downspout", left_eave_x, left_downspout_y, 90.0,
                            90.0, left_eave_height - ground, ground,
                            "Водосточная труба") ||
          !add_floor_object("downspout", width + roof_overhang, depth, 90.0,
                            90.0, wall_height - ground, ground,
                            "Водосточная труба")) {
        result.error = "cannot place gutters";
        return result;
      }
    }
  }
  if (storeys > 1) {
    const auto top_floor = floor_footprints.find(storeys);
    if (top_floor != floor_footprints.end()) {
      const double top_width = top_floor->second.first;
      const double top_depth = top_floor->second.second;
      for (HousePlanObject& object : level.objects) {
        if (object.type_id == "roof_gable_y" ||
            object.type_id == "roof_gable_x") {
          object.x = width / 2.0;
          object.y = depth / 2.0;
          object.width = top_width + 2.0 * roof_overhang;
          object.depth = top_depth + 2.0 * roof_overhang;
          object.parameter_overrides["width"] = parameter_text(top_width);
          object.parameter_overrides["depth"] = parameter_text(top_depth);
        } else if (object.type_id == "roof_trim_gable_y") {
          const auto protrusion = object.parameter_overrides.find("protrusion");
          const double trim_protrusion =
              protrusion == object.parameter_overrides.end()
                  ? 0.0
                  : std::stod(protrusion->second);
          object.x = width / 2.0;
          object.y = depth / 2.0;
          object.width = top_width + 2.0 * roof_overhang +
                         2.0 * trim_protrusion;
          object.depth = top_depth + 2.0 * roof_overhang +
                         2.0 * trim_protrusion;
          object.parameter_overrides["width"] = parameter_text(top_width);
          object.parameter_overrides["depth"] = parameter_text(top_depth);
        } else if (object.type_id == "gable_panel") {
          object.x = width / 2.0;
          object.width = top_width + 2.0 * roof_overhang;
          object.parameter_overrides["width"] =
              parameter_text(top_width + 2.0 * roof_overhang);
        }
      }
    }
    const double storey_height = level.height;
    std::vector<HouseLevel> floors;
    floors.reserve(static_cast<std::size_t>(storeys));
    for (int index = 0; index < storeys; ++index) {
      HouseLevel floor;
      floor.name = "Этаж " + std::to_string(index + 1);
      floor.elevation = index * storey_height;
      floor.height = storey_height;
      floor.wall_thickness = level.wall_thickness;
      floor.plan = level.plan;
      const auto floor_spec = floor_footprints.find(index + 1);
      if (floor_spec != floor_footprints.end()) {
        const double floor_width = floor_spec->second.first;
        const double floor_depth = floor_spec->second.second;
        const double x0 = (width - floor_width) / 2.0;
        const double y0 = (depth - floor_depth) / 2.0;
        Sketch floor_plan;
        const auto add_floor_line = [&floor_plan](double x1, double y1,
                                                  double x2, double y2) {
          const auto a = floor_plan.create_point(Position{x1, y1});
          const auto b = floor_plan.create_point(Position{x2, y2});
          if (!a || !b) return false;
          return floor_plan.create_line(*a, *b).has_value();
        };
        if (!add_floor_line(x0, y0, x0 + floor_width, y0) ||
            !add_floor_line(x0 + floor_width, y0, x0 + floor_width,
                            y0 + floor_depth) ||
            !add_floor_line(x0 + floor_width, y0 + floor_depth, x0,
                            y0 + floor_depth) ||
            !add_floor_line(x0, y0 + floor_depth, x0, y0)) {
          result.error = "cannot create floor footprint plan";
          return result;
        }
        floor.plan = floor_plan;
      }
      floors.push_back(std::move(floor));
    }
    const auto is_porch_or_carport_roof = [](const HousePlanObject& object) {
      return object.label.find("крыльца") != std::string::npos ||
             object.label.find("навеса") != std::string::npos;
    };
    const auto is_top_type = [](const std::string& type) {
      return type.rfind("roof", 0) == 0 || type.rfind("gutter", 0) == 0 ||
             type == "downspout" || type == "chimney" ||
             type == "chimney_cap" || type == "gable_panel" ||
             type == "gable_band";
    };
    for (const HousePlanObject& object : level.objects) {
      HousePlanObject placed = object;
      int target = 0;
      if (object.wall >= 0) {
        if (object.type_id == "gable_infill" ||
            object.type_id == "gable_infill_flush" ||
            object.type_id == "gable_segment_infill" ||
            object.type_id == "shed_infill" ||
            object.type_id == "shed_infill_flush") {
          target = storeys - 1;
        } else {
          target = static_cast<int>(std::floor(
              (object.sill + 1e-6) / storey_height));
          target = std::clamp(target, 0, storeys - 1);
          placed.sill = object.sill - target * storey_height;
        }
      } else if ((object.type_id == "porch_deck" ||
                  object.type_id == "porch_railing") &&
                 object.sill >= storey_height - 1e-6) {
        target = static_cast<int>(std::floor(
            (object.sill + 1e-6) / storey_height));
        target = std::clamp(target, 0, storeys - 1);
        placed.sill = object.sill - target * storey_height;
      } else if (is_top_type(object.type_id) &&
                 object.sill >= storey_height - 1e-6 &&
                 !is_porch_or_carport_roof(object)) {
        target = storeys - 1;
      }
      floors[static_cast<std::size_t>(target)].objects.push_back(
          std::move(placed));
    }
    result.house.levels = std::move(floors);
  } else {
    result.house.levels.push_back(std::move(level));
  }
  result.house.active_level = 0;
  result.ok = true;
  return result;
}

}  // namespace sketchcad
