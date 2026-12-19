#include "house_project_io.h"

#include <charconv>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <rfl.hpp>
#include <rfl/json.hpp>

namespace sketchcad {
namespace house_project_detail {

struct WireHouseLevel {
  std::string name;
  double elevation;
  double height;
  double wall_thickness;
  std::string plan;
};
struct WireHouse {
  int active;
  std::vector<WireHouseLevel> levels;
};
struct WireHouseProject {
  std::string format;
  unsigned version;
  std::string revision;
  WireHouse house;
};

bool valid_level(const WireHouseLevel& level) {
  return std::isfinite(level.elevation) && std::isfinite(level.height) &&
         std::isfinite(level.wall_thickness) && level.height > 0.0 &&
         level.wall_thickness > 0.0;
}

}  // namespace house_project_detail

using namespace house_project_detail;

std::optional<std::string> encode_house_project(const ProjectData& project) {
  if (!project.house || project.part || project.extrusion_height ||
      project.next_feature_id != 3)
    return std::nullopt;
  const HouseProject& house = *project.house;
  if (house.levels.empty() ||
      house.active_level >= house.levels.size())
    return std::nullopt;
  WireHouseProject wire;
  wire.format = "SketchCAD";
  wire.version = 38;
  wire.revision = std::to_string(project.revision);
  wire.house.active = static_cast<int>(house.active_level);
  for (const HouseLevel& level : house.levels) {
    WireHouseLevel out{level.name, level.elevation, level.height,
                       level.wall_thickness, {}};
    if (!valid_level(out)) return std::nullopt;
    ProjectData plan;
    plan.sketch = level.plan;
    plan.revision = 0;
    auto bytes = encode_project(plan);
    if (!bytes || bytes->size() > kProjectMaxBytes) return std::nullopt;
    out.plan = std::move(*bytes);
    wire.house.levels.push_back(std::move(out));
  }
  auto bytes = rfl::json::write(wire);
  if (bytes.size() > kProjectMaxBytes) return std::nullopt;
  return bytes;
}

ProjectDecodeResult decode_house_project(yyjson_val* root) {
  const auto invalid = ProjectError::kInvalidProject;
  auto parsed =
      rfl::json::read<WireHouseProject, rfl::NoExtraFields>(rfl::json::InputVarType(root));
  if (!parsed) return invalid;
  WireHouseProject wire = std::move(*parsed);
  if (wire.format != "SketchCAD" || wire.version != 38) return invalid;
  if (wire.house.levels.empty() || wire.house.active < 0 ||
      static_cast<std::size_t>(wire.house.active) >= wire.house.levels.size())
    return invalid;
  std::uint64_t revision = 0;
  const char* begin = wire.revision.data();
  const char* end = begin + wire.revision.size();
  const auto result = std::from_chars(begin, end, revision);
  if (result.ec != std::errc{} || result.ptr != end ||
      revision == std::numeric_limits<std::uint64_t>::max())
    return invalid;

  HouseProject house;
  house.active_level = static_cast<std::size_t>(wire.house.active);
  house.levels.reserve(wire.house.levels.size());
  for (const WireHouseLevel& source : wire.house.levels) {
    if (!valid_level(source)) return invalid;
    auto decoded = decode_project(source.plan);
    if (auto* error = std::get_if<ProjectError>(&decoded))
      return *error;
    auto& plan = std::get<ProjectData>(decoded);
    if (plan.part || plan.house || plan.extrusion_height || plan.revision != 0)
      return invalid;
    HouseLevel level;
    level.name = source.name;
    level.elevation = source.elevation;
    level.height = source.height;
    level.wall_thickness = source.wall_thickness;
    level.plan = std::move(plan.sketch);
    house.levels.push_back(std::move(level));
  }
  ProjectData project;
  project.sketch = house.levels[house.active_level].plan;
  project.revision = revision;
  project.house = std::move(house);
  return project;
}

}  // namespace sketchcad
