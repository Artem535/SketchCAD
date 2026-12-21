#pragma once

#include <string>
#include <string_view>

#include "sketchcad/house_levels.h"

namespace sketchcad {

struct HouseDeclarationResult {
  bool ok = false;
  std::string error;
  HouseProject house;
};

// Compiles a small line-oriented house declaration into a HouseProject.
// The declaration is intentionally semantic (footprint, walls, roof, openings,
// chimney, carport, plinth), not a list of boxes.
HouseDeclarationResult compile_house_declaration(std::string_view text);

}  // namespace sketchcad
