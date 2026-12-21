#include "sketchcad/house_declarative.h"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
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

struct WindowSpec {
  std::string side;
  double offset = 0.0;
  double width = 0.0;
  double height = 0.0;
  double sill = 0.0;
  int columns = 2;
  int rows = 2;
  int layers = 2;
  double frame = 50.0;
  bool white = false;
  bool curtain = false;
};

struct ChimneySpec {
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double depth = 0.0;
  double height = 0.0;
  double cap_width = 0.0;
  double cap_height = 0.0;
  bool dark = false;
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

struct DoorSpec {
  std::string side;
  double offset = 0.0;
  double width = 0.0;
  double height = 0.0;
  double sill = 0.0;
};

struct PorchSpec {
  std::string side;
  double offset = 0.0;
  double width = 0.0;
  double depth = 0.0;
  double top = 0.0;
  double thickness = 0.0;
  double column_height = 0.0;
  int steps = 0;
  bool railing = false;
};

struct PavingSpec {
  double margin = 0.0;
  double thickness = 0.0;
};

struct EntrySpec {
  double offset = 0.0;
  double width = 0.0;
  double depth = 0.0;
  int steps = 0;
  double path = 0.0;
  bool canopy = false;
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
  std::vector<std::string> gable_sides;
  bool has_gutters = false;
  bool has_roof_trim = false;
  double plinth_height = 500.0;
  std::vector<WindowSpec> windows;
  std::vector<DoorSpec> doors;
  std::optional<ChimneySpec> chimney;
  std::optional<CarportSpec> carport;
  std::optional<PorchSpec> porch;
  std::optional<PavingSpec> paving;
  std::optional<EntrySpec> entry;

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
    if (command == "footprint") {
      if (words.size() != 3 || !parse_number(words[1], width) ||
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
          wall_finish = words[index + 1];
        } else {
          result.error = error_at(line_number, "unknown walls property");
          return result;
        }
      }
      continue;
    }
    if (command == "roof") {
      if (words.size() < 2 || (words[1] != "gable" && words[1] != "hip")) {
        result.error = error_at(line_number, "only gable or hip roof is supported");
        return result;
      }
      roof_type = words[1];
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
           words[1] != "photo_left" && words[1] != "photo_front")) {
        result.error = error_at(
            line_number,
            "view must be iso, iso_left, photo_left or photo_front");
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
    if (command == "window") {
      if (words.size() < 6) {
        result.error = error_at(line_number, "window needs side and four sizes");
        return result;
      }
      WindowSpec window;
      window.side = words[1];
      if (!parse_number(words[2], window.offset) ||
          !parse_number(words[3], window.width) ||
          !parse_number(words[4], window.height) ||
          !parse_number(words[5], window.sill) || window.offset < 0.0 ||
          !positive(window.width) || !positive(window.height) ||
          window.sill < 0.0) {
        result.error = error_at(line_number, "invalid window sizes");
        return result;
      }
      for (std::size_t index = 6; index < words.size();) {
        if (words[index] == "white") {
          window.white = true;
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
      windows.push_back(std::move(window));
      continue;
    }
    if (command == "door") {
      if (words.size() != 6) {
        result.error =
            error_at(line_number, "door needs side offset width height sill");
        return result;
      }
      DoorSpec door;
      door.side = words[1];
      if (!valid_side(door.side) || !parse_number(words[2], door.offset) ||
          !parse_number(words[3], door.width) ||
          !parse_number(words[4], door.height) ||
          !parse_number(words[5], door.sill) || door.offset < 0.0 ||
          !positive(door.width) || !positive(door.height) ||
          door.sill < 0.0) {
        result.error = error_at(line_number, "invalid door");
        return result;
      }
      doors.push_back(std::move(door));
      continue;
    }
    if (command == "porch") {
      if (words.size() < 2 || words[1] != "front") {
        result.error = error_at(line_number, "only porch front is supported");
        return result;
      }
      PorchSpec value;
      value.side = words[1];
      bool has_offset = false;
      bool has_width = false;
      bool has_depth = false;
      bool has_top = false;
      bool has_thickness = false;
      bool has_column_height = false;
      bool has_steps = false;
      for (std::size_t index = 2; index < words.size();) {
        if (words[index] == "railing") {
          value.railing = true;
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
            "porch needs: front offset width depth top thickness "
            "column_height steps [railing]");
        return result;
      }
      porch = std::move(value);
      continue;
    }
    if (command == "entry") {
      if (words.size() < 2 || words[1] != "front") {
        result.error = error_at(line_number, "only entry front is supported");
        return result;
      }
      EntrySpec value;
      bool has_offset = false;
      bool has_width = false;
      bool has_depth = false;
      bool has_steps = false;
      for (std::size_t index = 2; index < words.size();) {
        if (words[index] == "canopy") {
          value.canopy = true;
          ++index;
          continue;
        }
        if (index + 1 >= words.size()) {
          result.error = error_at(line_number, "entry property needs a value");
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
        } else if (name == "steps") {
          parsed = parse_int(token, value.steps) && value.steps >= 0 &&
                   value.steps <= 5;
          has_steps = parsed;
        } else if (name == "path") {
          parsed = parse_number(token, value.path) && value.path >= 0.0;
        } else {
          result.error = error_at(line_number, "unknown entry property");
          return result;
        }
        if (!parsed) {
          result.error = error_at(line_number, "invalid entry property");
          return result;
        }
        index += 2;
      }
      if (!has_offset || !has_width || !has_depth || !has_steps) {
        result.error = error_at(
            line_number, "entry needs: front offset width depth steps [path]");
        return result;
      }
      entry = value;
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
    if (command == "gable") {
      std::string side;
      bool wall_infill = false;
      if (words.size() == 3 && words[1] == "wall") {
        side = words[2];
        wall_infill = true;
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
      if (wall_infill || side != "front")
        gable_sides.push_back(side);
      else
        has_front_gable = true;
      continue;
    }
    if (command == "chimney") {
      if (words.size() != 8 && words.size() != 9) {
        result.error = error_at(
            line_number,
            "chimney needs x y width depth height capWidth capHeight [dark]");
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
      if (words.size() == 9) {
        if (words[8] != "dark") {
          result.error = error_at(line_number, "unknown chimney property");
          return result;
        }
        value.dark = true;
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
  if (!has_footprint) {
    result.error = "house declaration needs footprint";
    return result;
  }

  Sketch plan;
  const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
    const auto a = plan.create_point(Position{x0, y0});
    const auto b = plan.create_point(Position{x1, y1});
    if (!a || !b) return false;
    return plan.create_line(*a, *b).has_value();
  };
  if (!add_line(0, 0, width, 0) || !add_line(width, 0, width, depth) ||
      !add_line(width, depth, 0, depth) || !add_line(0, depth, 0, 0)) {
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
  HouseConceptSettings& settings = result.house.settings;
  settings.wall_color = wall_color;
  settings.roof_color = roof_color;
  settings.trim_color = trim_color;
  settings.plinth_color = plinth_color;
  settings.wall_finish = wall_finish;
  settings.panel_color = panel_color.empty() ? wall_color : panel_color;
  settings.roof_enabled = has_roof;
  settings.roof_type = roof_type;
  settings.roof_height = roof_rise;
  settings.roof_overhang = roof_overhang;
  settings.view_preset = view_preset;
  settings.plinth_enabled = has_plinth;
  settings.plinth_height = plinth_height;
  settings.plinth_thickness = 80.0;
  settings.plinth_color = plinth_color;
  settings.gutter_enabled = has_gutters && roof_type == "hip";
  settings.chimney_enabled = false;

  const auto add_wall_object = [&](const std::string& type, const std::string& side,
                                   double offset, double object_width,
                                   double object_height, double object_sill,
                                   const std::string& label,
                                   const std::map<std::string, std::string>& overrides = {}) {
    const int wall = wall_index_for_side(walls, side, width, depth);
    if (wall < 0) return false;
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
    const std::string window_type = window.white ? "white_window" : "window";
    const std::string trim_type =
        window.white ? "white_window_trim" : "window_trim";
    const std::string sill_type =
        window.white ? "white_window_sill" : "window_sill";
    if (!add_wall_object(window_type, window.side, window.offset,
                         window.width, window.height, window.sill, "Окно",
                         overrides) ||
        !add_wall_object(trim_type, window.side, window.offset - 50.0,
                         window.width + 100.0, window.height + 100.0,
                         window.sill - 50.0, "Наличник") ||
        !add_wall_object(sill_type, window.side, window.offset - 50.0,
                         window.width + 100.0, 100.0, window.sill - 50.0,
                         "Подоконник")) {
      result.error = "cannot place window object";
      return result;
    }
    if (!add_wall_object(
            "glazing", window.side, window.offset, window.width,
            window.height, window.sill, "Стеклопакет",
            {{"glazing_layers", parameter_text(window.layers)}})) {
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
                         door.height, door.sill, "Дверь")) {
      result.error = "cannot place door object";
      return result;
    }
  }
  double roof_drop = 0.0;
  if (has_roof) {
    if (roof_type == "hip") {
      // The controller builds the automatic hip roof from the roof settings.
    } else if (roof_ridge == "x") {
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
  if (has_roof_trim) {
    if (!has_roof) {
      result.error = "roof_trim requires a roof";
      return result;
    }
    if (roof_type == "hip") {
      result.error = "roof_trim is not supported with hip roof";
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
          wall_height - roof_drop - kCombinedRoofTrimDrop;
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
  if (roof_type == "hip" && (has_front_gable || !gable_sides.empty())) {
    result.error = "gable is not supported with hip roof";
    return result;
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
    if (!add_wall_object("gable_infill", side, 0.0, span, roof_rise,
                         wall_height, "Фронтон")) {
      result.error = "cannot place gable panel";
      return result;
    }
  }
  if (has_plinth &&
      !add_floor_object("plinth", width / 2.0, depth / 2.0, width, depth,
                        plinth_height, -plinth_height, "Цоколь")) {
    result.error = "cannot place plinth object";
    return result;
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
  if (porch) {
    const PorchSpec& value = *porch;
    if (value.offset + value.width > width + 1e-6) {
      result.error = "porch exceeds the front wall";
      return result;
    }
    if (!(value.top > ground)) {
      result.error = "porch top must be above ground";
      return result;
    }
    if (!add_floor_object(
            "porch_deck", value.offset + value.width / 2.0,
            -value.depth / 2.0, value.width, value.depth, value.thickness,
            value.top - value.thickness, "Площадка крыльца",
            {{"width", parameter_text(value.width)},
             {"depth", parameter_text(value.depth)},
             {"height", parameter_text(value.thickness)}})) {
      result.error = "cannot place porch deck";
      return result;
    }
    const double column_xs[2] = {
        value.offset + kPorchInset + kPorchColumnSize / 2.0,
        value.offset + value.width - kPorchInset - kPorchColumnSize / 2.0};
    const double column_y =
        -value.depth + kPorchInset + kPorchColumnSize / 2.0;
    for (const double column_x : column_xs) {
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
    const double eave = value.top + value.column_height;
    const double canopy_rise = value.width / 5.0;
    const double canopy_width = value.width + 2.0 * kPorchCanopyOverhang;
    const double canopy_depth = value.depth + 2.0 * kPorchCanopyOverhang;
    if (!add_floor_object(
            "roof_gable_y", value.offset + value.width / 2.0,
            -value.depth / 2.0, canopy_width, canopy_depth, canopy_rise, eave,
            "Кровля крыльца",
            {{"width", parameter_text(value.width)},
             {"depth", parameter_text(value.depth)},
             {"height", parameter_text(canopy_rise)},
             {"overhang", parameter_text(kPorchCanopyOverhang)},
             {"thickness", parameter_text(kPorchCanopyThickness)}})) {
      result.error = "cannot place porch canopy";
      return result;
    }
    const double canopy_trim_scale =
        canopy_rise / (canopy_rise + kPorchCanopyThickness);
    const double canopy_trim_height =
        canopy_rise + kPorchTrimDrop * canopy_trim_scale;
    const double canopy_trim_sill =
        eave - kPorchTrimDrop * canopy_trim_scale;
    if (!add_floor_object(
            "roof_trim_gable_y", value.offset + value.width / 2.0,
            -value.depth / 2.0,
            canopy_width + 2.0 * kPorchTrimProtrusion,
            canopy_depth + 2.0 * kPorchTrimProtrusion, canopy_trim_height,
            canopy_trim_sill, "Трим крыльца",
            {{"width", parameter_text(value.width)},
             {"depth", parameter_text(value.depth)},
             {"height", parameter_text(canopy_rise)},
             {"overhang", parameter_text(kPorchCanopyOverhang)},
             {"thickness", parameter_text(kPorchCanopyThickness)},
             {"drop", parameter_text(kPorchTrimDrop)},
             {"board", parameter_text(kPorchTrimBoard)},
             {"protrusion", parameter_text(kPorchTrimProtrusion)},
             {"soffit", parameter_text(kPorchTrimSoffit)}})) {
      result.error = "cannot place porch roof trim";
      return result;
    }
    if (!add_floor_object(
            "gable_panel", value.offset + value.width / 2.0,
            -(value.depth + kPorchCanopyOverhang) + 50.0, canopy_width, 100.0,
            canopy_rise, eave, "Фронтон крыльца",
            {{"width", parameter_text(canopy_width)},
             {"height", parameter_text(canopy_rise)},
             {"thickness", parameter_text(100.0)},
             {"center", parameter_text(0.0)}})) {
      result.error = "cannot place porch gable panel";
      return result;
    }
    if (value.railing) {
      const double length = value.depth - 2.0 * kPorchInset;
      if (!positive(length)) {
        result.error = "porch railing requires a deeper porch";
        return result;
      }
      const double rail_xs[2] = {value.offset + kPorchInset,
                                 value.offset + value.width - kPorchInset};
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
          result.error = "cannot place porch step";
          return result;
        }
      }
    }
  }
  if (entry) {
    if (entry->offset + entry->width > width + 1e-6) {
      result.error = "entry exceeds the front wall";
      return result;
    }
    if (!add_floor_object("porch", entry->offset + entry->width / 2.0,
                          -entry->depth / 2.0, entry->width, entry->depth,
                          150.0, -150.0, "Площадка входа")) {
      result.error = "cannot place entry landing";
      return result;
    }
    if (entry->steps > 0) {
      const double rise = (0.0 - ground) / (entry->steps + 1);
      for (int index = 0; index < entry->steps; ++index) {
        const double step_top = -rise * (index + 1);
        const double step_height = step_top - ground;
        if (!add_floor_object(
                "porch", entry->offset + entry->width / 2.0,
                -entry->depth - kPorchStepRun / 2.0 -
                    index * kPorchStepRun,
                entry->width, kPorchStepRun, step_height, ground,
                "Ступень входа",
                {{"width", parameter_text(entry->width)},
                 {"depth", parameter_text(kPorchStepRun)},
                 {"height", parameter_text(step_height)}})) {
          result.error = "cannot place entry step";
          return result;
        }
      }
    }
    if (entry->path > 0.0) {
      const double path_start =
          -entry->depth - entry->steps * kPorchStepRun;
      if (!add_floor_object(
              "porch", entry->offset + entry->width / 2.0,
              path_start - entry->path / 2.0, entry->width, entry->path, 10.0,
              ground - 10.0, "Дорожка")) {
        result.error = "cannot place entry path";
        return result;
      }
    }
    if (entry->canopy) {
      const double canopy_width = entry->width + 2200.0;
      const double canopy_depth = 1200.0;
      const double canopy_top = wall_height - 280.0;
      const double canopy_bottom = canopy_top - 210.0;
      const double center_x = entry->offset + entry->width / 2.0;
      if (!add_floor_object("canopy", center_x, -canopy_depth / 2.0,
                            canopy_width, canopy_depth, 180.0,
                            canopy_top - 180.0, "Козырёк") ||
          !add_floor_object("canopy_trim", center_x, -canopy_depth / 2.0,
                            canopy_width, canopy_depth, 30.0,
                            canopy_top - 210.0, "Подшивка козырька") ||
          !add_floor_object("canopy_trim", center_x,
                            -canopy_depth + 30.0, canopy_width, 60.0, 180.0,
                            canopy_top - 180.0, "Лобовая доска козырька") ||
          !add_floor_object("canopy_trim",
                            center_x - canopy_width / 2.0 + 30.0,
                            -canopy_depth / 2.0, 60.0, canopy_depth, 180.0,
                            canopy_top - 180.0, "Боковая доска козырька") ||
          !add_floor_object("canopy_trim",
                            center_x + canopy_width / 2.0 - 30.0,
                            -canopy_depth / 2.0, 60.0, canopy_depth, 180.0,
                            canopy_top - 180.0, "Боковая доска козырька") ||
          !add_floor_object("brick_block",
                            center_x - canopy_width / 2.0 + 100.0, -175.0,
                            200.0, 350.0, canopy_bottom, 0.0,
                            "Боковая тумба крыльца") ||
          !add_floor_object("brick_block",
                            center_x + canopy_width / 2.0 - 100.0, -175.0,
                            200.0, 350.0, canopy_bottom, 0.0,
                            "Боковая тумба крыльца") ||
          !add_floor_object("brick_block", center_x, -175.0, canopy_width,
                            350.0, 300.0, canopy_bottom - 300.0,
                            "Перемычка крыльца")) {
        result.error = "cannot place entry canopy";
        return result;
      }
    }
  }
  if (chimney) {
    const std::string chimney_type =
        chimney->dark ? "dark_chimney" : "chimney";
    if (!add_floor_object(chimney_type, chimney->x, chimney->y,
                          chimney->width, chimney->depth, chimney->height,
                          wall_height, "Труба") ||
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
    if (roof_type == "hip") {
      result.error = "carport is not supported with hip roof";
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
  if (has_gutters && roof_type != "hip") {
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
  result.house.levels.push_back(std::move(level));
  result.house.active_level = 0;
  result.ok = true;
  return result;
}

}  // namespace sketchcad
