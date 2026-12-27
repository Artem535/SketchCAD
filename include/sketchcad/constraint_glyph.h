#pragma once

#include <vector>

#include "sketchcad/constraint.h"
#include "sketchcad/sketch.h"
#include "sketchcad/sketch_view.h"

namespace sketchcad {
// Screen-space badge layout for geometric constraints (U14). Dimensions keep
// their ESKD labels and are not listed here.
struct ConstraintGlyphStyle {
  // Distance from the anchor to the badge centre, in screen pixels.
  double offset_px = 24;
  // Two badges closer than this are pushed apart, in screen pixels.
  double spacing_px = 28;
};

struct ConstraintGlyph {
  EntityId constraint = 0;
  ConstraintKind kind = ConstraintKind::kHorizontal;
  // Badge centre in screen pixels.
  ScreenPoint position{0, 0};
};

// One glyph per non-dimension constraint whose first entity exists, in
// constraint ID order. Positions avoid other glyphs; the result depends only
// on the sketch, the view and the style.
std::vector<ConstraintGlyph> layout_constraint_glyphs(
    const Sketch&, const ViewTransform&,
    const ConstraintGlyphStyle& = {});
}  // namespace sketchcad
