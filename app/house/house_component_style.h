#pragma once

#include <QColor>
#include <map>
#include <string>

#include "house/house_component_builder.h"
#include "sketchcad/house_component.h"

namespace sketchcad {

// Resolves the base colour for one component geometry node:
// explicit material override -> house material assignment via mapped slot ->
// fallback. Textures/albedo are intentionally not applied here.
QColor house_component_color(
    const HouseComponentGeometry& geometry,
    const HouseComponentLibrary& library,
    const std::map<std::string, std::string>& material_assignments,
    const QColor& fallback);

}  // namespace sketchcad
