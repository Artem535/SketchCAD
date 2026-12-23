#include "house/house_component_audit.h"

#include <BRepBndLib.hxx>
#include <Bnd_Box.hxx>

#include <cmath>
#include <set>
#include <variant>

#include "house/house_component_builder.h"

namespace sketchcad {
namespace {

void collect_geometry(const HouseComponentGeometry& geometry,
                      std::set<std::string>* unique, int* instances,
                      int* anchored) {
  if (!geometry.component_id.empty()) {
    ++*instances;
    unique->insert(geometry.component_id + "@" + geometry.version);
    if (!geometry.anchor.empty()) ++*anchored;
  }
  for (const HouseComponentGeometry& child : geometry.children)
    collect_geometry(child, unique, instances, anchored);
}

}  // namespace

HouseComponentAudit audit_house_components(
    const HouseProject& house, const HouseComponentLibrary& library) {
  HouseComponentAudit audit;
  if (!house.component_root) {
    audit.ok = true;
    audit.warnings.push_back("no_components");
    return audit;
  }
  HouseComponentBuilder builder;
  HouseComponentBuildResult built;
  if (house.component_root->component_id.empty()) {
    built = builder.build_container(*house.component_root, library,
                                    house.project_parameters);
  } else {
    const auto resolved = resolve_house_component_instance(
        *house.component_root, library, house.project_parameters);
    if (const auto* failure = std::get_if<HouseComponentError>(&resolved)) {
      audit.error = failure->message;
      return audit;
    }
    built = builder.build(std::get<ResolvedHouseComponent>(resolved), library);
  }
  if (const auto* failure = std::get_if<HouseComponentError>(&built)) {
    audit.error = failure->message;
    return audit;
  }
  const HouseComponentGeometry& geometry =
      std::get<HouseComponentGeometry>(built);
  std::set<std::string> unique;
  collect_geometry(geometry, &unique, &audit.instances,
                   &audit.anchored_instances);
  audit.unique_components = static_cast<int>(unique.size());
  const TopoDS_Shape shape = compose_house_component_shape(geometry);
  if (!shape.IsNull()) {
    Bnd_Box box;
    BRepBndLib::Add(shape, box);
    if (!box.IsVoid()) {
      box.Get(audit.min[0], audit.min[1], audit.min[2], audit.max[0],
              audit.max[1], audit.max[2]);
      audit.has_bounds = std::isfinite(audit.min[0]) &&
                         std::isfinite(audit.min[1]) &&
                         std::isfinite(audit.min[2]) &&
                         std::isfinite(audit.max[0]) &&
                         std::isfinite(audit.max[1]) &&
                         std::isfinite(audit.max[2]);
      if (!audit.has_bounds) {
        audit.error = "non_finite_component_bounds";
        return audit;
      }
    }
  }
  audit.ok = true;
  return audit;
}

}  // namespace sketchcad
