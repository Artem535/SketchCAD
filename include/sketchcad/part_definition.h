#pragma once

#include <array>
#include <cstdint>
#include <utility>
#include <optional>
#include <variant>
#include <vector>

#include "sketchcad/parameters.h"
#include "sketchcad/sketch.h"
#include "sketchcad/sketch_frame.h"

namespace sketchcad {

using FeatureId = std::uint64_t;

// Normalized endpoints of an axis-aligned straight edge relative to its parent
// solid; see part_rebuild.h for description and resolution.
using EdgeReference = std::array<double, 6>;
using FaceReference = std::array<double, 9>;

// Where a sketch lives. A plane support keeps the sketch independent of the
// body; a body support follows the semantic plane of the current solid.
struct SketchSupport {
  enum class Kind { kPlane, kBody, kFixed, kFace };
  Kind kind = Kind::kPlane;
  SketchPlane datum = SketchPlane::kXy;
  FeatureId support = 0;
  BodyFace face = BodyFace::kTop;
  FixedPlane fixed;
  FaceReference face_reference{};
  double offset = 0.0;

  static SketchSupport plane(SketchPlane plane) {
    SketchSupport support_value;
    support_value.kind = Kind::kPlane;
    support_value.datum = plane;
    return support_value;
  }
  static SketchSupport fixed_plane(FixedPlane plane) {
    SketchSupport support_value;
    support_value.kind = Kind::kFixed;
    support_value.fixed = plane;
    return support_value;
  }
  static SketchSupport body(FeatureId body_id, BodyFace body_face) {
    SketchSupport support_value;
    support_value.kind = Kind::kBody;
    support_value.support = body_id;
    support_value.face = body_face;
    return support_value;
  }
  static SketchSupport face_plane(FeatureId body_id, FaceReference reference,
                                  double normal_offset = 0.0) {
    SketchSupport support_value;
    support_value.kind = Kind::kFace;
    support_value.support = body_id;
    support_value.face_reference = reference;
    support_value.offset = normal_offset;
    return support_value;
  }
  bool is_plane() const { return kind == Kind::kPlane; }
  bool is_body() const { return kind == Kind::kBody; }
  bool is_fixed() const { return kind == Kind::kFixed; }
  bool is_face() const { return kind == Kind::kFace; }
  bool operator==(const SketchSupport&) const = default;
};

// Local XY coordinates placed by the sketch support frame.
struct PartSketch {
  Sketch sketch;
  SketchSupport support = SketchSupport::plane(SketchPlane::kXy);
  bool operator==(const PartSketch&) const = default;
};

struct PartSketchText {
  FeatureId body = 0;
  std::string text;
  double height = 0;
  BodyFace face = BodyFace::kTop;
  bool operator==(const PartSketchText&) const = default;
};

struct PartSketchMirror {
  FeatureId source = 0;
  std::vector<EntityId> seeds;
  bool mirror_x = false;
  bool operator==(const PartSketchMirror&) const = default;
};

struct PartSketchPattern {
  FeatureId source = 0;
  std::vector<EntityId> seeds;
  bool circular = true;
  int count = 2;
  int count_y = 1;
  double step_x = 0;
  double step_y = 0;
  double step_degrees = 0;
  Position center{0, 0};
  bool operator==(const PartSketchPattern&) const = default;
};

struct PartExtrusion {
  FeatureId sketch;
  Length height;
  // Sweep opposite the support normal (from the plane inward). Height stays
  // positive; the flag is persisted as format v27.
  bool reversed = false;
  // Start a new independent body from a plane sketch even when the part
  // already has bodies. Persisted as format v31.
  bool new_body = false;
  // Uniform scale of the section at `height`, about the sketch origin.
  // 1.0 is an ordinary extrusion; other values persist as format v32.
  double top_scale = 1.0;
  PartExtrusion(FeatureId sketch_id, Length extrusion_height,
                bool reversed_flag = false, bool independent_body = false,
                double taper_scale = 1.0)
      : sketch(sketch_id),
        height(std::move(extrusion_height)),
        reversed(reversed_flag),
        new_body(independent_body),
        top_scale(taper_scale) {}
  bool operator==(const PartExtrusion&) const = default;
};

struct PartThroughCut {
  FeatureId sketch;
  FeatureId body;
  bool operator==(const PartThroughCut&) const = default;
};

// Cuts a pocket of finite depth from the support plane inward along -normal.
struct PartBoundedCut {
  FeatureId sketch;
  FeatureId body;
  Length depth;
  bool operator==(const PartBoundedCut&) const = default;
};;

enum class BooleanOperation { kUnion, kCut };

struct PartBoolean {
  FeatureId body_a = 0;
  FeatureId body_b = 0;
  BooleanOperation operation = BooleanOperation::kUnion;
  bool operator==(const PartBoolean&) const = default;
};

struct PartEmboss {
  FeatureId sketch;
  FeatureId body;
  Length height;
  bool operator==(const PartEmboss&) const = default;
};

struct PartFilletAllEdges {
  FeatureId body;
  double radius;
  bool operator==(const PartFilletAllEdges&) const = default;
};

// Fillets exactly the referenced edges; references must resolve on the input
// body of this feature, so resizing the part keeps filleting the same corners.
struct PartFilletEdges {
  FeatureId body;
  double radius;
  std::vector<EdgeReference> edges;
  bool operator==(const PartFilletEdges&) const = default;
};

// Chamfers exactly the referenced edges, or all edges when the `AllEdges`
// variant is used. The distance is measured symmetrically on both adjacent
// faces, in millimetres.
struct PartChamferAllEdges {
  FeatureId body;
  double distance;
  bool operator==(const PartChamferAllEdges&) const = default;
};

struct PartChamferEdges {
  FeatureId body;
  double distance;
  std::vector<EdgeReference> edges;
  bool operator==(const PartChamferEdges&) const = default;
};

// Hollows the input body inward by `thickness` and opens the semantic
// `opening` side. The side is resolved from the body bounds at rebuild time.
struct PartShell {
  FeatureId body;
  double thickness;
  BodyFace opening = BodyFace::kTop;
  bool operator==(const PartShell&) const = default;
};

// Solid primitives. `body` is the current tip; `cut` subtracts the primitive
// instead of adding it. Coordinates are millimetres, Z is up. `rotation` holds
// intrinsic XYZ Euler angles in degrees around the primitive's local origin
// (box/ellipsoid/torus centre, cylinder base centre).
enum class PrimitiveAxis { kX, kY, kZ };

struct PartBoxPrimitive {
  FeatureId body = 0;
  std::array<double, 3> center{};
  std::array<double, 3> half_extents{};
  bool cut = false;
  std::array<double, 3> rotation{};
  bool operator==(const PartBoxPrimitive&) const = default;
};
struct PartEllipsoidPrimitive {
  FeatureId body = 0;
  std::array<double, 3> center{};
  std::array<double, 3> radii{};
  bool cut = false;
  std::array<double, 3> rotation{};
  bool operator==(const PartEllipsoidPrimitive&) const = default;
};
struct PartCylinderPrimitive {
  FeatureId body = 0;
  std::array<double, 3> center{};
  double radius = 0;
  double height = 0;
  PrimitiveAxis axis = PrimitiveAxis::kZ;
  bool cut = false;
  std::array<double, 3> rotation{};
  bool operator==(const PartCylinderPrimitive&) const = default;
};
struct PartTorusPrimitive {
  FeatureId body = 0;
  std::array<double, 3> center{};
  double major_radius = 0;
  double minor_radius = 0;
  PrimitiveAxis axis = PrimitiveAxis::kZ;
  bool cut = false;
  std::array<double, 3> rotation{};
  bool operator==(const PartTorusPrimitive&) const = default;
};

// Deterministic wool bumps on an ellipsoid surface. `rings * segments` bumps
// are generated and fused with the current body in one boolean operation.
struct PartWoolPrimitive {
  FeatureId body = 0;
  std::array<double, 3> center{};
  std::array<double, 3> radii{};
  double bump_radius = 0;
  int rings = 0;
  int segments = 0;
  std::array<double, 3> rotation{};
  bool operator==(const PartWoolPrimitive&) const = default;
};

// Duplicates the solid feature under this step across the plane through the
// world origin normal to `axis` (x = 0, y = 0 or z = 0). Only an additive
// primitive can be mirrored.
struct PartMirror {
  FeatureId body = 0;
  PrimitiveAxis axis = PrimitiveAxis::kX;
  bool operator==(const PartMirror&) const = default;
};

// Rectangular grid of copies of the previous additive primitive: the source is
// the primitive at index (0,0), and copies are fused at every other grid point.
struct PartPattern {
  FeatureId body = 0;
  int count_x = 1;
  int count_y = 1;
  double step_x = 0;
  double step_y = 0;
  bool operator==(const PartPattern&) const = default;
};

// Base body produced by the OpenSCAD-subset interpreter (ADR-0006). Only the
// first feature of a chain may be a script body.
// Mirrors or duplicates the whole current body, not only an additive
// primitive. Copies are fused; disjoint copies remain solids in one compound.
struct PartBodyMirror {
  FeatureId body = 0;
  PrimitiveAxis axis = PrimitiveAxis::kX;
  bool operator==(const PartBodyMirror&) const = default;
};

struct PartBodyPattern {
  FeatureId body = 0;
  int count_x = 1;
  int count_y = 1;
  double step_x = 0;
  double step_y = 0;
  bool operator==(const PartBodyPattern&) const = default;
};

struct PartScriptBody {
  std::string script;
  int solid = 0;  // zero-based index among the script solids.
  bool operator==(const PartScriptBody&) const = default;
};

// Rectangular ribbon swept along a helix; a standalone base body (fusilli,
// springs, handles).
struct PartHelixSweep {
  double radius = 0;     // centreline radius
  double pitch = 0;      // axial distance per turn
  double height = 0;     // total axial height
  double width = 0;      // profile extent along the local binormal
  double thickness = 0;  // profile extent along the local normal
  bool right_handed = true;
  // Optional closed sketch profile (X -> axis, Y -> radial). Zero uses the
  // rectangle width/thickness profile.
  FeatureId profile = 0;
  bool operator==(const PartHelixSweep&) const = default;
};

struct PartLayer {
  std::string name = "main";
  std::string color = "#3B82F6FF";
  bool visible = true;
  std::string parent;
  bool operator==(const PartLayer&) const = default;
};

struct PartFeature {
  FeatureId id;
  std::variant<PartSketch, PartExtrusion, PartThroughCut, PartBoundedCut,
               PartFilletAllEdges, PartFilletEdges, PartChamferAllEdges,
               PartChamferEdges, PartShell, PartEmboss, PartBoolean,
               PartSketchPattern, PartSketchMirror, PartSketchText, PartBoxPrimitive,
               PartEllipsoidPrimitive, PartCylinderPrimitive,
               PartTorusPrimitive, PartWoolPrimitive, PartMirror, PartPattern,
               PartBodyMirror, PartBodyPattern, PartScriptBody, PartHelixSweep>
      operation;
  std::string layer = "main";
  bool operator==(const PartFeature&) const = default;
};

// One assembled body: its presentation transform is relative to the body's
// current bounds centre. Rotation is XYZ in degrees about that centre; the
// translation is applied afterwards, in model millimetres. Identity placement
// leaves the body in its normal (print) position.
struct AssemblyPlacement {
  FeatureId body = 0;
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
  bool visible = true;
  bool operator==(const AssemblyPlacement&) const = default;
};

// One imported STL shell. `shell` selects a connected component of the STL;
// the file is re-read on demand and may be missing (the component then has no
// geometry). Identity placement is relative to the shell's bounds centre.
struct AssemblyMesh {
  std::uint64_t id = 0;
  std::string name;
  std::string path;
  std::uint64_t shell = 0;
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
  bool visible = true;
  bool operator==(const AssemblyMesh&) const = default;
};

// One external .sketchcad model referenced as a rigid assembly component.
// The path is resolved relative to the assembly project unless it is absolute.
struct AssemblyModel {
  std::uint64_t id = 0;
  std::string name;
  std::string path;
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
  bool visible = true;
  bool operator==(const AssemblyModel&) const = default;
};

// A component of the assembly: a body of the current part, an imported STL
// shell or an external part model. Constraints and placements use this stable
// key.
struct AssemblyComponentRef {
  bool mesh = false;
  std::uint64_t id = 0;
  bool model = false;
  bool operator==(const AssemblyComponentRef&) const = default;
};

// A geometric reference on a body, stored in the body's original local
// coordinates (before assembly placement). `point` lies on the reference;
// `direction` is the normal of a plane or the direction of an axis. `kPoint`
// uses only `point`; `kAxis` and `kPlane` use both.
enum class AssemblyReferenceKind {
  kNone,
  kPoint,
  kAxis,
  kPlane,
};

struct AssemblyReference {
  AssemblyReferenceKind kind = AssemblyReferenceKind::kNone;
  std::array<double, 3> point{0, 0, 0};
  std::array<double, 3> direction{0, 0, 0};
  bool operator==(const AssemblyReference&) const = default;
};

// The first constraint increment works on a component frame: its bounds
// centre and X/Y/Z axes. `kCoincident` makes two centres equal; `kCoaxial`
// aligns the selected axes and their centre line; `kDistance` is the centre
// distance in mm; axes are oriented for `kAngle`, whose value is in degrees.
// When both references are present, `kCoincident` constrains two points or
// two planes and `kCoaxial` constrains two axes; references are not allowed
// on other kinds.
enum class AssemblyConstraintKind {
  kFixed,
  kCoincident,
  kCoaxial,
  kParallel,
  kPerpendicular,
  kDistance,
  kAngle,
};

struct AssemblyConstraint {
  AssemblyConstraint() = default;
  AssemblyConstraint(std::uint64_t id_value,
                     AssemblyConstraintKind kind_value,
                     AssemblyComponentRef first_value,
                     AssemblyComponentRef second_value,
                     PrimitiveAxis first_axis_value,
                     PrimitiveAxis second_axis_value, double value_value)
      : id(id_value),
        kind(kind_value),
        first(first_value),
        second(second_value),
        first_axis(first_axis_value),
        second_axis(second_axis_value),
        value(value_value) {}
  std::uint64_t id = 0;
  AssemblyConstraintKind kind = AssemblyConstraintKind::kFixed;
  AssemblyComponentRef first;
  AssemblyComponentRef second;
  PrimitiveAxis first_axis = PrimitiveAxis::kZ;
  PrimitiveAxis second_axis = PrimitiveAxis::kZ;
  double value = 0;
  AssemblyReference first_reference;
  AssemblyReference second_reference;
  bool operator==(const AssemblyConstraint&) const = default;
};

// True when the optional reference geometry matches the constraint kind:
// both absent, both points/two planes for kCoincident, or two axes for
// kCoaxial. References on other constraint kinds are rejected.
bool valid_assembly_reference_pair(const AssemblyConstraint& constraint);

struct PartAssembly {
  std::vector<AssemblyPlacement> bodies;
  std::vector<AssemblyMesh> meshes;
  std::vector<AssemblyModel> models;
  std::vector<AssemblyConstraint> constraints;
  std::uint64_t next_mesh_id = 1;
  std::uint64_t next_model_id = 1;
  std::uint64_t next_constraint_id = 1;
  bool operator==(const PartAssembly&) const = default;
};

// Value definition only: no kernel objects, UI state or independent history.
// Caller owns ID allocation and must retain IDs across parameter edits.
struct PartDefinition {
  PartDefinition() = default;
  PartDefinition(std::vector<PartFeature> feature_list,
                 std::vector<PartParameter> parameter_list = {},
                 double clearance_value = 0)
      : features(std::move(feature_list)),
        parameters(std::move(parameter_list)),
        clearance(clearance_value) {}
  std::vector<PartFeature> features;
  std::vector<PartParameter> parameters;
  std::vector<PartParameterSpec> parameter_specs;
  std::vector<PartParameterBinding> parameter_bindings;
  // Global radial clearance for circular cuts (mm); 0 disables it.
  double clearance = 0;
  std::vector<PartLayer> layers;
  PartAssembly assembly;
  bool operator==(const PartDefinition&) const = default;
};

// Structural checks only; the optional kernel validates exact solids.
bool valid_part_definition(const PartDefinition& definition);

// Applies parameter_bindings to a mutable definition using evaluated values.
// Returns false for an unknown parameter, unknown feature/field or an invalid
// integer value.
bool apply_parameter_bindings(PartDefinition& definition,
                              const ParameterValues& values);

// Removes a feature and every feature that transitively references it
// (sketch supports, extrusion sources, cut/fillet bodies, mirror/pattern
// sources). Returns false when the id is absent. The caller decides whether an
// empty result is acceptable.
bool erase_feature(PartDefinition& definition, FeatureId id);
std::optional<double> part_height(const PartDefinition& definition);

}  // namespace sketchcad
