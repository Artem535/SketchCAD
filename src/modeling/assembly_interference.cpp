#include "sketchcad/assembly_interference.h"

#include <BRepAlgoAPI_Common.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Standard_Failure.hxx>

#include <array>
#include <cmath>
#include <optional>
#include <vector>

#include "sketchcad/assembly_geometry.h"

namespace sketchcad {
namespace {

bool aabb_overlap(const std::array<double, 6>& a,
                  const std::array<double, 6>& b) {
  constexpr double kBoundsTolerance = 1e-7;
  return a[3] > b[0] + kBoundsTolerance &&
         b[3] > a[0] + kBoundsTolerance &&
         a[4] > b[1] + kBoundsTolerance &&
         b[4] > a[1] + kBoundsTolerance &&
         a[5] > b[2] + kBoundsTolerance &&
         b[5] > a[2] + kBoundsTolerance;
}

}  // namespace

std::vector<AssemblyInterference> find_assembly_interference(
    std::span<const AssemblyCheckShape> components, double volume_tolerance) {
  std::vector<AssemblyInterference> result;
  if (components.size() < 2 || !std::isfinite(volume_tolerance) ||
      volume_tolerance < 0)
    return result;
  std::vector<std::optional<std::array<double, 6>>> bounds(components.size());
  for (std::size_t index = 0; index < components.size(); ++index)
    bounds[index] = shape_bounds(components[index].shape);
  for (std::size_t first = 0; first < components.size(); ++first) {
    if (!bounds[first]) continue;
    for (std::size_t second = first + 1; second < components.size(); ++second) {
      if (!bounds[second] || !aabb_overlap(*bounds[first], *bounds[second]))
        continue;
      if (!components[first].exact || !components[second].exact) {
        result.push_back({first, second, 0.0, false});
        continue;
      }
      try {
        BRepAlgoAPI_Common common(components[first].shape,
                                  components[second].shape);
        common.SetNonDestructive(true);
        common.Build();
        if (!common.IsDone() || common.HasErrors()) {
          result.push_back({first, second, 0.0, false});
          continue;
        }
        GProp_GProps properties;
        BRepGProp::VolumeProperties(common.Shape(), properties);
        const double volume = properties.Mass();
        if (!std::isfinite(volume) || volume <= volume_tolerance) continue;
        result.push_back({first, second, volume, true});
      } catch (const Standard_Failure&) {
        result.push_back({first, second, 0.0, false});
      }
    }
  }
  return result;
}

}  // namespace sketchcad
