#pragma once

#include <optional>
#include <string_view>

#include "sketchcad/sketch.h"

namespace sketchcad {

// Deterministic 5x7 block font: every filled cell run becomes a rectangle.
// Text is centered on the face frame; uppercase only (lowercase is folded).
std::optional<Sketch> make_text_sketch(std::string_view text, double height);

}  // namespace sketchcad
