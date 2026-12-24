#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "sketchcad/parameters.h"

namespace sketchcad {

// A named local frame of a component. The axes are orthonormal and
// right-handed; the origin is in the component's local millimetres.
struct HouseComponentAnchor {
  std::string id;
  std::array<double, 3> origin{0, 0, 0};
  std::array<double, 3> x_axis{1, 0, 0};
  std::array<double, 3> y_axis{0, 1, 0};
  std::array<double, 3> z_axis{0, 0, 1};
  // Optional expressions evaluated against the instance's resolved parameters.
  std::optional<std::array<std::string, 3>> origin_expressions;
  std::optional<std::array<std::string, 3>> x_expressions;
  std::optional<std::array<std::string, 3>> y_expressions;
  std::optional<std::array<std::string, 3>> z_expressions;
  bool operator==(const HouseComponentAnchor&) const = default;
};

// One declared dependency of a component. M1 requires the exact version.
struct HouseComponentUse {
  std::string id;
  std::string component;
  std::string version;
  bool operator==(const HouseComponentUse&) const = default;
};

// A component definition loaded from component.json and its .sketchcad
// source. Parameters come from the model's parameter_specs; defaults are
// evaluated from its parameters.
struct HouseComponentDefinition {
  std::string id;
  std::string version;
  std::string title;
  std::string category;
  std::string source;
  std::filesystem::path source_path;
  std::string legacy_object_id;
  std::vector<PartParameterSpec> parameters;
  std::vector<PartParameter> parameter_expressions;
  std::map<std::string, double> parameter_defaults;
  std::vector<HouseComponentAnchor> anchors;
  std::vector<std::string> material_slots;
  std::vector<HouseComponentUse> uses;
  bool operator==(const HouseComponentDefinition&) const = default;
};

struct HouseComponentError {
  std::string message;
  std::string instance_path;
  std::string parameter;
  bool operator==(const HouseComponentError&) const = default;
};

// An instance in a component tree. `parameters` holds override expressions and
// `materials` holds material-slot overrides. `use` is empty only for the root.
struct HouseComponentInstance {
  std::string id;
  std::string use;
  std::string component_id;
  std::string version;
  std::map<std::string, std::string> parameters;
  std::map<std::string, std::string> materials;
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
  std::string anchor;
  // Only root containers carry anchors (M6b4).
  std::vector<HouseComponentAnchor> anchors;
  std::vector<HouseComponentInstance> children;
  bool operator==(const HouseComponentInstance&) const = default;
};

struct ResolvedHouseComponent {
  std::string instance_id;
  std::string use;
  std::string component_id;
  std::string version;
  std::map<std::string, double> parameters;
  std::map<std::string, std::string> materials;
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
  std::string anchor;
  std::vector<HouseComponentAnchor> anchors;
  std::vector<ResolvedHouseComponent> children;
  bool operator==(const ResolvedHouseComponent&) const = default;
};

using HouseComponentResolveResult =
    std::variant<ResolvedHouseComponent, HouseComponentError>;
using HouseComponentChildrenResolveResult =
    std::variant<std::vector<ResolvedHouseComponent>, HouseComponentError>;

// File-backed component library. Definitions are sorted by (id, version).
// Versions are not resolved automatically: callers ask for an exact pair.
class HouseComponentLibrary {
 public:
  HouseComponentLibrary() = default;
  explicit HouseComponentLibrary(
      std::vector<HouseComponentDefinition> components);

  const std::vector<HouseComponentDefinition>& components() const {
    return components_;
  }
  const HouseComponentDefinition* find(std::string_view id,
                                       std::string_view version) const;
  const HouseComponentDefinition* find_legacy_object_id(
      std::string_view legacy_object_id) const;

 private:
  std::vector<HouseComponentDefinition> components_;
};

HouseComponentResolveResult resolve_house_component_instance(
    const HouseComponentInstance& instance,
    const HouseComponentLibrary& library,
    const ParameterValues& project_parameters = {});
// Resolves top-level children of an empty-component root container. Each child
// keeps its alias in `use`; ids/uses must be unique.
HouseComponentChildrenResolveResult resolve_house_component_children(
    const HouseComponentInstance& container,
    const HouseComponentLibrary& library,
    const ParameterValues& project_parameters = {});

// Recursively scans root for component.json, validates manifests and sources,
// checks declared dependencies and cycles, and returns the loaded library.
std::variant<HouseComponentLibrary, HouseComponentError>
load_house_component_library(const std::filesystem::path& root);

}  // namespace sketchcad
