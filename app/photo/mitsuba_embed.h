#pragma once

#include <QString>

namespace sketchcad::photo {

// Loads a Mitsuba XML scene and renders it to a PNG file through the Mitsuba
// C++ API. The Mitsuba runtime is initialized once per process. Used by the
// optional embedded photo backend; fails with an error instead of throwing.
bool render_mitsuba_xml(const QString& xml_path, const QString& output_path,
                        QString* error = nullptr);

}  // namespace sketchcad::photo
