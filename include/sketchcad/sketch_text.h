#pragma once

#include <optional>
#include <string_view>

#include "sketchcad/sketch.h"

namespace sketchcad {

// Deterministic 5x7 block font whose filled cells are merged into solid
// contours (counters stay as holes). Text is centered on the face frame;
// uppercase only (lowercase is folded).
std::optional<Sketch> make_text_sketch(std::string_view text, double height);

}  // namespace sketchcad
