#include "sketchcad/house_materials.h"

#include <algorithm>

namespace sketchcad {
namespace {

const std::vector<HouseMaterial>& catalog() {
  static const std::vector<HouseMaterial> materials = {
      {"plaster_beige", "Штукатурка бежевая", "Стены", "#d9cdb9",
       "materials/plaster_beige/albedo.jpg", "materials/plaster_beige/normal.jpg",
       "materials/plaster_beige/roughness.jpg", 0.86, 0.0, 0.5, {2.038, 2.328, 2.583}, "CC0-1.0",
       "https://polyhaven.com/a/beige_wall_001"},
      {"brick_red", "Кирпич красно-коричневый", "Стены", "#7d4a3a",
       "materials/brick_red/albedo.jpg", "materials/brick_red/normal.jpg",
       "materials/brick_red/roughness.jpg", 0.88, 0.0, 0.5, {1.493, 0.915, 0.858}, "CC0-1.0",
       "https://polyhaven.com/a/brick_wall_001"},
      {"brick_brown", "Кирпич тёмно-коричневый", "Стены", "#5c3f33",
       "materials/brick_red/albedo.jpg", "materials/brick_red/normal.jpg",
       "materials/brick_red/roughness.jpg", 0.88, 0.0, 0.5, {1.05, 0.78, 0.70}, "CC0-1.0",
       "https://polyhaven.com/a/brick_wall_001"},
      {"roof_gray", "Черепица серая", "Кровля", "#4d4f55",
       "materials/roof_gray/albedo.jpg", "materials/roof_gray/normal.jpg",
       "materials/roof_gray/roughness.jpg", 0.62, 0.0, 0.5, {0.389, 0.395, 0.466}, "CC0-1.0",
       "https://polyhaven.com/a/grey_roof_tiles_02"},
      {"roof_brown", "Черепица тёмно-коричневая", "Кровля", "#3f3833",
       "materials/roof_gray/albedo.jpg", "materials/roof_gray/normal.jpg",
       "materials/roof_gray/roughness.jpg", 0.62, 0.0, 0.5, {0.90, 0.80, 0.72}, "CC0-1.0",
       "https://polyhaven.com/a/grey_roof_tiles_02"},
      {"wood_honey", "Дерево медовое", "Дерево", "#9f6938",
       "materials/wood_honey/albedo.jpg", "materials/wood_honey/normal.jpg",
       "materials/wood_honey/roughness.jpg", 0.65, 0.0, 0.6, {0.954, 0.784, 0.449}, "CC0-1.0",
       "https://polyhaven.com/a/oak_wood_planks"},
      {"stone_beige", "Камень бежевый", "Цоколь", "#b0a18c",
       "materials/stone_beige/albedo.jpg", "materials/stone_beige/normal.jpg",
       "materials/stone_beige/roughness.jpg", 0.82, 0.0, 0.5, {1.741, 1.991, 2.392}, "CC0-1.0",
       "https://polyhaven.com/a/rustic_stone_wall_02"},
      {"paving_gray", "Брусчатка серая", "Площадка", "#8f9496",
       "materials/paving_gray/albedo.jpg", "materials/paving_gray/normal.jpg",
       "materials/paving_gray/roughness.jpg", 0.78, 0.0, 0.5, {1.983, 2.599, 3.477}, "CC0-1.0",
       "https://polyhaven.com/a/concrete_pavers"},
      {"white_paint", "Белая краска", "Отделка", "#f8f4ec", "", "", "", 0.45,
       0.0, 1.0, {1.0, 1.0, 1.0}, "built-in", "built-in"},
      {"glass_clear", "Стекло", "Стекло", "#7d95a8", "", "", "", 0.08, 0.85,
       1.0, {1.0, 1.0, 1.0}, "built-in", "built-in"},
      {"grass_green", "Трава и листва", "Растения", "#5d8a4a", "", "", "", 0.9,
       0.0, 0.5, {1.0, 1.0, 1.0}, "built-in", "built-in"},
  };
  return materials;
}

const std::vector<HouseMaterialSlot>& slots() {
  static const std::vector<HouseMaterialSlot> list = {
      {"wall", "Стены", FacadeBoxKind::kWall},
      {"roof", "Кровля", FacadeBoxKind::kRoof},
      {"panel", "Фронтон и панели", FacadeBoxKind::kPanel},
      {"plinth", "Цоколь", FacadeBoxKind::kPlinth},
      {"slab", "Площадка и дорожка", FacadeBoxKind::kSlab},
      {"trim", "Трим и водостоки", FacadeBoxKind::kGutter},
      {"window_frame", "Белые рамы и колонны", FacadeBoxKind::kWindowFrame},
      {"glass", "Стекло", FacadeBoxKind::kGlass},
      {"wood_frame", "Деревянные рамы", FacadeBoxKind::kDoor},
      {"accent", "Акцентная стена", FacadeBoxKind::kAccent},
  };
  return list;
}

}  // namespace

const std::vector<HouseMaterial>& house_materials() { return catalog(); }

const std::vector<HouseMaterialSlot>& house_material_slots() { return slots(); }

const HouseMaterial* find_house_material(std::string_view id) {
  const auto& materials = catalog();
  const auto found = std::find_if(
      materials.begin(), materials.end(),
      [id](const HouseMaterial& material) { return material.id == id; });
  return found == materials.end() ? nullptr : &*found;
}

const HouseMaterialSlot* find_house_material_slot(std::string_view id) {
  const auto& list = slots();
  const auto found = std::find_if(
      list.begin(), list.end(),
      [id](const HouseMaterialSlot& slot) { return slot.id == id; });
  return found == list.end() ? nullptr : &*found;
}

const HouseMaterialSlot* house_material_slot_for_kind(FacadeBoxKind kind) {
  const auto& list = slots();
  const auto found = std::find_if(
      list.begin(), list.end(),
      [kind](const HouseMaterialSlot& slot) { return slot.kind == kind; });
  return found == list.end() ? nullptr : &*found;
}

}  // namespace sketchcad
