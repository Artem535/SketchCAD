#ifndef SKETCHCAD_HOUSE_OBJECT_LIBRARY_H
#define SKETCHCAD_HOUSE_OBJECT_LIBRARY_H

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace sketchcad {

// A house object is a typed, reusable library item. The plan stores an
// instance by type id; 2D and 3D consumers both resolve the same description.
enum class HouseObjectFamily {
  kOpening,
  kColumn,
  kRoof,
  kPorch,
  kStructure,
  kDrainage,
  kChimney,
  kFinish,
  kOther,
};

enum class HouseObjectPlacement {
  kWall,
  kFloorPlan,
  kRoof,
  kFacade,
  kHouse,
};

struct HouseObjectParameter {
  std::string id;
  std::string unit;
  double default_value = 0.0;
  double min_value = 0.0;
  double max_value = 0.0;
  std::string label;
  std::string type;
  std::string role;
  bool favorite = false;
  std::string group;
  int order = 0;
};

// An instance placed in a floor plan. The library type defines the geometry
// and parameters; the instance stores only the chosen type and placement.
struct HousePlanObject {
  std::string type_id;
  int wall = -1;
  double offset = 0.0;
  double width = 0.0;
  double height = 0.0;
  double sill = 0.0;
  // Floor-plan objects use a footprint center and depth in plan millimetres.
  double x = 0.0;
  double y = 0.0;
  double depth = 0.0;
  std::string label;
  std::map<std::string, std::string> parameter_overrides;
  // Per-instance OpenSCAD-subset script for the generic script_object type.
  std::string script;
};

struct HouseObjectType {
  std::string id;
  std::string title;
  HouseObjectFamily family = HouseObjectFamily::kOther;
  HouseObjectPlacement placement = HouseObjectPlacement::kFloorPlan;
  std::string symbol;
  // .sketchcad source file; the 3D builder will load this geometry.
  std::string source;
  // Legacy id retained while the file-backed 3D builder is not wired yet.
  std::string builder;
  bool cuts_opening = false;
  std::vector<HouseObjectParameter> parameters;
};

// Built-in catalog of the house plugin. It is data only: UI symbols and 3D
// builders are referenced by stable ids and resolved by their consumers.
const std::vector<HouseObjectType>& house_object_library();

// Returns nullptr for an unknown or empty id.
const HouseObjectType* find_house_object_type(std::string_view id);

bool valid_house_object_type(const HouseObjectType& type);

// A plan object must use a known library type. Wall objects need a non-negative
// wall index; floor-plan objects may use wall == -1.
bool valid_house_plan_object(const HousePlanObject& object);

}  // namespace sketchcad

#endif  // SKETCHCAD_HOUSE_OBJECT_LIBRARY_H
