#ifndef SKETCHCAD_HOUSE_OBJECT_LIBRARY_H
#define SKETCHCAD_HOUSE_OBJECT_LIBRARY_H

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
};

struct HouseObjectType {
  std::string id;
  std::string title;
  HouseObjectFamily family = HouseObjectFamily::kOther;
  HouseObjectPlacement placement = HouseObjectPlacement::kFloorPlan;
  std::string symbol;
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

}  // namespace sketchcad

#endif  // SKETCHCAD_HOUSE_OBJECT_LIBRARY_H
