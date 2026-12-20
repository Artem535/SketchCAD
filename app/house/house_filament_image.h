#pragma once

#include <QImage>
#include <QString>

namespace sketchcad {
struct FacadeLayout;
}
struct SketchcadFilamentCamera;
struct SketchcadFilamentColors;

// Renders a facade layout with Filament to a top-down RGBA8888 image. An empty
// hdri_path selects the bundled CC0 environment map. On failure returns a null
// image and writes a human-readable reason to error when non-null.
QImage render_house_filament_image(const sketchcad::FacadeLayout& layout,
                                   int width, int height,
                                   const QString& hdri_path = QString(),
                                   QString* error = nullptr,
                                   const SketchcadFilamentCamera* camera =
                                       nullptr,
                                   int quality = 1,
                                   const SketchcadFilamentColors* colors =
                                       nullptr);
