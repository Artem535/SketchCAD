#pragma once

#include <optional>
#include <string>

#include "sketchcad/part_definition.h"

// Software isometric snapshot of the current part, as a PNG data URL. Uses the
// OCCT triangulation and QPainter, so it needs neither a GL context nor the GUI
// thread; the AI worker can attach it to the next provider request.
std::optional<std::string> render_part_snapshot(
    const sketchcad::PartDefinition& definition, int size = 512);
