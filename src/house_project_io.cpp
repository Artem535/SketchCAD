#include "house_project_io.h"

#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <rfl.hpp>
#include <rfl/json.hpp>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "sketchcad/house_materials.h"
#include "sketchcad/house_object_library.h"
#include "sketchcad/house_plan.h"

namespace sketchcad {
namespace house_project_detail {

struct WireHouseLevelObject {
  std::string type_id;
  int wall;
  double offset;
  double width;
  double height;
  double sill;
  std::optional<double> x;
  std::optional<double> y;
  std::optional<double> depth;
  std::string label;
  std::optional<std::map<std::string, std::string>> parameter_overrides;
  std::optional<std::string> script;
};
struct WireHouseLevel {
  std::string name;
  double elevation;
  double height;
  double wall_thickness;
  std::string plan;
  std::optional<std::vector<WireHouseLevelObject>> objects;
};
struct WireHouseOpening {
  double x;
  double y;
  double width;
  double height;
};
struct WireSceneObject {
  std::string kind;
  double x;
  double y;
  double width;
  double depth;
  double scale;
  double rotation;
};
struct WirePhotoBrief {
  std::string sky;
  std::string light;
  std::string grass;
  int trees;
  bool fence;
  bool garden;
  std::string environment;
  std::optional<std::vector<WireSceneObject>> objects;
};
struct WireAccent {
  std::string side;
  std::string finish;
  std::string color;
};
struct WirePlinth {
  double height;
  double thickness;
  std::string color;
};
struct WireChimney {
  double x;
  double y;
  double width;
  double depth;
  double height;
};
struct WireTerrace {
  std::string side;
  double offset;
  double width;
  double depth;
  double height;
  int columns;
  std::optional<bool> railing;
  std::optional<int> steps;
  std::optional<bool> under_roof;
};
struct WireHouseConcept {
  bool roof_enabled;
  double roof_height;
  double roof_overhang;
  bool slab_enabled;
  double slab_thickness;
  bool facade_enabled;
  std::vector<std::vector<WireHouseOpening>> openings;
  std::optional<WireChimney> chimney;
  std::optional<WireAccent> accent;
  std::optional<WirePlinth> plinth;
  std::optional<WireTerrace> terrace;
  std::optional<std::string> wall_color;
  std::optional<std::string> roof_color;
  std::optional<std::string> panel_color;
  std::optional<std::string> wall_finish;
  std::optional<std::string> trim_color;
  std::optional<std::string> view_preset;
  std::optional<std::vector<std::string>> assumptions;
  std::optional<std::string> roof_type;
  std::optional<bool> gutter;
  std::optional<std::map<std::string, std::string>> materials;
  std::optional<WirePhotoBrief> photo;
};
struct WireFacadeOpening {
  double x;
  double y;
  double width;
  double height;
};
struct WireFacade {
  std::string type;
  double wall_width;
  double wall_height;
  double wall_thickness;
  double batten_width;
  double batten_depth;
  double max_batten_step;
  double bottom_gap;
  double vent_gap;
  double panel_length;
  double panel_height;
  double panel_thickness;
  double row_offset;
  double corner_width;
  double corner_thickness;
  double expansion_gap;
  double j_profile_size;
  double j_profile_thickness;
  double drip_cap_depth;
  double drip_cap_height;
  double framing_width;
  std::vector<WireFacadeOpening> openings;
  std::optional<std::string> shape;
  std::optional<double> house_width;
  std::optional<double> house_depth;
  std::optional<int> active_wall;
};
struct WireHouseAnchor {
  std::string id;
  std::array<double, 3> origin;
  std::array<double, 3> x;
  std::array<double, 3> y;
  std::array<double, 3> z;
};
struct WireHouseComponent {
  std::string id;
  std::string use;
  std::string component_id;
  std::string version;
  std::optional<std::map<std::string, std::string>> parameters;
  std::optional<std::map<std::string, std::string>> materials;
  std::optional<std::array<double, 3>> translation;
  std::optional<std::array<double, 3>> rotation;
  std::optional<std::string> anchor;
  std::optional<std::vector<WireHouseAnchor>> anchors;
  std::optional<std::vector<WireHouseComponent>> children;
};
struct WireHouse {
  int active;
  std::vector<WireHouseLevel> levels;
  std::optional<WireHouseConcept> settings;
  std::optional<WireFacade> facade;
  std::optional<WireHouseComponent> component;
  std::optional<std::map<std::string, double>> project_parameters;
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

bool valid_project_parameters(const std::map<std::string, double>& parameters) {
  for (const auto& [name, value] : parameters) {
    if (!valid_parameter_name(name) || !std::isfinite(value)) return false;
  }
  return true;
}

bool valid_component_instance(const HouseComponentInstance& instance, bool root,
                              int depth, std::size_t* count) {
  if (depth > 64 || ++*count > 10000) return false;
  if (instance.id.empty() || instance.id.size() > 128) return false;
  if (instance.component_id.empty() != instance.version.empty()) return false;
  const bool container = instance.component_id.empty();
  if (root) {
    if (!instance.use.empty() || !instance.anchor.empty()) return false;
  } else {
    if (instance.use.empty() || container || !instance.anchors.empty())
      return false;
  }
  for (const double value : instance.translation)
    if (!std::isfinite(value)) return false;
  for (const double value : instance.rotation)
    if (!std::isfinite(value)) return false;
  std::set<std::string> ids;
  std::set<std::string> uses;
  for (const HouseComponentInstance& child : instance.children) {
    if (!ids.insert(child.id).second || !uses.insert(child.use).second)
      return false;
    if (!valid_component_instance(child, false, depth + 1, count)) return false;
  }
  return true;
}

bool component_tree_has_anchor(const HouseComponentInstance& instance) {
  if (!instance.anchor.empty()) return true;
  for (const HouseComponentInstance& child : instance.children)
    if (component_tree_has_anchor(child)) return true;
  return false;
}

bool component_tree_has_root_anchors(const HouseComponentInstance& instance) {
  if (!instance.anchors.empty()) return true;
  for (const HouseComponentInstance& child : instance.children)
    if (component_tree_has_root_anchors(child)) return true;
  return false;
}

HouseComponentInstance decode_component(const WireHouseComponent& wire) {
  HouseComponentInstance instance;
  instance.id = wire.id;
  instance.use = wire.use;
  instance.component_id = wire.component_id;
  instance.version = wire.version;
  if (wire.parameters) instance.parameters = *wire.parameters;
  if (wire.materials) instance.materials = *wire.materials;
  if (wire.translation) instance.translation = *wire.translation;
  if (wire.rotation) instance.rotation = *wire.rotation;
  if (wire.anchor) instance.anchor = *wire.anchor;
  if (wire.anchors) {
    for (const WireHouseAnchor& anchor : *wire.anchors) {
      HouseComponentAnchor value;
      value.id = anchor.id;
      value.origin = anchor.origin;
      value.x_axis = anchor.x;
      value.y_axis = anchor.y;
      value.z_axis = anchor.z;
      instance.anchors.push_back(std::move(value));
    }
  }
  if (wire.children) {
    for (const WireHouseComponent& child : *wire.children)
      instance.children.push_back(decode_component(child));
  }
  return instance;
}

WireHouseComponent encode_component(const HouseComponentInstance& instance) {
  WireHouseComponent wire;
  wire.id = instance.id;
  wire.use = instance.use;
  wire.component_id = instance.component_id;
  wire.version = instance.version;
  if (!instance.parameters.empty()) wire.parameters = instance.parameters;
  if (!instance.materials.empty()) wire.materials = instance.materials;
  if (instance.translation != std::array<double, 3>{0, 0, 0})
    wire.translation = instance.translation;
  if (instance.rotation != std::array<double, 3>{0, 0, 0})
    wire.rotation = instance.rotation;
  if (!instance.anchor.empty()) wire.anchor = instance.anchor;
  if (!instance.anchors.empty()) {
    std::vector<WireHouseAnchor> anchors;
    for (const HouseComponentAnchor& anchor : instance.anchors) {
      WireHouseAnchor value;
      value.id = anchor.id;
      value.origin = anchor.origin;
      value.x = anchor.x_axis;
      value.y = anchor.y_axis;
      value.z = anchor.z_axis;
      anchors.push_back(std::move(value));
    }
    wire.anchors = std::move(anchors);
  }
  if (!instance.children.empty()) {
    std::vector<WireHouseComponent> children;
    for (const HouseComponentInstance& child : instance.children)
      children.push_back(encode_component(child));
    wire.children = std::move(children);
  }
  return wire;
}

}  // namespace house_project_detail

using namespace house_project_detail;

std::optional<std::string> encode_house_project(const ProjectData& project) {
  if (!project.house || project.part || project.extrusion_height ||
      project.next_feature_id != 3)
    return std::nullopt;
  const HouseProject& house = *project.house;
  const bool component_only =
      house.levels.empty() && house.component_root.has_value();
  if ((component_only && house.active_level != 0) ||
      (!component_only &&
       (house.levels.empty() || house.active_level >= house.levels.size())))
    return std::nullopt;
  WireHouseProject wire;
  wire.format = "SketchCAD";
  bool has_overrides = false;
  bool has_script = false;
  for (const HouseLevel& level : house.levels)
    for (const HousePlanObject& object : level.objects) {
      has_overrides = has_overrides || !object.parameter_overrides.empty();
      has_script = has_script || !object.script.empty();
    }
  const bool has_components =
      house.component_root.has_value() || !house.project_parameters.empty();
  const bool has_anchors =
      house.component_root && component_tree_has_anchor(*house.component_root);
  const bool has_root_anchors =
      house.component_root &&
      component_tree_has_root_anchors(*house.component_root);
  if (has_components) {
    if (!valid_project_parameters(house.project_parameters))
      return std::nullopt;
    if (house.component_root) {
      std::size_t component_count = 0;
      if (!valid_component_instance(*house.component_root, true, 0,
                                    &component_count))
        return std::nullopt;
    }
  }
  const bool has_materials = !house.settings.material_assignments.empty();
  const bool has_photo = house.settings.photo_brief.has_value();
  const bool has_scene_objects =
      has_photo && !house.settings.photo_brief->objects.empty();
  wire.version =
      has_root_anchors ? 64
      : has_anchors ? 63
      : has_components
          ? 62
          : (has_scene_objects ? 61
             : has_photo
                 ? 60
                 : (has_materials
                        ? 59
                        : (has_script ? 58 : (has_overrides ? 57 : 56))));
  wire.revision = std::to_string(project.revision);
  wire.house.active = static_cast<int>(house.active_level);
  for (const HouseLevel& level : house.levels) {
    WireHouseLevel out{level.name,   level.elevation,
                       level.height, level.wall_thickness,
                       {},           std::vector<WireHouseLevelObject>{}};
    if (!valid_level(out)) return std::nullopt;
    for (const HousePlanObject& object : level.objects) {
      if (!valid_house_plan_object(object)) return std::nullopt;
      std::optional<std::map<std::string, std::string>> overrides;
      if (!object.parameter_overrides.empty())
        overrides = object.parameter_overrides;
      std::optional<std::string> script;
      if (!object.script.empty()) script = object.script;
      out.objects->push_back(WireHouseLevelObject{
          object.type_id, object.wall, object.offset, object.width,
          object.height, object.sill, object.x, object.y, object.depth,
          object.label, overrides, script});
    }
    ProjectData plan;
    plan.sketch = level.plan;
    plan.revision = 0;
    auto bytes = encode_project(plan);
    if (!bytes || bytes->size() > kProjectMaxBytes) return std::nullopt;
    out.plan = std::move(*bytes);
    wire.house.levels.push_back(std::move(out));
  }
  if (house.component_root)
    wire.house.component = encode_component(*house.component_root);
  if (!house.project_parameters.empty())
    wire.house.project_parameters = house.project_parameters;
  const HouseConceptSettings& settings = house.settings;
  if (!std::isfinite(settings.roof_height) || settings.roof_height <= 0.0 ||
      !std::isfinite(settings.roof_overhang) || settings.roof_overhang < 0.0 ||
      !std::isfinite(settings.slab_thickness) || settings.slab_thickness <= 0.0)
    return std::nullopt;
  for (const auto& side : settings.openings) {
    for (const FacadeOpening& opening : side) {
      if (!std::isfinite(opening.x) || !std::isfinite(opening.y) ||
          !std::isfinite(opening.width) || !std::isfinite(opening.height) ||
          opening.x < 0.0 || opening.y < 0.0 || opening.width <= 0.0 ||
          opening.height <= 0.0)
        return std::nullopt;
    }
  }
  if (settings.chimney_enabled) {
    if (!std::isfinite(settings.chimney_x) ||
        !std::isfinite(settings.chimney_y) ||
        !std::isfinite(settings.chimney_width) ||
        !std::isfinite(settings.chimney_depth) ||
        !std::isfinite(settings.chimney_height) ||
        !(settings.chimney_width > 0.0) || !(settings.chimney_depth > 0.0) ||
        !(settings.chimney_height > 0.0))
      return std::nullopt;
  }
  WireHouseConcept concept_settings;
  concept_settings.roof_enabled = house.settings.roof_enabled;
  concept_settings.roof_height = house.settings.roof_height;
  concept_settings.roof_overhang = house.settings.roof_overhang;
  concept_settings.slab_enabled = house.settings.slab_enabled;
  concept_settings.slab_thickness = house.settings.slab_thickness;
  concept_settings.facade_enabled = house.settings.facade_enabled;
  concept_settings.openings.resize(house.settings.openings.size());
  for (std::size_t i = 0; i < house.settings.openings.size(); ++i) {
    for (const FacadeOpening& opening : house.settings.openings[i]) {
      concept_settings.openings[i].push_back(WireHouseOpening{
          opening.x, opening.y, opening.width, opening.height});
    }
  }
  if (settings.chimney_enabled) {
    concept_settings.chimney = WireChimney{
        settings.chimney_x, settings.chimney_y, settings.chimney_width,
        settings.chimney_depth, settings.chimney_height};
  }
  if (settings.accent_side != "none") {
    if ((settings.accent_side != "front" && settings.accent_side != "right" &&
         settings.accent_side != "back" && settings.accent_side != "left") ||
        (settings.accent_finish != "panels" &&
         settings.accent_finish != "plaster" &&
         settings.accent_finish != "brick" &&
         settings.accent_finish != "stone" &&
         settings.accent_finish != "wood" &&
         settings.accent_finish != "siding") ||
        !sketchcad::is_valid_hex_color(settings.accent_color))
      return std::nullopt;
    concept_settings.accent = WireAccent{
        settings.accent_side, settings.accent_finish, settings.accent_color};
  }
  if (settings.plinth_enabled) {
    if (!std::isfinite(settings.plinth_height) ||
        !std::isfinite(settings.plinth_thickness) ||
        !(settings.plinth_height > 0.0) || !(settings.plinth_thickness > 0.0) ||
        !sketchcad::is_valid_hex_color(settings.plinth_color))
      return std::nullopt;
    concept_settings.plinth =
        WirePlinth{settings.plinth_height, settings.plinth_thickness,
                   settings.plinth_color};
  }
  if (settings.terrace_enabled) {
    if ((settings.terrace_side != "front" && settings.terrace_side != "right" &&
         settings.terrace_side != "back" && settings.terrace_side != "left") ||
        !std::isfinite(settings.terrace_offset) ||
        !std::isfinite(settings.terrace_width) ||
        !std::isfinite(settings.terrace_depth) ||
        !std::isfinite(settings.terrace_height) ||
        settings.terrace_offset < 0.0 || !(settings.terrace_width > 0.0) ||
        !(settings.terrace_depth > 0.0) || !(settings.terrace_height > 200.0) ||
        settings.terrace_columns < 2 || settings.terrace_columns > 4)
      return std::nullopt;
    if (settings.terrace_steps < 0 || settings.terrace_steps > 3)
      return std::nullopt;
    concept_settings.terrace =
        WireTerrace{settings.terrace_side,      settings.terrace_offset,
                    settings.terrace_width,     settings.terrace_depth,
                    settings.terrace_height,    settings.terrace_columns,
                    settings.terrace_railing,   settings.terrace_steps,
                    settings.terrace_under_roof};
  }
  if (!sketchcad::is_valid_hex_color(settings.wall_color) ||
      !sketchcad::is_valid_hex_color(settings.roof_color) ||
      !sketchcad::is_valid_hex_color(settings.panel_color))
    return std::nullopt;
  concept_settings.wall_color = settings.wall_color;
  concept_settings.roof_color = settings.roof_color;
  concept_settings.panel_color = settings.panel_color;
  if (settings.wall_finish != "panels" && settings.wall_finish != "plaster" &&
      settings.wall_finish != "brick" && settings.wall_finish != "stone" &&
      settings.wall_finish != "wood" && settings.wall_finish != "siding")
    return std::nullopt;
  concept_settings.wall_finish = settings.wall_finish;
  if (!sketchcad::is_valid_hex_color(settings.trim_color)) return std::nullopt;
  concept_settings.trim_color = settings.trim_color;
  if (!settings.view_preset.empty())
    concept_settings.view_preset = settings.view_preset;
  if (settings.assumptions.size() > 16) return std::nullopt;
  for (const std::string& assumption : settings.assumptions) {
    if (assumption.size() > 500) return std::nullopt;
  }
  concept_settings.assumptions = settings.assumptions;
  if (settings.roof_type != "hip" && settings.roof_type != "gable")
    return std::nullopt;
  concept_settings.roof_type = settings.roof_type;
  concept_settings.gutter = settings.gutter_enabled;
  if (!settings.material_assignments.empty()) {
    std::map<std::string, std::string> assignments;
    for (const auto& [slot, material] : settings.material_assignments) {
      if (!sketchcad::find_house_material_slot(slot) || material.empty() ||
          material.size() > 64)
        return std::nullopt;
      assignments[slot] = material;
    }
    concept_settings.materials = std::move(assignments);
  }
  if (settings.photo_brief) {
    const HousePhotoBrief& brief = *settings.photo_brief;
    if ((brief.sky != "partly_cloudy" && brief.sky != "clear") ||
        (brief.light != "daylight" && brief.light != "golden" &&
         brief.light != "overcast") ||
        (brief.grass != "mixed" && brief.grass != "lush" &&
         brief.grass != "olive" && brief.grass != "dry" &&
         brief.grass != "dark") ||
        brief.trees < 0 || brief.trees > 8 ||
        (brief.environment != "garden" && brief.environment != "none"))
      return std::nullopt;
    WirePhotoBrief encoded_photo{brief.sky,        brief.light, brief.grass,
                                 brief.trees,      brief.fence, brief.garden,
                                 brief.environment};
    if (!brief.objects.empty()) {
      std::vector<WireSceneObject> objects;
      for (const HouseSceneObject& object : brief.objects) {
        objects.push_back(WireSceneObject{object.kind, object.x, object.y,
                                          object.width, object.depth,
                                          object.scale, object.rotation});
      }
      encoded_photo.objects = std::move(objects);
    }
    concept_settings.photo = std::move(encoded_photo);
  }
  wire.house.settings = std::move(concept_settings);
  if (house.facade.batten_type != "nfs" && house.facade.batten_type != "wood")
    return std::nullopt;
  {
    sketchcad::FacadeParams p = house.facade.params;
    p.metal_profile = house.facade.batten_type == "nfs";
    const sketchcad::FacadeLayout layout = sketchcad::layout_facade(p);
    if (!layout.error.empty()) return std::nullopt;
    WireFacade facade;
    facade.type = house.facade.batten_type;
    facade.wall_width = p.wall_width;
    facade.wall_height = p.wall_height;
    facade.wall_thickness = p.wall_thickness;
    facade.batten_width = p.batten_width;
    facade.batten_depth = p.batten_depth;
    facade.max_batten_step = p.max_batten_step;
    facade.bottom_gap = p.bottom_gap;
    facade.vent_gap = p.vent_gap;
    facade.panel_length = p.panel_length;
    facade.panel_height = p.panel_height;
    facade.panel_thickness = p.panel_thickness;
    facade.row_offset = p.row_offset;
    facade.corner_width = p.corner_width;
    facade.corner_thickness = p.corner_thickness;
    facade.expansion_gap = p.expansion_gap;
    facade.j_profile_size = p.j_profile_size;
    facade.j_profile_thickness = p.j_profile_thickness;
    facade.drip_cap_depth = p.drip_cap_depth;
    facade.drip_cap_height = p.drip_cap_height;
    facade.framing_width = p.framing_width;
    for (const FacadeOpening& opening : p.openings)
      facade.openings.push_back(WireFacadeOpening{
          opening.x, opening.y, opening.width, opening.height});
    if (house.facade.shape != "wall" && house.facade.shape != "house")
      return std::nullopt;
    if (!std::isfinite(house.facade.house_width) ||
        !std::isfinite(house.facade.house_depth) ||
        !(house.facade.house_width > 0.0) ||
        !(house.facade.house_depth > 0.0) || house.facade.active_wall < 0 ||
        house.facade.active_wall > 3)
      return std::nullopt;
    facade.shape = house.facade.shape;
    facade.house_width = house.facade.house_width;
    facade.house_depth = house.facade.house_depth;
    facade.active_wall = house.facade.active_wall;
    wire.house.facade = std::move(facade);
  }
  auto bytes = rfl::json::write(wire);
  if (bytes.size() > kProjectMaxBytes) return std::nullopt;
  return bytes;
}

ProjectDecodeResult decode_house_project(yyjson_val* root) {
  const auto invalid = ProjectError::kInvalidProject;
  auto parsed = rfl::json::read<WireHouseProject, rfl::NoExtraFields>(
      rfl::json::InputVarType(root));
  if (!parsed) return invalid;
  WireHouseProject wire = std::move(*parsed);
  if (wire.format != "SketchCAD" ||
      (wire.version != 38 && wire.version != 39 && wire.version != 40 &&
       wire.version != 41 && wire.version != 42 && wire.version != 43 &&
       wire.version != 44 && wire.version != 45 && wire.version != 46 &&
       wire.version != 47 && wire.version != 48 && wire.version != 49 &&
       wire.version != 50 && wire.version != 51 && wire.version != 52 &&
       wire.version != 53 && wire.version != 54 && wire.version != 55 &&
       wire.version != 56 && wire.version != 57 && wire.version != 58 &&
       wire.version != 59 && wire.version != 60 && wire.version != 61 &&
       wire.version != 62 && wire.version != 63 && wire.version != 64))
    return invalid;
  const bool component_only = wire.house.levels.empty() &&
                              wire.version >= 62 && wire.house.component;
  if (component_only) {
    if (wire.house.active != 0) return invalid;
  } else if (wire.house.active < 0 ||
             static_cast<std::size_t>(wire.house.active) >=
                 wire.house.levels.size()) {
    return invalid;
  }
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
    if (auto* error = std::get_if<ProjectError>(&decoded)) return *error;
    auto& plan = std::get<ProjectData>(decoded);
    if (plan.part || plan.house || plan.extrusion_height || plan.revision != 0)
      return invalid;
    HouseLevel level;
    level.name = source.name;
    level.elevation = source.elevation;
    level.height = source.height;
    level.wall_thickness = source.wall_thickness;
    level.plan = std::move(plan.sketch);
    if (wire.version >= 55 && !source.objects) return invalid;
    if (source.objects) {
      for (const WireHouseLevelObject& object : *source.objects) {
        HousePlanObject value;
        value.type_id = object.type_id;
        value.wall = object.wall;
        value.offset = object.offset;
        value.width = object.width;
        value.height = object.height;
        value.sill = object.sill;
        if (object.x) value.x = *object.x;
        if (object.y) value.y = *object.y;
        if (object.depth) value.depth = *object.depth;
        value.label = object.label;
        if (object.parameter_overrides)
          value.parameter_overrides = *object.parameter_overrides;
        if (object.script) value.script = *object.script;
        if (!valid_house_plan_object(value)) return invalid;
        level.objects.push_back(std::move(value));
      }
    }
    house.levels.push_back(std::move(level));
  }
  if (wire.version >= 39 && !wire.house.settings) return invalid;
  if (wire.version >= 40 && !wire.house.facade) return invalid;
  if (wire.house.settings) {
    const WireHouseConcept& concept_settings = *wire.house.settings;
    if (!std::isfinite(concept_settings.roof_height) ||
        concept_settings.roof_height <= 0.0 ||
        !std::isfinite(concept_settings.roof_overhang) ||
        concept_settings.roof_overhang < 0.0 ||
        !std::isfinite(concept_settings.slab_thickness) ||
        concept_settings.slab_thickness <= 0.0 ||
        concept_settings.openings.size() != 4)
      return invalid;
    house.settings.roof_enabled = concept_settings.roof_enabled;
    house.settings.roof_height = concept_settings.roof_height;
    house.settings.roof_overhang = concept_settings.roof_overhang;
    house.settings.slab_enabled = concept_settings.slab_enabled;
    house.settings.slab_thickness = concept_settings.slab_thickness;
    house.settings.facade_enabled = concept_settings.facade_enabled;
    for (std::size_t i = 0; i < 4; ++i) {
      for (const WireHouseOpening& opening : concept_settings.openings[i]) {
        if (!std::isfinite(opening.x) || !std::isfinite(opening.y) ||
            !std::isfinite(opening.width) || !std::isfinite(opening.height) ||
            opening.x < 0.0 || opening.y < 0.0 || opening.width <= 0.0 ||
            opening.height <= 0.0)
          return invalid;
        FacadeOpening out;
        out.x = opening.x;
        out.y = opening.y;
        out.width = opening.width;
        out.height = opening.height;
        house.settings.openings[i].push_back(out);
      }
    }
    if (concept_settings.chimney) {
      const WireChimney& source = *concept_settings.chimney;
      if (!std::isfinite(source.x) || !std::isfinite(source.y) ||
          !std::isfinite(source.width) || !std::isfinite(source.depth) ||
          !std::isfinite(source.height) || !(source.width > 0.0) ||
          !(source.depth > 0.0) || !(source.height > 0.0))
        return invalid;
      house.settings.chimney_enabled = true;
      house.settings.chimney_x = source.x;
      house.settings.chimney_y = source.y;
      house.settings.chimney_width = source.width;
      house.settings.chimney_depth = source.depth;
      house.settings.chimney_height = source.height;
    }
    if (concept_settings.accent) {
      const WireAccent& source = *concept_settings.accent;
      if ((source.side != "front" && source.side != "right" &&
           source.side != "back" && source.side != "left") ||
          (source.finish != "panels" && source.finish != "plaster" &&
           source.finish != "brick" && source.finish != "stone" &&
           source.finish != "wood" && source.finish != "siding") ||
          !sketchcad::is_valid_hex_color(source.color))
        return invalid;
      house.settings.accent_side = source.side;
      house.settings.accent_finish = source.finish;
      house.settings.accent_color = source.color;
    }
    if (concept_settings.plinth) {
      const WirePlinth& source = *concept_settings.plinth;
      if (!std::isfinite(source.height) || !std::isfinite(source.thickness) ||
          !(source.height > 0.0) || !(source.thickness > 0.0) ||
          !sketchcad::is_valid_hex_color(source.color))
        return invalid;
      house.settings.plinth_enabled = true;
      house.settings.plinth_height = source.height;
      house.settings.plinth_thickness = source.thickness;
      house.settings.plinth_color = source.color;
    }
    if (concept_settings.terrace) {
      const WireTerrace& source = *concept_settings.terrace;
      if ((source.side != "front" && source.side != "right" &&
           source.side != "back" && source.side != "left") ||
          !std::isfinite(source.offset) || !std::isfinite(source.width) ||
          !std::isfinite(source.depth) || !std::isfinite(source.height) ||
          source.offset < 0.0 || !(source.width > 0.0) ||
          !(source.depth > 0.0) || !(source.height > 200.0) ||
          source.columns < 2 || source.columns > 4)
        return invalid;
      house.settings.terrace_enabled = true;
      house.settings.terrace_side = source.side;
      house.settings.terrace_offset = source.offset;
      house.settings.terrace_width = source.width;
      house.settings.terrace_depth = source.depth;
      house.settings.terrace_height = source.height;
      house.settings.terrace_columns = source.columns;
      if (source.railing) house.settings.terrace_railing = *source.railing;
      if (source.steps) {
        if (*source.steps < 0 || *source.steps > 3) return invalid;
        house.settings.terrace_steps = *source.steps;
      }
      if (source.under_roof)
        house.settings.terrace_under_roof = *source.under_roof;
    }
    if (concept_settings.wall_color) {
      if (!sketchcad::is_valid_hex_color(*concept_settings.wall_color))
        return invalid;
      house.settings.wall_color = *concept_settings.wall_color;
    }
    if (concept_settings.roof_color) {
      if (!sketchcad::is_valid_hex_color(*concept_settings.roof_color))
        return invalid;
      house.settings.roof_color = *concept_settings.roof_color;
    }
    if (concept_settings.panel_color) {
      if (!sketchcad::is_valid_hex_color(*concept_settings.panel_color))
        return invalid;
      house.settings.panel_color = *concept_settings.panel_color;
    }
    if (concept_settings.wall_finish) {
      const std::string& finish = *concept_settings.wall_finish;
      if (finish != "panels" && finish != "plaster" && finish != "brick" &&
          finish != "stone" && finish != "wood" && finish != "siding")
        return invalid;
      house.settings.wall_finish = finish;
    }
    if (concept_settings.materials) {
      for (const auto& [slot, material] : *concept_settings.materials) {
        if (!sketchcad::find_house_material_slot(slot) || material.empty() ||
            material.size() > 64)
          return invalid;
        house.settings.material_assignments[slot] = material;
      }
    }
    if (concept_settings.photo) {
      const WirePhotoBrief& photo = *concept_settings.photo;
      if ((photo.sky != "partly_cloudy" && photo.sky != "clear") ||
          (photo.light != "daylight" && photo.light != "golden" &&
           photo.light != "overcast") ||
          (photo.grass != "mixed" && photo.grass != "lush" &&
           photo.grass != "olive" && photo.grass != "dry" &&
           photo.grass != "dark") ||
          photo.trees < 0 || photo.trees > 8 ||
          (photo.environment != "garden" && photo.environment != "none"))
        return invalid;
      HousePhotoBrief decoded_photo{photo.sky,        photo.light, photo.grass,
                                    photo.trees,      photo.fence, photo.garden,
                                    photo.environment};
      if (photo.objects) {
        for (const WireSceneObject& object : *photo.objects) {
          if ((object.kind != "tree" && object.kind != "shrub" &&
               object.kind != "boulder" && object.kind != "path" &&
               object.kind != "fence" && object.kind != "garden") ||
              !std::isfinite(object.x) || !std::isfinite(object.y) ||
              !std::isfinite(object.width) || !std::isfinite(object.depth) ||
              !std::isfinite(object.scale) || !std::isfinite(object.rotation) ||
              object.scale <= 0.0 || object.width < 0.0 || object.depth < 0.0) {
            return invalid;
          }
          const bool point = object.kind == "tree" || object.kind == "shrub" ||
                             object.kind == "boulder";
          if (!point && object.width <= 0.0) return invalid;
          if (object.kind == "path" || object.kind == "garden") {
            if (object.depth <= 0.0) return invalid;
          }
          decoded_photo.objects.push_back(
              HouseSceneObject{object.kind, object.x, object.y, object.width,
                               object.depth, object.scale, object.rotation});
        }
      }
      house.settings.photo_brief = std::move(decoded_photo);
    }
    if (concept_settings.trim_color) {
      if (!sketchcad::is_valid_hex_color(*concept_settings.trim_color))
        return invalid;
      house.settings.trim_color = *concept_settings.trim_color;
    }
    if (concept_settings.view_preset) {
      const std::string& preset = *concept_settings.view_preset;
      if (preset != "iso" && preset != "iso_left" && preset != "photo_left" &&
          preset != "top" && preset != "front" && preset != "left" &&
          preset != "right" && preset != "back" && preset != "frontz" &&
          preset != "backz" && preset != "backzup" && preset != "bottom" &&
          preset != "lefty" && preset != "righty" && preset != "isoy")
        return invalid;
      house.settings.view_preset = preset;
    }
    if (concept_settings.assumptions) {
      if (concept_settings.assumptions->size() > 16) return invalid;
      for (const std::string& assumption : *concept_settings.assumptions) {
        if (assumption.size() > 500) return invalid;
      }
      house.settings.assumptions = *concept_settings.assumptions;
    }
    if (concept_settings.roof_type) {
      if (*concept_settings.roof_type != "hip" &&
          *concept_settings.roof_type != "gable")
        return invalid;
      house.settings.roof_type = *concept_settings.roof_type;
    }
    if (concept_settings.gutter)
      house.settings.gutter_enabled = *concept_settings.gutter;
  }
  if (wire.house.facade) {
    const WireFacade& source = *wire.house.facade;
    if (source.type != "nfs" && source.type != "wood") return invalid;
    sketchcad::FacadeParams p;
    p.wall_width = source.wall_width;
    p.wall_height = source.wall_height;
    p.wall_thickness = source.wall_thickness;
    p.batten_width = source.batten_width;
    p.batten_depth = source.batten_depth;
    p.max_batten_step = source.max_batten_step;
    p.bottom_gap = source.bottom_gap;
    p.vent_gap = source.vent_gap;
    p.panel_length = source.panel_length;
    p.panel_height = source.panel_height;
    p.panel_thickness = source.panel_thickness;
    p.row_offset = source.row_offset;
    p.corner_width = source.corner_width;
    p.corner_thickness = source.corner_thickness;
    p.expansion_gap = source.expansion_gap;
    p.j_profile_size = source.j_profile_size;
    p.j_profile_thickness = source.j_profile_thickness;
    p.drip_cap_depth = source.drip_cap_depth;
    p.drip_cap_height = source.drip_cap_height;
    p.framing_width = source.framing_width;
    p.metal_profile = source.type == "nfs";
    for (const WireFacadeOpening& opening : source.openings) {
      if (!std::isfinite(opening.x) || !std::isfinite(opening.y) ||
          !std::isfinite(opening.width) || !std::isfinite(opening.height) ||
          opening.width <= 0.0 || opening.height <= 0.0)
        return invalid;
      FacadeOpening out;
      out.x = opening.x;
      out.y = opening.y;
      out.width = opening.width;
      out.height = opening.height;
      p.openings.push_back(out);
    }
    const sketchcad::FacadeLayout layout = sketchcad::layout_facade(p);
    if (!layout.error.empty()) return invalid;
    house.facade.batten_type = source.type;
    house.facade.params = p;
    if (source.shape) {
      if (*source.shape != "wall" && *source.shape != "house") return invalid;
      house.facade.shape = *source.shape;
    }
    if (source.house_width) {
      if (!std::isfinite(*source.house_width) || !(*source.house_width > 0.0))
        return invalid;
      house.facade.house_width = *source.house_width;
    }
    if (source.house_depth) {
      if (!std::isfinite(*source.house_depth) || !(*source.house_depth > 0.0))
        return invalid;
      house.facade.house_depth = *source.house_depth;
    }
    if (source.active_wall) {
      if (*source.active_wall < 0 || *source.active_wall > 3) return invalid;
      house.facade.active_wall = *source.active_wall;
    }
  }
  if (wire.version < 62 &&
      (wire.house.component || wire.house.project_parameters))
    return invalid;
  if (wire.house.component) {
    house.component_root = decode_component(*wire.house.component);
    std::size_t component_count = 0;
    if (!valid_component_instance(*house.component_root, true, 0,
                                  &component_count))
      return invalid;
    if (wire.version < 63 && component_tree_has_anchor(*house.component_root))
      return invalid;
    if (wire.version < 64 &&
        component_tree_has_root_anchors(*house.component_root))
      return invalid;
  }
  if (wire.house.project_parameters) {
    if (!valid_project_parameters(*wire.house.project_parameters))
      return invalid;
    house.project_parameters = *wire.house.project_parameters;
  }
  ProjectData project;
  if (!house.levels.empty())
    project.sketch = house.levels[house.active_level].plan;
  project.revision = revision;
  project.house = std::move(house);
  return project;
}

}  // namespace sketchcad
