#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "sketchcad/facade_layout.h"
#include "sketchcad/house_component.h"
#include "sketchcad/house_object_library.h"
#include "sketchcad/sketch.h"

namespace sketchcad {

// One storey of a house. The floor plan is an ordinary Sketch edited with the
// Sketch workspace tools (house-plan.adoc). Elevation, height and wall
// thickness are millimetres in the house coordinate system.
struct HouseLevel {
  std::string name;
  double elevation = 0.0;
  double height = 3000.0;
  double wall_thickness = 200.0;
  Sketch plan;
  std::vector<HousePlanObject> objects;
};

// A straight wall derived from one non-construction line of a floor plan.
// start/end are the wall axis in plan coordinates; base_z/top_z are absolute
// house elevations.
struct PlanWall {
  Position start{0, 0};
  Position end{0, 0};
  double thickness = 0.0;
  double base_z = 0.0;
  double top_z = 0.0;
};

// Concept settings of the house (stage 4). They are display/design state, not
// a construction project. The project stores facade parameters separately
// (HouseProject::facade), also as a visual POC.
// A model-controlled hero object in the final photograph. Coordinates are
// house plan millimetres; width/depth are millimetres, rotation is degrees.
struct HouseSceneObject {
  std::string kind;
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double depth = 0.0;
  double scale = 1.0;
  double rotation = 0.0;
};

struct HousePhotoBrief {
  std::string sky = "partly_cloudy";
  std::string light = "daylight";
  std::string grass = "mixed";
  int trees = 3;
  bool fence = true;
  bool garden = true;
  std::string environment = "garden";
  std::vector<HouseSceneObject> objects;
};

struct HouseConceptSettings {
  bool roof_enabled = false;
  double roof_height = 2500.0;
  double roof_overhang = 500.0;
  bool slab_enabled = false;
  double slab_thickness = 300.0;
  bool facade_enabled = false;
  std::array<std::vector<FacadeOpening>, 4> openings;
  // POC chimney on a single-storey rectangular roof. x/y are the centre in
  // plan coordinates; height is the top above the roof ridge.
  bool chimney_enabled = false;
  double chimney_x = 0.0;
  double chimney_y = 0.0;
  double chimney_width = 500.0;
  double chimney_depth = 500.0;
  double chimney_height = 600.0;
  // POC covered terrace, only for a single rectangular plan.
  bool terrace_enabled = false;
  std::string terrace_side = "front";
  double terrace_offset = 0.0;
  double terrace_width = 4000.0;
  double terrace_depth = 3000.0;
  double terrace_height = 2800.0;
  int terrace_columns = 4;
  bool terrace_railing = false;
  int terrace_steps = 0;
  bool terrace_under_roof = false;
  // Finish colours (#RRGGBB), applied as base colours in OCCT and Filament.
  std::string wall_color = "#b9ad99";
  std::string roof_color = "#a34d3d";
  std::string panel_color = "#d9d0bd";
  // panels/plaster/brick/stone/wood.
  std::string wall_finish = "panels";
  // hip or gable.
  std::string roof_type = "hip";
  std::string accent_side = "none";
  std::string accent_finish = "stone";
  std::string accent_color = "#8a8175";
  std::string trim_color = "#f0ede6";
  std::string view_preset = "iso";
  bool plinth_enabled = false;
  double plinth_height = 500.0;
  double plinth_thickness = 80.0;
  std::string plinth_color = "#6f6a60";
  // Material library assignments: slot id -> material id. Empty means the
  // legacy colour/finish rendering for that slot.
  std::map<std::string, std::string> material_assignments;
  std::optional<HousePhotoBrief> photo_brief;
  bool gutter_enabled = false;
  // Explicit assumptions for hidden sides/dimensions from a single photo.
  std::vector<std::string> assumptions{
      "Скрытые стороны и недостающие размеры восстановлены по видимой части "
      "фото и приняты условно."};
};

struct HouseFacadeSettings {
  FacadeParams params;
  std::string batten_type = "nfs";
  std::string shape = "wall";
  double house_width = 6000.0;
  double house_depth = 8000.0;
  int active_wall = 0;
  HouseFacadeSettings() {
    params.metal_profile = true;
    params.batten_width = 40.0;
    params.batten_depth = 40.0;
  }
};

struct HouseProject {
  std::vector<HouseLevel> levels;
  std::size_t active_level = 0;
  HouseConceptSettings settings;
  HouseFacadeSettings facade;
  // Optional component-based source model. Legacy projects keep only levels.
  std::optional<HouseComponentInstance> component_root;
  ParameterValues project_parameters;
};

struct HouseWalls {
  std::vector<PlanWall> walls;
  std::string error;

  bool ok() const { return error.empty(); }
};

// Converts one floor plan to walls. Every non-construction line is one wall
// axis; construction geometry is ignored. Other non-construction curve
// entities are rejected instead of being silently dropped.
HouseWalls build_level_walls(const HouseLevel& level);

// Converts all storeys to walls on their own elevations. Stops and returns the
// first level error (prefixed with its index) without a partial result.
HouseWalls build_house_walls(const std::vector<HouseLevel>& levels);

}  // namespace sketchcad
