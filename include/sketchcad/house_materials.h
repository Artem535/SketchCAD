#pragma once

#include <array>
#include <string>
#include <string_view>
#include <vector>

#include "sketchcad/facade_layout.h"

namespace sketchcad {

// A built-in PBR material of the house material library. Texture paths are
// relative to the repository `assets/` directory; empty means no image map.
struct HouseMaterial {
  std::string id;
  std::string title;
  std::string category;
  std::string base_color;
  std::string albedo;
  std::string normal;
  std::string roughness_map;
  double roughness = 0.7;
  double metallic = 0.0;
  double uv_scale = 0.5;
  // Linear RGB multiplier applied to the albedo map so the texture's average
  // matches the intended palette colour. {1,1,1} for untextured materials.
  std::array<double, 3> tint = {1.0, 1.0, 1.0};
  std::string license;
  std::string source;
};

// A stable material slot of a house. Each slot corresponds to exactly one
// FacadeBoxKind; the UI and `.house` declarations use the slot ids.
struct HouseMaterialSlot {
  std::string id;
  std::string title;
  FacadeBoxKind kind;
};

// Built-in CC0 material catalog (v0) and the ten curated house slots. The
// vectors are process-lifetime constants; callers must not retain pointers
// across a catalog reload (the v0 catalog is static).
const std::vector<HouseMaterial>& house_materials();
const std::vector<HouseMaterialSlot>& house_material_slots();

const HouseMaterial* find_house_material(std::string_view id);
const HouseMaterialSlot* find_house_material_slot(std::string_view id);
const HouseMaterialSlot* house_material_slot_for_kind(FacadeBoxKind kind);

}  // namespace sketchcad
