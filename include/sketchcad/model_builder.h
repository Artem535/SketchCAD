#pragma once

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "sketchcad/document.h"
#include "sketchcad/image_trace.h"
#include "sketchcad/part_definition.h"

namespace sketchcad {

// Symbolic support reference used by the tool layer. The session resolves the
// body name to a feature ID; the model never guesses numeric IDs.
struct SketchSupportRef {
  enum class Kind { kPlane, kBody };
  Kind kind = Kind::kPlane;
  SketchPlane datum = SketchPlane::kXy;
  std::string body;
  BodyFace face = BodyFace::kTop;

  static SketchSupportRef plane(SketchPlane value);
  static SketchSupportRef body_face(std::string body_name, BodyFace value);
};

struct CreateSketchTool {
  std::string name;
  SketchSupportRef support;
};
struct AddRectangleTool {
  std::string sketch;
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
};
struct AddCircleTool {
  std::string sketch;
  double x = 0;
  double y = 0;
  double radius = 0;
};
struct AddLineTool {
  std::string sketch;
  double x1 = 0;
  double y1 = 0;
  double x2 = 0;
  double y2 = 0;
};
struct AddPolylineTool {
  std::string sketch;
  std::vector<std::array<double, 2>> points;
  bool closed = false;
};
struct AddSplineTool {
  std::string sketch;
  std::vector<std::array<double, 2>> points;
  bool closed = false;
};
struct AddArcTool {
  std::string sketch;
  double x = 0;
  double y = 0;
  double radius = 0;
  double start_degrees = 0;
  double sweep_degrees = 0;
};
// Traces the attached reference image into a base sketch. The host supplies
// the image; the Qt-free session only receives the contours in millimetres.
struct TraceImageTool {
  std::string sketch;
  double width = 45;
};
// Axis-aligned solids added to (or cut from) the current body.
struct AddBoxTool {
  std::array<double, 3> center{};
  std::array<double, 3> half_extents{};
  bool cut = false;
  std::array<double, 3> rotation{};
};
struct AddEllipsoidTool {
  std::array<double, 3> center{};
  std::array<double, 3> radii{};
  bool cut = false;
  std::array<double, 3> rotation{};
};
struct AddCylinderTool {
  std::array<double, 3> center{};
  double radius = 0;
  double height = 0;
  PrimitiveAxis axis = PrimitiveAxis::kZ;
  bool cut = false;
  std::array<double, 3> rotation{};
};
struct AddTorusTool {
  std::array<double, 3> center{};
  double major_radius = 0;
  double minor_radius = 0;
  PrimitiveAxis axis = PrimitiveAxis::kZ;
  bool cut = false;
  std::array<double, 3> rotation{};
};
struct AddWoolTool {
  std::array<double, 3> center{};
  std::array<double, 3> radii{};
  double bump_radius = 0;
  int rings = 6;
  int segments = 10;
  std::array<double, 3> rotation{};
};
// Duplicates the previous additive primitive; see PartMirror/PartPattern.
struct MirrorTool {
  PrimitiveAxis axis = PrimitiveAxis::kX;
};
struct PatternTool {
  int count_x = 1;
  int count_y = 1;
  double step_x = 0;
  double step_y = 0;
};
struct ExtrudeTool {
  std::string sketch;
  std::string name;
  Length height;
  bool inward = false;
};
struct CutThroughTool {
  std::string sketch;
  std::string name;
};
struct CutDepthTool {
  std::string sketch;
  std::string name;
  Length depth;
};
// Adds or replaces one named part parameter. The session validates the table
// before applying, so a reference must already exist as a separate parameter.
struct SetParameterTool {
  std::string name;
  std::string expression;
};
struct BooleanTool {
  std::string body_a;
  std::string body_b;
  bool cut = false;
};

struct TextTool {
  std::string text;
  double height = 0;
  double depth = 0;
  bool raised = false;
  BodyFace face = BodyFace::kTop;
  std::string body;
};

struct SketchImportTool {
  std::string sketch;
  std::string path;
  std::string format;
};

struct SetClearanceTool {
  double millimetres = 0;
};

struct SketchMirrorTool {
  std::string sketch;
  std::string axis;
};

struct SketchPatternTool {
  std::string sketch;
  int count_x = 1;
  int count_y = 1;
  double step_x = 0;
  double step_y = 0;
};

struct SketchFillTool {
  std::string sketch;
  double step_x = 0;
  double step_y = 0;
  double width = 0;
  double height = 0;
  double margin = 0;
};

struct HoneycombTool {
  std::string sketch;
  double cell = 0;
  double wall = 0;
  double margin = 2;
  bool flat_top = false;
};

struct HelixTool {
  double radius = 0;
  double pitch = 0;
  double height = 0;
  double width = 0;
  double thickness = 0;
  bool right_handed = true;
  std::string profile;
};

// Imports an OpenSCAD-subset script as the base body (ADR-0006). The session
// accepts it only as the first tool call, so an AI build stays one body.
inline constexpr int kMaxScriptBodies = 64;

struct ScriptImportTool {
  std::string script;
  int solid = 0;
  // Import every solid from a print-layout script in one call. `count` is the
  // number of top-level solids the script produces; the kernel validator
  // rejects a mismatch.
  bool all = false;
  int count = 0;
};

// Replaces the whole part with a revised script. Used by chat follow-ups on an
// existing script-based part; the old feature chain is discarded, so changes
// stay consistent with one source of truth.
struct ScriptReviseTool {
  std::string script;
  int solid = 0;
  bool all = false;
  int count = 0;
};
struct FilletAllTool {
  std::string name;
  double radius = 0;
};
struct FilletEdgesTool {
  std::string name;
  double radius = 0;
  std::vector<EdgeReference> edges;
};

using ModelTool = std::variant<CreateSketchTool, AddRectangleTool, AddCircleTool,
                               AddLineTool, AddPolylineTool, AddSplineTool,
                               TraceImageTool, AddArcTool, ExtrudeTool,
                               CutThroughTool, CutDepthTool, FilletAllTool,
                               FilletEdgesTool, AddBoxTool, AddEllipsoidTool,
                               AddCylinderTool, AddTorusTool, AddWoolTool,
                               MirrorTool, PatternTool, SetParameterTool,
                               ScriptImportTool, ScriptReviseTool, HelixTool,
                               SketchPatternTool, SetClearanceTool,
                               SketchImportTool, TextTool, BooleanTool,
                               SketchMirrorTool, SketchFillTool, HoneycombTool>;

enum class ModelToolKind {
  kCreateSketch,
  kAddRectangle,
  kAddCircle,
  kAddLine,
  kAddPolyline,
  kAddSpline,
  kTraceImage,
  kAddBox,
  kAddEllipsoid,
  kAddCylinder,
  kAddTorus,
  kAddWool,
  kMirror,
  kPattern,
  kAddArc,
  kExtrude,
  kCutThrough,
  kCutDepth,
  kFilletAll,
  kFilletEdges,
  kSetParameter,
  kScriptImport,
  kScriptRevise,
  kHelix,
  kSketchPattern,
  kSketchMirror,
  kSetClearance,
  kSketchImport,
  kText,
  kBoolean,
  kSketchFill,
  kSketchHoneycomb
};

std::string_view model_tool_name(ModelToolKind kind);

struct ToolSchema {
  std::string name;
  std::vector<std::string> required_arguments;
};
std::vector<ToolSchema> model_tool_schema();

struct ToolResult {
  bool ok = false;
  std::string error;
  std::string name;
  std::optional<FeatureId> feature;
};

struct FeatureObservation {
  FeatureId id = 0;
  std::string name;
  std::string kind;
  std::string support;
  std::map<std::string, double> parameters;
};

struct SketchObservation {
  FeatureId id = 0;
  std::string name;
  std::size_t entities = 0;
  std::size_t constraints = 0;
  int dof = -1;
  bool solved = false;
  bool profile_ready = false;
  std::size_t profiles = 0;
  // Compact geometry + dimensions for the model (entities, ids, constraint
  // values); the AI can reason about the actual sketch instead of counts only.
  std::string data;
};

// Supplied by the modeling adapter; the Qt/OCCT-free core never computes it.
struct GeometryObservation {
  double volume = 0;
  std::array<double, 6> bounds{};
  int solids = 0;
};

struct DimensionObservation {
  std::string kind;     // overall_x, extrusion, cut_depth, circle, ...
  std::string label;    // X, height, depth, diameter, length, angle, ...
  double value = 0;
  std::string unit = "mm";
  std::string feature;  // symbolic feature/sketch name, when known
  std::string detail;   // count, expression, or other compact note
};

struct ModelObservation {
  std::map<std::string, std::string> parameters;
  std::vector<FeatureObservation> features;
  std::vector<SketchObservation> sketches;
  std::vector<DimensionObservation> dimensions;
  std::optional<FeatureId> tip;
  std::optional<GeometryObservation> geometry;
  bool structurally_valid = false;
};

// Exact dimensions available to the AI and the drawing panel: overall bounds,
// feature sizes, circle diameters and driving sketch dimensions.
std::vector<DimensionObservation> collect_dimensions(
    const PartDefinition& definition,
    const std::map<FeatureId, std::string>& names = {},
    std::optional<std::array<double, 6>> bounds = std::nullopt);

ModelObservation observe_model(
    const PartDefinition& definition,
    const std::map<FeatureId, std::string>& names = {},
    std::optional<GeometryObservation> geometry = std::nullopt);

struct AcceptanceCriteria {
  std::optional<std::array<double, 6>> bounds;
  double bounds_tolerance = 1e-6;
  std::optional<double> volume;
  double volume_tolerance = 1e-3;
  std::optional<int> solids = 1;
  std::map<std::string, int> feature_counts;
  bool require_solved_sketches = true;
  bool require_ready_profiles = true;
};

struct AcceptanceResult {
  bool ok = false;
  std::vector<std::string> failures;
};
AcceptanceResult evaluate_acceptance(const ModelObservation& observation,
                                     const AcceptanceCriteria& criteria);

// Working definition for one scripted/AI build. Every successful tool is
// validated structurally; a rejected tool restores the previous definition,
// names and tip. commit() installs the whole chain as one Document history step.
using TraceProvider = std::function<std::optional<TraceContours>(double)>;

class ModelSession {
 public:
  ModelSession() = default;
  void set_trace_provider(TraceProvider provider) {
    trace_provider_ = std::move(provider);
  }
  ToolResult apply(const ModelTool& tool);
  const PartDefinition& definition() const { return part_; }
  const std::map<std::string, FeatureId>& names() const { return names_; }
  std::optional<FeatureId> find(const std::string& name) const;
  // Starts from an existing part (chat follow-up). Names are synthetic; the
  // caller should rely on the observation, not on old symbolic names.
  void seed(const PartDefinition& definition);
  ModelObservation observe(
      std::optional<GeometryObservation> geometry = std::nullopt) const;
  bool commit(Document& document, std::string label) const;

 private:
  std::optional<FeatureId> allocate();
  bool available(const std::string& name) const;
  std::string auto_name(std::string_view prefix);
  PartSketch* sketch_named(const std::string& name);
  // Cuts accept any profile-producing node: a plain sketch or a parametric
  // pattern/mirror/text feature.
  bool profile_named(const std::string& name) const;

  PartDefinition part_;
  FeatureId next_id_ = 1;
  FeatureId tip_ = 0;
  // True once a tool changed the seeded/current definition in this run.
  bool touched_ = false;
  std::map<std::string, FeatureId> names_;
  std::map<FeatureId, std::string> names_by_id_;
  TraceProvider trace_provider_;
};

}  // namespace sketchcad
