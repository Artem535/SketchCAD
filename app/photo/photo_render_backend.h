#pragma once

#include <QString>

#include <memory>

namespace sketchcad::photo {

struct PhotoRenderOptions {
  int width = 640;
  int height = 360;
  int samples = 8;
  double seconds = 4.0;
};

// A photo backend returns a PNG data URL for an already exported neutral house
// scene JSON. Engines stay external processes; this interface is the seam for
// a future embedded C++ implementation.
class PhotoRenderBackend {
 public:
  virtual ~PhotoRenderBackend() = default;
  virtual QString name() const = 0;
  virtual QString render(const QString& scene_path,
                         const PhotoRenderOptions& options,
                         QString* error = nullptr) = 0;
};

// Selects the backend from SKETCHCAD_PHOTO_BACKEND ("blender" by default,
// "luxcore" for the no-Blender backend).
std::unique_ptr<PhotoRenderBackend> make_photo_render_backend(
    QString* error = nullptr, const QString& choice = QString());

}  // namespace sketchcad::photo
