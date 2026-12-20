#include "house/house_filament_image.h"

#include <QByteArray>
#include <QString>

#include <cstdlib>
#include <vector>

#include "house/house_filament_abi.h"

#ifndef SKETCHCAD_HDRI_PATH
#define SKETCHCAD_HDRI_PATH ""
#endif

QImage render_house_filament_image(const sketchcad::FacadeLayout& layout,
                                   int width, int height,
                                   const QString& hdri_path, QString* error,
                                   const SketchcadFilamentCamera* camera,
                                   int quality,
                                   const SketchcadFilamentColors* colors) {
  if (error) error->clear();
  const QString path =
      hdri_path.isEmpty() ? QString::fromUtf8(SKETCHCAD_HDRI_PATH) : hdri_path;
  if (path.isEmpty()) {
    if (error) *error = QStringLiteral("filament_hdri_not_configured");
    return {};
  }
  unsigned char* pixels = nullptr;
  int out_width = 0;
  int out_height = 0;
  char message[512] = {};
  const QByteArray utf8 = path.toUtf8();
  std::vector<SketchcadFilamentTriangle> triangles;
  triangles.reserve(layout.triangles.size());
  for (const sketchcad::FacadeTriangle& source : layout.triangles) {
    SketchcadFilamentTriangle triangle{};
    triangle.kind = static_cast<int>(source.kind);
    for (int vertex = 0; vertex < 3; ++vertex)
      for (int axis = 0; axis < 3; ++axis)
        triangle.v[vertex][axis] = source.v[vertex][axis];
    triangles.push_back(triangle);
  }
  const int ok = sketchcad_house_filament_render_mesh_quality_colors(
      layout.boxes.data(), static_cast<int>(layout.boxes.size()),
      triangles.data(), static_cast<int>(triangles.size()), quality, width,
      height, utf8.constData(), camera, colors, &pixels, &out_width,
      &out_height, message, static_cast<int>(sizeof(message)));
  if (!ok) {
    if (error) {
      *error = message[0] ? QString::fromUtf8(message)
                          : QStringLiteral("filament_render_failed");
    }
    return {};
  }
  if (!pixels || out_width != width || out_height != height) {
    sketchcad_house_filament_free(pixels);
    if (error) *error = QStringLiteral("filament_bad_result");
    return {};
  }
  const QImage view(pixels, out_width, out_height, out_width * 4,
                    QImage::Format_RGBA8888);
  const QImage result = view.copy();
  sketchcad_house_filament_free(pixels);
  return result;
}
