#pragma once

#include <QString>

#include <optional>

#include "sketchcad/image_trace.h"

// Decodes `path`, segments it with Otsu, traces the largest object and scales
// the contours so the outer bounding box is `width_mm` wide and centred at
// (0, 0) with y up. Returns nullopt when the image cannot be read or the
// silhouette is too small.
std::optional<sketchcad::TraceContours> trace_reference_image(
    const QString& path, double width_mm);
