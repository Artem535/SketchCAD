#include "house/house_filament_image.h"

#include <QByteArray>
#include <QString>

#include <cstdlib>

#include "house/house_filament_abi.h"

#ifndef SKETCHCAD_HDRI_PATH
#define SKETCHCAD_HDRI_PATH ""
#endif

QImage render_house_filament_image(const sketchcad::FacadeLayout& layout,
                                   int width, int height,
                                   const QString& hdri_path, QString* error,
                                   const SketchcadFilamentCamera* camera) {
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
  const int ok = sketchcad_house_filament_render(
      layout.boxes.data(), static_cast<int>(layout.boxes.size()), width, height,
      utf8.constData(), camera, &pixels, &out_width, &out_height, message,
      static_cast<int>(sizeof(message)));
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
