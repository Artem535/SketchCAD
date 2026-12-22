#pragma once

#include <QJsonObject>

#include <string>

namespace sketchcad::house_ai {

// Converts a structured house model (plan, walls, openings, roofs, materials,
// photo and scene) into house-decl. Returns false with a field-specific error.
bool house_model_to_declaration(const QJsonObject& model,
                                std::string* declaration,
                                std::string* error);

}  // namespace sketchcad::house_ai
