#pragma once

#include <variant>

#include "sketchcad/parameters.h"
#include "sketchcad/part_definition.h"
#include "sketchcad/solver.h"

namespace sketchcad {

// A failed re-resolution of parameter-driven sketch dimensions.
struct DimensionParameterFailure {
  FeatureId sketch = 0;  // sketch feature owning the dimension, 0 for the table
  EntityId constraint = 0;  // dimension whose formula or value failed
  ParameterFailure
      parameter;  // formula failure, kNone for a value/solve failure
  bool invalid_value =
      false;  // the formula resolved outside the dimension limits
  bool solve_failed =
      false;  // the sketch could not be solved with the new values
  SolveStatus solve_status = SolveStatus::kSolved;
};

// Re-evaluates every dimension formula against the part parameters, writes the
// resolved numbers and re-solves each affected sketch. Returns the updated
// definition, or the failure without a partially updated result.
using DimensionResolution =
    std::variant<PartDefinition, DimensionParameterFailure>;
DimensionResolution resolve_part_dimensions(const PartDefinition& definition);

}  // namespace sketchcad
