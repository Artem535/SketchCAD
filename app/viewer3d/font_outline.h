#pragma once

#include <optional>

#include <QString>

#include "sketchcad/sketch.h"

namespace sketchcad {

// Converts `text` to closed outlines using a TTF/OTF file. The result is
// centered at the origin, Y points up, and its bounding-box height equals
// `height`. Curves are tessellated into polylines. The font file is not kept
// after the call.
std::optional<Sketch> font_text_sketch(const QString& font_path,
                                       const QString& text, double height);

}  // namespace sketchcad
