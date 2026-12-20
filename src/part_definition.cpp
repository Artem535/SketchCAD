#include "sketchcad/part_definition.h"

#include "sketchcad/sketch_text.h"

#include <deque>

#include "sketchcad/dimension_parameters.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <set>

#include "sketchcad/part_feature.h"
#include "sketchcad/script_model.h"
#include "sketchcad/sketch_profile.h"
#include "sketchcad/solver.h"

namespace sketchcad {
namespace {
void collect_references(const PartFeature& feature,
                        std::vector<FeatureId>& references) {
  if (const auto* sketch = std::get_if<PartSketch>(&feature.operation)) {
    if (sketch->support.is_body() || sketch->support.is_face())
      references.push_back(sketch->support.support);
  } else if (const auto* extrusion =
                 std::get_if<PartExtrusion>(&feature.operation)) {
    references.push_back(extrusion->sketch);
  } else if (const auto* cut =
                 std::get_if<PartBoundedCut>(&feature.operation)) {
    references.push_back(cut->sketch);
    references.push_back(cut->body);
  } else if (const auto* text =
                 std::get_if<PartSketchText>(&feature.operation)) {
    if (text->body) references.push_back(text->body);
  } else if (const auto* mirror =
                 std::get_if<PartSketchMirror>(&feature.operation)) {
    references.push_back(mirror->source);
  } else if (const auto* pattern =
                 std::get_if<PartSketchPattern>(&feature.operation)) {
    references.push_back(pattern->source);
  } else if (const auto* boolean =
                 std::get_if<PartBoolean>(&feature.operation)) {
    references.push_back(boolean->body_a);
    references.push_back(boolean->body_b);
  } else if (const auto* emboss =
                 std::get_if<PartEmboss>(&feature.operation)) {
    references.push_back(emboss->sketch);
    references.push_back(emboss->body);
  } else if (const auto* cut =
                 std::get_if<PartThroughCut>(&feature.operation)) {
    references.push_back(cut->sketch);
    references.push_back(cut->body);
  } else if (const auto* fillet =
                 std::get_if<PartFilletAllEdges>(&feature.operation)) {
    references.push_back(fillet->body);
  } else if (const auto* fillet =
                 std::get_if<PartFilletEdges>(&feature.operation)) {
    references.push_back(fillet->body);
  } else if (const auto* chamfer =
                 std::get_if<PartChamferAllEdges>(&feature.operation)) {
    references.push_back(chamfer->body);
  } else if (const auto* chamfer =
                 std::get_if<PartChamferEdges>(&feature.operation)) {
    references.push_back(chamfer->body);
  } else if (const auto* shell =
                 std::get_if<PartShell>(&feature.operation)) {
    references.push_back(shell->body);
  } else if (const auto* box =
                 std::get_if<PartBoxPrimitive>(&feature.operation)) {
    if (box->body != 0) references.push_back(box->body);
  } else if (const auto* ellipsoid =
                 std::get_if<PartEllipsoidPrimitive>(&feature.operation)) {
    if (ellipsoid->body != 0) references.push_back(ellipsoid->body);
  } else if (const auto* cylinder =
                 std::get_if<PartCylinderPrimitive>(&feature.operation)) {
    if (cylinder->body != 0) references.push_back(cylinder->body);
  } else if (const auto* torus =
                 std::get_if<PartTorusPrimitive>(&feature.operation)) {
    if (torus->body != 0) references.push_back(torus->body);
  } else if (const auto* wool =
                 std::get_if<PartWoolPrimitive>(&feature.operation)) {
    references.push_back(wool->body);
  } else if (const auto* mirror = std::get_if<PartMirror>(&feature.operation)) {
    references.push_back(mirror->body);
  } else if (const auto* pattern =
                 std::get_if<PartPattern>(&feature.operation)) {
    references.push_back(pattern->body);
  } else if (const auto* mirror =
                 std::get_if<PartBodyMirror>(&feature.operation)) {
    references.push_back(mirror->body);
  } else if (const auto* pattern =
                 std::get_if<PartBodyPattern>(&feature.operation)) {
    references.push_back(pattern->body);
  }
}
}  // namespace

bool erase_feature(PartDefinition& definition, FeatureId id) {
  const bool present = std::any_of(
      definition.features.begin(), definition.features.end(),
      [id](const PartFeature& feature) { return feature.id == id; });
  if (!present) return false;
  std::set<FeatureId> removed{id};
  bool changed = true;
  while (changed) {
    changed = false;
    for (const auto& feature : definition.features) {
      if (removed.contains(feature.id)) continue;
      std::vector<FeatureId> references;
      collect_references(feature, references);
      for (const FeatureId reference : references) {
        if (removed.contains(reference)) {
          removed.insert(feature.id);
          changed = true;
          break;
        }
      }
    }
  }
  definition.features.erase(
      std::remove_if(definition.features.begin(), definition.features.end(),
                     [&removed](const PartFeature& feature) {
                       return removed.contains(feature.id);
                     }),
      definition.features.end());
  definition.assembly.bodies.erase(
      std::remove_if(definition.assembly.bodies.begin(),
                     definition.assembly.bodies.end(),
                     [&removed](const AssemblyPlacement& placement) {
                       return removed.contains(placement.body);
                     }),
      definition.assembly.bodies.end());
  return true;
}

namespace {

bool finite3(const std::array<double, 3>& values) {
  return std::isfinite(values[0]) && std::isfinite(values[1]) &&
         std::isfinite(values[2]);
}

bool valid_reference_geometry(const AssemblyReference& reference) {
  if (reference.kind == AssemblyReferenceKind::kNone) return true;
  if (!finite3(reference.point)) return false;
  if (reference.kind == AssemblyReferenceKind::kPoint) return true;
  const double length =
      std::sqrt(reference.direction[0] * reference.direction[0] +
                reference.direction[1] * reference.direction[1] +
                reference.direction[2] * reference.direction[2]);
  return finite3(reference.direction) && length > 1e-9;
}

bool reference_pair_aligned(const AssemblyConstraint& constraint) {
  if (!valid_reference_geometry(constraint.first_reference) ||
      !valid_reference_geometry(constraint.second_reference))
    return false;
  const bool first = constraint.first_reference.kind !=
                     AssemblyReferenceKind::kNone;
  const bool second = constraint.second_reference.kind !=
                      AssemblyReferenceKind::kNone;
  if (!first && !second) return true;
  if (!first || !second) return false;
  if (constraint.kind == AssemblyConstraintKind::kCoincident) {
    return (constraint.first_reference.kind ==
                AssemblyReferenceKind::kPoint &&
            constraint.second_reference.kind ==
                AssemblyReferenceKind::kPoint) ||
           (constraint.first_reference.kind ==
                AssemblyReferenceKind::kPlane &&
            constraint.second_reference.kind ==
                AssemblyReferenceKind::kPlane);
  }
  if (constraint.kind == AssemblyConstraintKind::kCoaxial) {
    return constraint.first_reference.kind ==
               AssemblyReferenceKind::kAxis &&
           constraint.second_reference.kind ==
               AssemblyReferenceKind::kAxis;
  }
  return false;
}

}  // namespace

bool valid_assembly_reference_pair(const AssemblyConstraint& constraint) {
  return reference_pair_aligned(constraint);
}

bool valid_part_definition(const PartDefinition& definition) {
  if (!std::isfinite(definition.clearance) || definition.clearance < 0 ||
      definition.clearance > 100)
    return false;
  if (definition.features.empty() && definition.assembly.models.empty())
    return false;
  const auto evaluated = evaluate_parameters(definition.parameters);
  if (!std::holds_alternative<ParameterValues>(evaluated)) return false;
  {
    std::set<std::string> parameter_names;
    for (const auto& parameter : definition.parameters)
      parameter_names.insert(parameter.name);
    std::set<std::string> spec_names;
    for (const auto& spec : definition.parameter_specs) {
      if (!valid_parameter_name(spec.name) ||
          parameter_names.find(spec.name) == parameter_names.end() ||
          !spec_names.insert(spec.name).second)
        return false;
      if (spec.step && (!std::isfinite(*spec.step) || *spec.step <= 0.0))
        return false;
      if (spec.minimum && !std::isfinite(*spec.minimum)) return false;
      if (spec.maximum && !std::isfinite(*spec.maximum)) return false;
      if (spec.minimum && spec.maximum && *spec.minimum > *spec.maximum)
        return false;
      if (spec.type == PartParameterType::kEnum) {
        if (spec.enum_values.empty()) return false;
        std::set<std::string> values;
        for (const auto& value : spec.enum_values)
          if (!values.insert(value).second) return false;
      } else if (!spec.enum_values.empty()) {
        return false;
      }
    }
  }
  const auto& parameter_values = std::get<ParameterValues>(evaluated);
  if (validate_parameter_values(definition.parameter_specs, parameter_values))
    return false;
  {
    PartDefinition bound = definition;
    if (!apply_parameter_bindings(bound, parameter_values)) return false;
  }
  const auto resolved = [&](const Length& value) {
    const auto result = value.resolve(parameter_values);
    if (const auto* number = std::get_if<double>(&result)) return *number;
    return 0.0;
  };
  const auto resolvable = [&](const Length& value) {
    return std::holds_alternative<double>(value.resolve(parameter_values));
  };
  const auto expressions_ok = [&](const PartSketch& part_sketch) {
    for (const auto& [id, constraint] : part_sketch.sketch.constraints()) {
      if (constraint.expression.empty()) continue;
      if (!is_dimension(constraint.kind) || constraint.reference) return false;
      if (constraint.expression.size() > kParameterMaxExpressionLength)
        return false;
      const auto evaluated_expression =
          evaluate_expression(constraint.expression, parameter_values);
      const auto* number = std::get_if<double>(&evaluated_expression);
      if (!number || !std::isfinite(*number)) return false;
      const bool angle = constraint.kind == ConstraintKind::kAngle;
      const double expected =
          angle ? *number * std::numbers::pi_v<double> / 180.0 : *number;
      const double tolerance = angle ? kAngleTolerance : kLengthTolerance;
      if (std::abs(expected - constraint.value) > tolerance) return false;
    }
    return true;
  };
  std::set<FeatureId> ids;
  std::map<FeatureId, const PartSketch*> sketches;
  const auto profile = [](const Sketch& s) {
    const auto p = analyze_profiles(s);
    return p.ready_for_extrude() && p.faces.size() == 1;
  };
  // Cuts may use several disjoint text/logo profiles; the kernel fuses them.
  const auto profiles_ready = [](const Sketch& s) {
    return analyze_profiles(s).ready_for_extrude();
  };
  const auto finite3 = [](const std::array<double, 3>& value) {
    return std::isfinite(value[0]) && std::isfinite(value[1]) &&
           std::isfinite(value[2]);
  };
  const auto positive3 = [&](const std::array<double, 3>& value) {
    return finite3(value) && value[0] > 0 && value[1] > 0 && value[2] > 0;
  };
  const auto rotation_ok = [&](const std::array<double, 3>& value) {
    return finite3(value) && std::abs(value[0]) <= 3600 &&
           std::abs(value[1]) <= 3600 && std::abs(value[2]) <= 3600;
  };
  const auto valid_axis = [](PrimitiveAxis axis) {
    return axis == PrimitiveAxis::kX || axis == PrimitiveAxis::kY ||
           axis == PrimitiveAxis::kZ;
  };
  // Reject "tubes" caused by one absurd dimension (a torus with a huge major
  // radius or an ellipsoid stretched between parts). The limits are generous
  // for toys but stop the exploded shapes the AI produced from a bad torus.
  const auto proportions_ok = [](const std::array<double, 3>& value,
                                 double limit) {
    const double low = std::min({value[0], value[1], value[2]});
    const double high = std::max({value[0], value[1], value[2]});
    return low > 0 && high / low <= limit;
  };
  const auto cylinder_proportions_ok = [](double radius, double height) {
    const double diameter = 2 * radius;
    return std::max(diameter, height) / std::min(diameter, height) <= 40;
  };
  // Every body is a tip of its own chain (ADR-0007). Operations may target
  // any current tip and replace it; consuming a body removes it from tips so
  // a later reference is rejected instead of branching the chain.
  std::set<FeatureId> tips;
  std::map<FeatureId, bool> duplicable;
  std::deque<PartSketch> derived_sketches;
  for (const auto& f : definition.features) {
    if (f.id == 0 || !ids.insert(f.id).second) return false;
    if (const auto* s = std::get_if<PartSketch>(&f.operation)) {
      if (s->support.is_body()) {
        if (!tips.contains(s->support.support)) return false;
      } else if (s->support.is_face()) {
        if (!tips.contains(s->support.support) ||
            !std::isfinite(s->support.offset) ||
            std::abs(s->support.offset) > 10000.0)
          return false;
        for (const double value : s->support.face_reference)
          if (!std::isfinite(value)) return false;
      } else if (s->support.is_plane()) {
        // A datum-plane base sketch only exists before any body.
        if (!tips.empty() || !plane_frame(s->support.datum)) return false;
      } else if (s->support.is_fixed()) {
        if (!fixed_plane_frame(s->support.fixed)) return false;
      } else {
        return false;
      }
      if (check_constraints(s->sketch).status != SolveStatus::kSolved)
        return false;
      if (!expressions_ok(*s)) return false;
      sketches.emplace(f.id, s);
    } else if (const auto* text = std::get_if<PartSketchText>(&f.operation)) {
      if (text->text.empty() || !std::isfinite(text->height) ||
          text->height <= 0 || (text->body && !tips.contains(text->body)))
        return false;
      auto generated = make_text_sketch(text->text, text->height);
      if (!generated) return false;
      SketchSupport support = SketchSupport::plane(SketchPlane::kXy);
      if (text->body) support = SketchSupport::body(text->body, text->face);
      derived_sketches.push_back(
          PartSketch{std::move(*generated), support});
      sketches.emplace(f.id, &derived_sketches.back());
    } else if (const auto* mirror =
                   std::get_if<PartSketchMirror>(&f.operation)) {
      const auto source = sketches.find(mirror->source);
      if (source == sketches.end() || mirror->seeds.empty())
        return false;
      for (const EntityId seed : mirror->seeds)
        if (!source->second->sketch.entity(seed)) return false;
      sketches.emplace(f.id, source->second);
    } else if (const auto* pattern =
                   std::get_if<PartSketchPattern>(&f.operation)) {
      const auto source = sketches.find(pattern->source);
      if (source == sketches.end() || pattern->seeds.empty() ||
          pattern->count < 1 || pattern->count > 500 ||
          pattern->count_y < 1 || pattern->count_y > 500)
        return false;
      if (pattern->circular) {
        if (!std::isfinite(pattern->step_degrees) ||
            pattern->step_degrees == 0)
          return false;
      } else if (!std::isfinite(pattern->step_x) ||
                 !std::isfinite(pattern->step_y) ||
                 (pattern->count > 1 && pattern->step_x == 0 &&
                  pattern->count_y > 1 && pattern->step_y == 0)) {
        return false;
      }
      for (const EntityId seed : pattern->seeds)
        if (!source->second->sketch.entity(seed)) return false;
      sketches.emplace(f.id, source->second);
    } else if (const auto* helix =
                   std::get_if<PartHelixSweep>(&f.operation)) {
      const auto positive = [](double value) {
        return std::isfinite(value) && value > 0;
      };
      if (!positive(helix->radius) || !positive(helix->pitch) ||
          !positive(helix->height))
        return false;
      if (helix->profile == 0 &&
          (!positive(helix->width) || !positive(helix->thickness)))
        return false;
      if (helix->profile != 0) {
        const auto profile_it = sketches.find(helix->profile);
        if (profile_it == sketches.end() ||
            !profile(profile_it->second->sketch))
          return false;
      }
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* script = std::get_if<PartScriptBody>(&f.operation)) {
      if (script->solid < 0) return false;
      if (!std::holds_alternative<ScriptProgram>(parse_script(
              script_with_parameters(script->script, definition.parameters,
                                     parameter_values))))
        return false;
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* e = std::get_if<PartExtrusion>(&f.operation)) {
      const auto it = sketches.find(e->sketch);
      const bool tapered = e->top_scale != 1.0;
      if (it == sketches.end() || it->second->support.is_body() ||
          (!e->new_body &&
           (!tips.empty() || e->sketch != definition.features.front().id)) ||
          !resolvable(e->height) ||
          !valid_extrusion_height(resolved(e->height)) ||
          !profile(it->second->sketch) ||
          (tapered &&
           (!std::isfinite(e->top_scale) || e->top_scale <= 0 ||
            e->top_scale > 100)) ||
          (tapered &&
           !analyze_profiles(it->second->sketch).faces.front().holes.empty()))
        return false;
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* fillet =
                   std::get_if<PartFilletAllEdges>(&f.operation)) {
      if (!tips.contains(fillet->body) || !std::isfinite(fillet->radius) ||
          fillet->radius <= 0)
        return false;
      tips.erase(fillet->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* fillet =
                   std::get_if<PartFilletEdges>(&f.operation)) {
      if (!tips.contains(fillet->body) || !std::isfinite(fillet->radius) ||
          fillet->radius <= 0 || fillet->edges.empty())
        return false;
      for (const auto& edge : fillet->edges)
        for (const double value : edge)
          if (!std::isfinite(value) || value < 0 || value > 1) return false;
      tips.erase(fillet->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* chamfer =
                   std::get_if<PartChamferAllEdges>(&f.operation)) {
      if (!tips.contains(chamfer->body) || !std::isfinite(chamfer->distance) ||
          chamfer->distance <= 0)
        return false;
      tips.erase(chamfer->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* chamfer =
                   std::get_if<PartChamferEdges>(&f.operation)) {
      if (!tips.contains(chamfer->body) || !std::isfinite(chamfer->distance) ||
          chamfer->distance <= 0 || chamfer->edges.empty())
        return false;
      for (const auto& edge : chamfer->edges)
        for (const double value : edge)
          if (!std::isfinite(value) || value < 0 || value > 1) return false;
      tips.erase(chamfer->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* shell = std::get_if<PartShell>(&f.operation)) {
      if (!tips.contains(shell->body) || !std::isfinite(shell->thickness) ||
          shell->thickness <= 0)
        return false;
      tips.erase(shell->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* c = std::get_if<PartBoundedCut>(&f.operation)) {
      const auto it = sketches.find(c->sketch);
      if (!tips.contains(c->body) || it == sketches.end() ||
          (!it->second->support.is_body() &&
           !it->second->support.is_face() &&
           !it->second->support.is_fixed()) ||
          ((it->second->support.is_body() ||
            it->second->support.is_face()) &&
           it->second->support.support != c->body) ||
          !resolvable(c->depth) ||
          !valid_extrusion_height(resolved(c->depth)) ||
          !profiles_ready(it->second->sketch))
        return false;
      tips.erase(c->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* boolean = std::get_if<PartBoolean>(&f.operation)) {
      if (boolean->body_a == boolean->body_b ||
          !tips.contains(boolean->body_a) || !tips.contains(boolean->body_b))
        return false;
      tips.erase(boolean->body_a);
      tips.erase(boolean->body_b);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* emboss = std::get_if<PartEmboss>(&f.operation)) {
      const auto it = sketches.find(emboss->sketch);
      if (!tips.contains(emboss->body) || it == sketches.end() ||
          (!it->second->support.is_body() &&
           !it->second->support.is_face()) ||
          it->second->support.support != emboss->body ||
          !resolvable(emboss->height) ||
          !valid_extrusion_height(resolved(emboss->height)) ||
          !profiles_ready(it->second->sketch))
        return false;
      tips.erase(emboss->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* box = std::get_if<PartBoxPrimitive>(&f.operation)) {
      const bool starts = box->body == 0 && !box->cut;
      if ((starts ? false : !tips.contains(box->body)) ||
          !finite3(box->center) || !positive3(box->half_extents) ||
          !proportions_ok(box->half_extents, 50) ||
          !rotation_ok(box->rotation))
        return false;
      if (!starts) tips.erase(box->body);
      tips.insert(f.id);
      duplicable[f.id] = !box->cut;
    } else if (const auto* ellipsoid =
                   std::get_if<PartEllipsoidPrimitive>(&f.operation)) {
      const bool starts = ellipsoid->body == 0 && !ellipsoid->cut;
      if ((starts ? !tips.empty() : !tips.contains(ellipsoid->body)) ||
          !finite3(ellipsoid->center) || !positive3(ellipsoid->radii) ||
          !proportions_ok(ellipsoid->radii, 12) ||
          !rotation_ok(ellipsoid->rotation))
        return false;
      if (!starts) tips.erase(ellipsoid->body);
      tips.insert(f.id);
      duplicable[f.id] = !ellipsoid->cut;
    } else if (const auto* cylinder =
                   std::get_if<PartCylinderPrimitive>(&f.operation)) {
      const bool starts = cylinder->body == 0 && !cylinder->cut;
      if ((starts ? !tips.empty() : !tips.contains(cylinder->body)) ||
          !finite3(cylinder->center) ||
          !std::isfinite(cylinder->radius) || cylinder->radius <= 0 ||
          !std::isfinite(cylinder->height) || cylinder->height <= 0 ||
          !cylinder_proportions_ok(cylinder->radius, cylinder->height) ||
          !valid_axis(cylinder->axis) || !rotation_ok(cylinder->rotation))
        return false;
      if (!starts) tips.erase(cylinder->body);
      tips.insert(f.id);
      duplicable[f.id] = !cylinder->cut;
    } else if (const auto* torus =
                   std::get_if<PartTorusPrimitive>(&f.operation)) {
      const bool starts = torus->body == 0 && !torus->cut;
      if ((starts ? !tips.empty() : !tips.contains(torus->body)) ||
          !finite3(torus->center) ||
          !std::isfinite(torus->major_radius) || torus->major_radius <= 0 ||
          !std::isfinite(torus->minor_radius) || torus->minor_radius <= 0 ||
          torus->minor_radius >= torus->major_radius ||
          torus->major_radius / torus->minor_radius > 8 ||
          !valid_axis(torus->axis) || !rotation_ok(torus->rotation))
        return false;
      if (!starts) tips.erase(torus->body);
      tips.insert(f.id);
      duplicable[f.id] = !torus->cut;
    } else if (const auto* wool =
                   std::get_if<PartWoolPrimitive>(&f.operation)) {
      if (!tips.contains(wool->body) || !finite3(wool->center) ||
          !positive3(wool->radii) || !proportions_ok(wool->radii, 12) ||
          !std::isfinite(wool->bump_radius) || wool->bump_radius <= 0 ||
          wool->bump_radius > std::min({wool->radii[0], wool->radii[1],
                                        wool->radii[2]}) ||
          wool->rings < 2 || wool->rings > 32 || wool->segments < 4 ||
          wool->segments > 64 || wool->rings * wool->segments > 256 ||
          !rotation_ok(wool->rotation))
        return false;
      tips.erase(wool->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* through =
                   std::get_if<PartThroughCut>(&f.operation)) {
      const auto it = sketches.find(through->sketch);
      if (!tips.contains(through->body) || it == sketches.end() ||
          (!it->second->support.is_body() &&
           !it->second->support.is_face() &&
           !it->second->support.is_fixed()) ||
          ((it->second->support.is_body() ||
            it->second->support.is_face()) &&
           it->second->support.support != through->body) ||
          !profiles_ready(it->second->sketch))
        return false;
      tips.erase(through->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* mirror = std::get_if<PartMirror>(&f.operation)) {
      if (!tips.contains(mirror->body) || !duplicable[mirror->body] ||
          !valid_axis(mirror->axis))
        return false;
      tips.erase(mirror->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* pattern = std::get_if<PartPattern>(&f.operation)) {
      const int copies = pattern->count_x * pattern->count_y;
      if (!tips.contains(pattern->body) || !duplicable[pattern->body] ||
          pattern->count_x < 1 || pattern->count_y < 1 ||
          pattern->count_x > 32 || pattern->count_y > 32 || copies < 1 ||
          copies > 64 || !std::isfinite(pattern->step_x) ||
          !std::isfinite(pattern->step_y) ||
          std::abs(pattern->step_x) > 1000 ||
          std::abs(pattern->step_y) > 1000 ||
          (pattern->count_x > 1 && pattern->step_x == 0) ||
          (pattern->count_y > 1 && pattern->step_y == 0))
        return false;
      tips.erase(pattern->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* mirror =
                   std::get_if<PartBodyMirror>(&f.operation)) {
      if (!tips.contains(mirror->body) || !valid_axis(mirror->axis))
        return false;
      tips.erase(mirror->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else if (const auto* pattern =
                   std::get_if<PartBodyPattern>(&f.operation)) {
      const int copies = pattern->count_x * pattern->count_y;
      if (!tips.contains(pattern->body) || pattern->count_x < 1 ||
          pattern->count_y < 1 || pattern->count_x > 32 ||
          pattern->count_y > 32 || copies < 2 || copies > 64 ||
          !std::isfinite(pattern->step_x) ||
          !std::isfinite(pattern->step_y) ||
          std::abs(pattern->step_x) > 1000 ||
          std::abs(pattern->step_y) > 1000 ||
          (pattern->count_x > 1 && pattern->step_x == 0) ||
          (pattern->count_y > 1 && pattern->step_y == 0))
        return false;
      tips.erase(pattern->body);
      tips.insert(f.id);
      duplicable[f.id] = false;
    } else {
      return false;
    }
  }
  const auto valid_assembly = [&]() {
    std::set<FeatureId> placed_bodies;
    for (const auto& placement : definition.assembly.bodies) {
      if (!placement.body || !ids.contains(placement.body) ||
          !placed_bodies.insert(placement.body).second ||
          !finite3(placement.translation) || !finite3(placement.rotation))
        return false;
    }
    std::set<std::uint64_t> mesh_ids;
    std::uint64_t largest_mesh_id = 0;
    for (const auto& mesh : definition.assembly.meshes) {
      if (!mesh.id || !mesh_ids.insert(mesh.id).second || mesh.path.empty() ||
          !finite3(mesh.translation) || !finite3(mesh.rotation))
        return false;
      largest_mesh_id = std::max(largest_mesh_id, mesh.id);
    }
    std::set<std::uint64_t> model_ids;
    std::uint64_t largest_model_id = 0;
    for (const auto& model : definition.assembly.models) {
      if (!model.id || !model_ids.insert(model.id).second ||
          model.path.empty() || !finite3(model.translation) ||
          !finite3(model.rotation))
        return false;
      largest_model_id = std::max(largest_model_id, model.id);
    }
    const auto valid_axis = [](PrimitiveAxis axis) {
      return axis == PrimitiveAxis::kX || axis == PrimitiveAxis::kY ||
             axis == PrimitiveAxis::kZ;
    };
    const auto component_exists =
        [&](const AssemblyComponentRef& component) {
          if (!component.id || (component.mesh && component.model))
            return false;
          if (component.model) return model_ids.contains(component.id);
          return component.mesh ? mesh_ids.contains(component.id)
                                : ids.contains(component.id);
        };
    const auto axis_kind = [](AssemblyConstraintKind kind) {
      return kind == AssemblyConstraintKind::kCoaxial ||
             kind == AssemblyConstraintKind::kParallel ||
             kind == AssemblyConstraintKind::kPerpendicular ||
             kind == AssemblyConstraintKind::kAngle;
    };
    std::set<std::uint64_t> constraint_ids;
    std::uint64_t largest_constraint_id = 0;
    for (const auto& constraint : definition.assembly.constraints) {
      if (!constraint.id || !constraint_ids.insert(constraint.id).second ||
          !component_exists(constraint.first))
        return false;
      if (constraint.kind != AssemblyConstraintKind::kFixed) {
        if (!component_exists(constraint.second) ||
            constraint.second == constraint.first)
          return false;
      }
      if (axis_kind(constraint.kind) &&
          (!valid_axis(constraint.first_axis) ||
           !valid_axis(constraint.second_axis)))
        return false;
      if (constraint.kind == AssemblyConstraintKind::kDistance &&
          (!std::isfinite(constraint.value) || constraint.value <= 0))
        return false;
      if (constraint.kind == AssemblyConstraintKind::kAngle &&
          (!std::isfinite(constraint.value) || constraint.value < 0 ||
           constraint.value > 180))
        return false;
      if (!valid_assembly_reference_pair(constraint)) return false;
      largest_constraint_id =
          std::max(largest_constraint_id, constraint.id);
    }
    return definition.assembly.next_mesh_id > largest_mesh_id &&
           definition.assembly.next_model_id > largest_model_id &&
           definition.assembly.next_constraint_id > largest_constraint_id;
  }();
  if (!valid_assembly) return false;
  if (!tips.empty()) return true;
  // Sketch-only parts are allowed while editing: all features must be
  // sketches or derived sketch patterns, so an extrusion can be added later.
  for (const auto& feature : definition.features)
    if (!std::holds_alternative<PartSketch>(feature.operation) &&
        !std::holds_alternative<PartSketchPattern>(feature.operation) &&
        !std::holds_alternative<PartSketchMirror>(feature.operation) &&
        !std::holds_alternative<PartSketchText>(feature.operation))
      return false;
  return true;
}

DimensionResolution resolve_part_dimensions(const PartDefinition& definition) {
  const auto evaluated = evaluate_parameters(definition.parameters);
  if (const auto* failure = std::get_if<ParameterFailure>(&evaluated))
    return DimensionParameterFailure{0, 0, *failure};
  const auto& parameter_values = std::get<ParameterValues>(evaluated);
  PartDefinition result = definition;
  for (auto& feature : result.features) {
    auto* part_sketch = std::get_if<PartSketch>(&feature.operation);
    if (!part_sketch) continue;
    bool changed = false;
    for (const auto& [id, constraint] : part_sketch->sketch.constraints()) {
      if (constraint.expression.empty() ||
          !is_dimension(constraint.kind) || constraint.reference)
        continue;
      const auto resolved =
          evaluate_expression(constraint.expression, parameter_values);
      if (const auto* failure = std::get_if<ParameterFailure>(&resolved))
        return DimensionParameterFailure{feature.id, id, *failure};
      double value = std::get<double>(resolved);
      if (constraint.kind == ConstraintKind::kAngle)
        value *= std::numbers::pi_v<double> / 180.0;
      if (constraint.value == value) continue;
      if (!part_sketch->sketch.set_dimension(id, value, constraint.expression))
        return DimensionParameterFailure{feature.id, id, {}, true};
      changed = true;
    }
    if (!changed) continue;
    const auto solved = solve(part_sketch->sketch);
    if (solved.status != SolveStatus::kSolved)
      return DimensionParameterFailure{feature.id, 0, {}, false, true,
                                       solved.status};
  }
  return result;
}

std::optional<double> part_height(const PartDefinition& definition) {
  const auto evaluated = evaluate_parameters(definition.parameters);
  if (!std::holds_alternative<ParameterValues>(evaluated)) return std::nullopt;
  const auto& parameter_values = std::get<ParameterValues>(evaluated);
  for (const auto& f : definition.features) {
    if (const auto* e = std::get_if<PartExtrusion>(&f.operation)) {
      if (e->new_body) continue;
      const auto height = e->height.resolve(parameter_values);
      if (const auto* number = std::get_if<double>(&height)) return *number;
      return std::nullopt;
    }
  }
  return std::nullopt;
}


bool apply_parameter_bindings(PartDefinition& definition,
                              const ParameterValues& values) {
  const auto split = [](std::string_view text) {
    std::vector<std::string_view> parts;
    while (true) {
      const auto dot = text.find('.');
      parts.push_back(text.substr(0, dot));
      if (dot == std::string_view::npos) break;
      text.remove_prefix(dot + 1);
    }
    return parts;
  };
  const auto integer = [](double value, int& out) {
    if (!std::isfinite(value) || value != std::floor(value) ||
        value < static_cast<double>(std::numeric_limits<int>::min()) ||
        value > static_cast<double>(std::numeric_limits<int>::max()))
      return false;
    out = static_cast<int>(value);
    return true;
  };
  for (const auto& binding : definition.parameter_bindings) {
    const auto parameter = values.find(binding.parameter);
    if (parameter == values.end() || !std::isfinite(parameter->second))
      return false;
    const double value = parameter->second;
    const auto parts = split(binding.target);
    if (parts.size() != 4 || parts[0] != "feature") return false;
    FeatureId id = 0;
    const auto id_begin = parts[1].data();
    const auto id_end = id_begin + parts[1].size();
    const auto [end, error] = std::from_chars(id_begin, id_end, id);
    if (error != std::errc() || end != id_end || id == 0) return false;
    auto feature = std::find_if(definition.features.begin(),
                                definition.features.end(),
                                [id](const PartFeature& item) {
                                  return item.id == id;
                                });
    if (feature == definition.features.end()) return false;
    const auto& operation = parts[2];
    const auto& field = parts[3];
    bool applied = false;
    if (operation == "box") {
      if (auto* box = std::get_if<PartBoxPrimitive>(&feature->operation)) {
        if (field == "center_x") {
          box->center[0] = value;
          applied = true;
        } else if (field == "center_y") {
          box->center[1] = value;
          applied = true;
        } else if (field == "center_z") {
          box->center[2] = value;
          applied = true;
        } else if (field == "half_x") {
          box->half_extents[0] = value;
          applied = true;
        } else if (field == "half_y") {
          box->half_extents[1] = value;
          applied = true;
        } else if (field == "half_z") {
          box->half_extents[2] = value;
          applied = true;
        }
      }
    } else if (operation == "chamfer") {
      if (auto* chamfer = std::get_if<PartChamferAllEdges>(&feature->operation)) {
        if (field == "distance") {
          chamfer->distance = value;
          applied = true;
        }
      } else if (auto* chamfer =
                     std::get_if<PartChamferEdges>(&feature->operation)) {
        if (field == "distance") {
          chamfer->distance = value;
          applied = true;
        }
      }
    } else if (operation == "fillet") {
      if (auto* fillet = std::get_if<PartFilletAllEdges>(&feature->operation)) {
        if (field == "radius") {
          fillet->radius = value;
          applied = true;
        }
      } else if (auto* fillet =
                     std::get_if<PartFilletEdges>(&feature->operation)) {
        if (field == "radius") {
          fillet->radius = value;
          applied = true;
        }
      }
    } else if (operation == "pattern" || operation == "body_pattern") {
      if (operation == "pattern") {
        if (auto* pattern = std::get_if<PartPattern>(&feature->operation)) {
          if (field == "step_x") {
            pattern->step_x = value;
            applied = true;
          } else if (field == "step_y") {
            pattern->step_y = value;
            applied = true;
          } else if (field == "count_x") {
            applied = integer(value, pattern->count_x);
          } else if (field == "count_y") {
            applied = integer(value, pattern->count_y);
          }
        }
      } else if (auto* pattern =
                     std::get_if<PartBodyPattern>(&feature->operation)) {
        if (field == "step_x") {
          pattern->step_x = value;
          applied = true;
        } else if (field == "step_y") {
          pattern->step_y = value;
          applied = true;
        } else if (field == "count_x") {
          applied = integer(value, pattern->count_x);
        } else if (field == "count_y") {
          applied = integer(value, pattern->count_y);
        }
      }
    } else if (operation == "sketch_pattern") {
      if (auto* pattern = std::get_if<PartSketchPattern>(&feature->operation)) {
        if (field == "count") {
          applied = integer(value, pattern->count);
        } else if (field == "count_y") {
          applied = integer(value, pattern->count_y);
        } else if (field == "step_x") {
          pattern->step_x = value;
          applied = true;
        } else if (field == "step_y") {
          pattern->step_y = value;
          applied = true;
        } else if (field == "step_degrees") {
          pattern->step_degrees = value;
          applied = true;
        }
      }
    }
    if (!applied) return false;
  }
  return true;
}
}  // namespace sketchcad
