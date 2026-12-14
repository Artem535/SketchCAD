#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "sketchcad/part_definition.h"

namespace sketchcad {

// One component's frame for the frame-based assembly solver. `center` is the
// component's original geometry bounds centre (model coordinates);
// `translation` is the placement offset and `rotation` is the placed XYZ
// Euler rotation in degrees, exactly as stored in AssemblyPlacement/AssemblyMesh.
struct AssemblyFrame {
  AssemblyComponentRef component;
  std::array<double, 3> center{0, 0, 0};
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
};

enum class AssemblySolveStatus {
  kSolved,
  kUnsatisfied,
  kInvalidInput,
  kNumericalFailure,
};

struct AssemblySolveResult {
  AssemblySolveStatus status = AssemblySolveStatus::kInvalidInput;
  std::vector<AssemblyFrame> components;
  std::vector<std::uint64_t> violated;
  double max_length_residual = 0;
  double max_axis_residual = 0;
};

// Solves the rigid component placements for the given frame constraints. On a
// failure no geometry is changed: `components` is empty for invalid input or
// numerical failure and contains the original frames when constraints cannot
// be satisfied. Positions/rotations are written only for a solved system.
AssemblySolveResult solve_assembly(const std::vector<AssemblyFrame>& components,
                                   const std::vector<AssemblyConstraint>& constraints);

enum class AssemblyDiagnosisStatus {
  kConsistent,
  kRedundant,
  kConflicting,
  kUnknown,
};

struct AssemblyDiagnosis {
  AssemblyDiagnosisStatus status = AssemblyDiagnosisStatus::kUnknown;
  std::optional<int> dof;
  std::optional<int> rank;
  std::vector<std::uint64_t> violated;
  std::vector<std::uint64_t> dependent;
};

// DOF/rank/dependency analysis for the same frame-based constraint set. The
// Jacobian excludes fixed components and has one row group per active
// constraint; conflicting constraints are still reported when no solution
// exists.
AssemblyDiagnosis diagnose_assembly(
    const std::vector<AssemblyFrame>& components,
    const std::vector<AssemblyConstraint>& constraints);

}  // namespace sketchcad
