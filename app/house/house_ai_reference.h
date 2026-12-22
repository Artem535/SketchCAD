#pragma once

#include <string>
#include <string_view>

namespace sketchcad::house_ai {

constexpr const char* kHouseReferenceTool = "house_decl_reference";

// Returns one section of the house-decl reference. Unknown sections return an
// empty string; callers use house_decl_reference_sections() to validate.
std::string house_decl_reference_text(std::string_view section);

bool valid_house_decl_reference_section(std::string_view section);

}  // namespace sketchcad::house_ai
