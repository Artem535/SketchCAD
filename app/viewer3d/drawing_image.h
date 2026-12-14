#pragma once

#include <QImage>

#include <array>
#include <optional>
#include <string>

#include "sketchcad/part_definition.h"

namespace sketchcad {

// The automatic read-only drawing sheet for a part: orthographic views plus
// an isometric view with overall X/Y/Z dimensions. The sheet is regenerated
// from the current definition; it does not store manual annotations.
struct PartDrawing {
  QImage image;
  std::array<double, 6> bounds{};
};

std::optional<PartDrawing> render_part_drawing(const PartDefinition& definition,
                                               int width = 1600,
                                               int height = 1130);
std::optional<std::string> render_part_drawing_data_url(
    const PartDefinition& definition, int width = 1600, int height = 1130);

}  // namespace sketchcad
