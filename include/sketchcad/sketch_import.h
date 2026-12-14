#pragma once

#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "sketchcad/sketch.h"

namespace sketchcad {

struct ImportOptions {
  double scale = 1.0;
  bool flip_y = true;
};

using ImportResult = std::variant<Sketch, std::string>;

// Minimal ASCII DXF: LINE, CIRCLE, ARC and LWPOLYLINE in the ENTITIES section.
ImportResult import_dxf(std::string_view text,
                        const ImportOptions& options = {});

// Minimal SVG: path (M/L/H/V/C/Q/Z), circle and rect. Curves are sampled into
// line segments; transforms and arcs are not supported.
ImportResult import_svg(std::string_view text,
                        const ImportOptions& options = {});

// One filled colour region of an SVG. `color` is the normalized `fill` value
// (for example "#1b1f24"); fill="none" shapes are not returned.
struct ImportedRegion {
  std::string color;
  Sketch sketch;
};

using RegionImportResult = std::variant<std::vector<ImportedRegion>, std::string>;

// Parses an SVG tree (svg/g/defs), inherits `fill` and applies transform
// attributes on groups and shapes. Supports path M/L/H/V/C/Q/Z, circle and
// rect. Returns one sketch per fill colour, in first-appearance order.
RegionImportResult import_svg_regions(std::string_view text,
                                      const ImportOptions& options = {});

// Appends every entity of `source` to `target`, remapping point ids. Used by
// the file-import command so an imported logo joins the active sketch.
bool append_sketch(Sketch& target, const Sketch& source);

}  // namespace sketchcad
