#pragma once

#include <QString>

#include <vector>

#include "sketchcad/image_trace.h"

struct ImageRegionTraceOptions {
  double width_mm = 50.0;
  bool all_components = true;
  bool invert = false;
  bool exclude_border = true;
};

// Decodes an image, segments it by Otsu luminance, optionally inverts the mask,
// traces every foreground component and returns contours scaled together to
// the union width. Y points up and the result is centred at the origin.
std::vector<sketchcad::TraceContours> trace_image_regions(
    const QString& path, const ImageRegionTraceOptions& options);
