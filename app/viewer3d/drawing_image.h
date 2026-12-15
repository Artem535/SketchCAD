#pragma once

#include <QImage>

#include <array>
#include <optional>
#include <string>
#include <vector>

#include "sketchcad/part_definition.h"

namespace sketchcad {

// A dimension extracted from the final B-Rep geometry, not from a feature's
// metadata. `label` is the drawn text (e.g. "20", "4×Ø8", "12×R3").
struct DrawingAutoDimension {
  std::string kind;       // "linear", "diameter" or "radius"
  std::string label;      // "X", "Y", "Z", "diameter" or "radius"
  std::string drawn_text; // text printed on the sheet, e.g. "4×Ø8"
  double value = 0;
  std::string view;       // "front", "top" or "right"
  int count = 1;
  bool operator==(const DrawingAutoDimension&) const = default;
};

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
  // Dimensions derived from planar faces (axis chains) and cylindrical faces
  // (diameter/radius callouts) of the rebuilt body.
  std::vector<DrawingAutoDimension> auto_dimensions;
};

// Extracts the same B-Rep dimensions that render_part_drawing annotates,
// without producing the image. Used by the drawing panel and tests.
std::vector<DrawingAutoDimension> collect_part_auto_dimensions(
    const PartDefinition& definition);

std::optional<PartDrawing> render_part_drawing(const PartDefinition& definition,
                                               int width = 1600,
                                               int height = 1130);
std::optional<std::string> render_part_drawing_data_url(
    const PartDefinition& definition, int width = 1600, int height = 1130,
    std::vector<DrawingAutoDimension>* auto_dimensions = nullptr);

}  // namespace sketchcad
