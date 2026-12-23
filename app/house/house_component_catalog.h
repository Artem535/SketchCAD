#pragma once

#include <filesystem>
#include <optional>
#include <string>

#include "sketchcad/house_component.h"

namespace sketchcad::house_components {

// File-backed component library root used by the app and AI reference.
std::filesystem::path root();

// Loads root(); returns nullopt with an error string when unavailable.
std::optional<HouseComponentLibrary> load(std::string* error = nullptr);

// Deterministic text catalog for the AI reference and tooling. A warning in
// the text states that the current house-decl syntax does not instantiate
// these components yet.
std::string catalog_text();

}  // namespace sketchcad::house_components
