#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "sketchcad/sketch.h"

namespace sketchcad {

// Pixel-space contours of the largest foreground object: one outer loop and
// its holes. Coordinates are pixel corners (y grows down); the caller scales
// and flips them into millimetres.
struct TraceContours {
  std::vector<Position> outer;
  std::vector<std::vector<Position>> holes;
};

// Otsu threshold on an 8-bit grayscale image. The object is the polarity that
// is less common on the image border, so both light-on-dark and dark-on-light
// references work. Returns one byte per pixel (0/1); empty on invalid input.
std::vector<std::uint8_t> otsu_foreground_mask(
    std::span<const std::uint8_t> gray, int width, int height);

// Traces the largest 8-connected foreground component, its outer boundary and
// enclosed holes. Polygons are simplified with Douglas-Peucker in pixels.
// Holes smaller than `min_hole_area_px` are ignored.
TraceContours trace_foreground_mask(std::span<const std::uint8_t> mask,
                                    int width, int height,
                                    double simplify_tolerance_px = 2.0,
                                    double min_hole_area_px = 20.0);

// Traces every 8-connected foreground component, largest first. Components
// smaller than `min_component_area_px` are skipped; with
// `exclude_border_components` any component touching the image boundary is
// skipped as well. Holes smaller than `min_hole_area_px` are ignored.
std::vector<TraceContours> trace_mask_regions(
    std::span<const std::uint8_t> mask, int width, int height,
    double simplify_tolerance_px = 2.0, double min_component_area_px = 20.0,
    double min_hole_area_px = 20.0, bool exclude_border_components = false);

}  // namespace sketchcad
