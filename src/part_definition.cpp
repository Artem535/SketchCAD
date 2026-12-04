#include "sketchcad/part_definition.h"

#include <map>
#include <set>
#include <cmath>

#include "sketchcad/part_feature.h"
#include "sketchcad/sketch_profile.h"
#include "sketchcad/solver.h"

namespace sketchcad {
bool valid_part_definition(const PartDefinition& definition) {
  if (definition.features.empty()) return false;
  const auto* root = std::get_if<PartSketch>(&definition.features.front().operation);
  // The base sketch cannot follow a solid; it is a model datum plane.
  if (!root || !root->support.is_plane() || !plane_frame(root->support.datum))
    return false;
  std::set<FeatureId> ids;
  std::map<FeatureId, const PartSketch*> sketches;
  FeatureId tip = 0;
  const auto profile = [](const Sketch& s) {
    const auto p = analyze_profiles(s);
    return p.ready_for_extrude() && p.faces.size() == 1;
  };
  for (const auto& f : definition.features) {
    if (f.id == 0 || !ids.insert(f.id).second) return false;
    if (const auto* s = std::get_if<PartSketch>(&f.operation)) {
      if (s->support.is_body() && (!tip || s->support.support != tip)) return false;
      // A datum-plane sketch cannot branch an existing single-body chain.
      if (s->support.is_plane() && tip) return false;
      if (check_constraints(s->sketch).status != SolveStatus::kSolved) return false;
      sketches.emplace(f.id, s);
    } else if (const auto* e = std::get_if<PartExtrusion>(&f.operation)) {
      const auto it = sketches.find(e->sketch);
      if (tip || it == sketches.end() || it->second->support.is_body() ||
          e->sketch != definition.features.front().id ||
          !valid_extrusion_height(e->height) || !profile(it->second->sketch))
        return false;
      tip = f.id;
    } else if (const auto* fillet = std::get_if<PartFilletAllEdges>(&f.operation)) {
      if (!tip || fillet->body != tip || !std::isfinite(fillet->radius) || fillet->radius <= 0)
        return false;
      tip = f.id;
    } else if (const auto* fillet = std::get_if<PartFilletEdges>(&f.operation)) {
      // Range checks are structural because references are normalized values;
      // exact resolution against the kernel body happens at rebuild time.
      if (!tip || fillet->body != tip || !std::isfinite(fillet->radius) ||
          fillet->radius <= 0 || fillet->edges.empty())
        return false;
      for (const auto& edge : fillet->edges)
        for (const double value : edge)
          if (!std::isfinite(value) || value < 0 || value > 1) return false;
      tip = f.id;
    } else if (const auto* c = std::get_if<PartBoundedCut>(&f.operation)) {
      const auto it = sketches.find(c->sketch);
      if (!tip || c->body != tip || it == sketches.end() ||
          !it->second->support.is_body() || it->second->support.support != c->body ||
          !valid_extrusion_height(c->depth) || !profile(it->second->sketch))
        return false;
      tip = f.id;
    } else {
      const auto& through = std::get<PartThroughCut>(f.operation);
      const auto it = sketches.find(through.sketch);
      if (!tip || through.body != tip || it == sketches.end() ||
          !it->second->support.is_body() ||
          it->second->support.support != through.body ||
          !profile(it->second->sketch))
        return false;
      tip = f.id;
    }
  }
  return tip != 0 || definition.features.size() == 1;
}

std::optional<double> part_height(const PartDefinition& definition) {
  for (const auto& f : definition.features)
    if (const auto* e = std::get_if<PartExtrusion>(&f.operation)) return e->height;
  return std::nullopt;
}
}  // namespace sketchcad
