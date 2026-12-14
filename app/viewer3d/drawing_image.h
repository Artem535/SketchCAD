#pragma once

#include <QImage>

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "sketchcad/part_definition.h"

namespace sketchcad {

// The automatic read-only drawing sheet for a part: orthographic views plus
// an isometric view with overall X/Y/Z dimensions. The sheet is regenerated
// from the current definition; it does not store manual annotations.
struct PartDrawing {
  QImage image;
  std::array<double, 6> bounds{};
  // Feature dimension lines such as "Rhombus width 6.0 mm · count=15; ...".
  // The sheet prints up to six of them; the right panel has the full list.
  std::vector<std::string> notes;
  // Values actually drawn as dimension lines on orthographic views (GOST
  // style, without units): e.g. the two diagonals of a dimensioned rhombus.
  std::vector<std::string> view_dimensions;
};

std::optional<PartDrawing> render_part_drawing(const PartDefinition& definition,
                                               int width = 1600,
                                               int height = 1130);
std::optional<std::string> render_part_drawing_data_url(
    const PartDefinition& definition, int width = 1600, int height = 1130);

}  // namespace sketchcad
