#pragma once

#include <optional>
#include <vector>

#include "sketchcad/sketch.h"

namespace sketchcad {

struct LinearPattern {
  int count_x = 1;
  int count_y = 1;
  double step_x = 0;
  double step_y = 0;
};

// Duplicates every entity in the sketch at a rectangular grid of offsets.
// Returns the new entity ids, or nullopt without changing the sketch when the
// pattern is empty, non-finite or runs out of ids.
std::optional<std::vector<EntityId>> pattern_linear(Sketch& sketch,
                                                    const LinearPattern& pattern);

enum class MirrorAxis { kX, kY };

// Adds mirrored copies of every entity: kX flips Y, kY flips X.
std::optional<std::vector<EntityId>> mirror_sketch(Sketch& sketch,
                                                   MirrorAxis axis);

}  // namespace sketchcad
