#pragma once

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <variant>

#include "sketchcad/extrusion.h"
#include "sketchcad/part_definition.h"
#include "sketchcad/script_model.h"

namespace sketchcad {

enum class PartError {
  kInvalidId,
  kInvalidReference,
  kUnsupportedSequence,
  kInvalidSketch,
  kInvalidDepth,
  kNoBody,
  kKernelFailure,
  kInvalidSolid,
  kIneffectiveCut,
  kInvalidParameter,
  kInvalidScript,
};

struct PartFailure {
  PartFailure() = default;
  PartFailure(FeatureId failure_feature, PartError failure_reason,
              std::optional<ExtrusionError> detail = std::nullopt,
              std::optional<ParameterFailure> parameter_failure = std::nullopt,
              std::optional<ScriptFailure> script = std::nullopt)
      : feature(failure_feature),
        reason(failure_reason),
        extrusion_error(detail),
        parameter(parameter_failure),
        script_error(script) {}
  FeatureId feature = 0;
  PartError reason = PartError::kInvalidReference;
  std::optional<ExtrusionError> extrusion_error = std::nullopt;
  std::optional<ParameterFailure> parameter = std::nullopt;
  std::optional<ScriptFailure> script_error = std::nullopt;
};

struct PartBuild {
  // Last body of the document; when several independent chains exist this is
  // a compound with the summed volume and union bounds (ADR-0007).
  Extrusion body;
  // Every current body, in feature order, for multi-body inspection and
  // per-body tests.
  std::vector<Extrusion> bodies;
  std::vector<FeatureId> body_ids;
  FeatureId tip = 0;
  std::map<FeatureId, std::array<double, 3>> sketch_origins;
};

using PartBuildResult = std::variant<PartBuild, PartFailure>;
PartBuildResult rebuild_part(const PartDefinition& definition);

// Projected planar-face contours of `shape` coplanar with `frame` and facing
// the same outward normal. Outer boundaries and inner hole wires are all
// returned as closed polylines in the sketch's local millimetres; callers use
// odd-even fill so holes stay empty.
std::vector<std::vector<Position>> face_reference_contours(
    const TopoDS_Shape& shape, const SketchFrame& frame,
    double tolerance = 1e-4);

// Normalized endpoints identify an axis-aligned straight edge relative to its
// parent solid (EdgeReference in part_definition.h). Resolution must reject
// absent or ambiguous matches.
std::optional<EdgeReference> describe_straight_edge(const TopoDS_Shape& body,
                                                    const TopoDS_Shape& edge);
std::optional<TopoDS_Shape> resolve_straight_edge(const TopoDS_Shape& body,
                                                  const EdgeReference& reference);

// A planar face is referenced by its bbox centre normalized to the parent
// body, plus its outward normal and canonical in-plane X axis. The plane
// passed to describe must be the one reported by the face picker. Resolution
// rejects absent or ambiguous matches.
std::optional<FaceReference> describe_planar_face(const TopoDS_Shape& body,
                                                  const FixedPlane& plane);
std::optional<FixedPlane> resolve_planar_face(
    const TopoDS_Shape& body, const FaceReference& reference,
    double offset = 0.0);

struct PartSnapshot {
  PartDefinition definition;
  PartBuild build;
};

class PartModel {
 public:
  // Build before publication. Any failure preserves the entire last-good state.
  std::optional<PartFailure> update(const PartDefinition& definition);
  // Non-owning pointer remains valid until the next successful update.
  const PartSnapshot* snapshot() const { return snapshot_.get(); }

 private:
  std::unique_ptr<PartSnapshot> snapshot_;
};

}  // namespace sketchcad
