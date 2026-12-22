#pragma once

#include <QString>

namespace sketchcad::photo {

struct MitsubaSceneOptions {
  int width = 960;
  int height = 540;
  int samples = 1024;
  QString assets_root;
};

// Converts a sketchcad-house-scene-v1 JSON into a Mitsuba XML scene and its
// PLY mesh assets. This is the C++ replacement for the Python exporter.
bool export_mitsuba_scene(const QString& scene_json_path, const QString& xml_path,
                          const MitsubaSceneOptions& options,
                          QString* error = nullptr);

}  // namespace sketchcad::photo
