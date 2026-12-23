#pragma once

#include <TopoDS_Shape.hxx>
#include <array>
#include <cstddef>
#include <map>
#include <string>
#include <variant>
#include <vector>

#include "sketchcad/house_component.h"

namespace sketchcad {

// One node of the composed component tree. `shape` is the local geometry of
// this component without children; children carry their own transforms.
struct HouseComponentGeometry {
  std::string instance_id;
  std::string use;
  std::string component_id;
  std::string version;
  TopoDS_Shape shape;
  std::map<std::string, std::string> materials;
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
  // Row-major effective rotation basis. Composition uses this instead of
  // Euler angles so anchor frames compose without gimbal conversion.
  std::array<double, 9> basis{1, 0, 0, 0, 1, 0, 0, 0, 1};
  std::string anchor;
  std::vector<HouseComponentGeometry> children;
};

using HouseComponentBuildResult =
    std::variant<HouseComponentGeometry, HouseComponentError>;

// Builds local component shapes from their .sketchcad sources and recursively
// composes resolved children. Local shapes are cached by component version,
// source path and resolved numeric parameters.
class HouseComponentBuilder {
 public:
  HouseComponentBuildResult build(const ResolvedHouseComponent& instance,
                                  const HouseComponentLibrary& library);
  HouseComponentBuildResult build_container(
      const HouseComponentInstance& container,
      const HouseComponentLibrary& library,
      const ParameterValues& project_parameters = {});
  std::size_t cache_size() const;
  void clear_cache();

 private:
  HouseComponentBuildResult build_node(const ResolvedHouseComponent& instance,
                                       const HouseComponentLibrary& library,
                                       const std::string& parent_path);
  std::map<std::string, TopoDS_Shape> local_shapes_;
};

// Returns a compound of each node's transformed local shape and its children.
// Each node's translation/rotation applies to the whole subtree.
TopoDS_Shape compose_house_component_shape(
    const HouseComponentGeometry& geometry);

// Flattens the tree into nodes with world-space basis/translation and no
// children. Local shapes are unchanged, so callers can colour and compose
// each node separately.
std::vector<HouseComponentGeometry> flatten_house_component_geometry(
    const HouseComponentGeometry& geometry);

}  // namespace sketchcad
