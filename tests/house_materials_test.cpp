#include <gtest/gtest.h>

#include <fstream>
#include <set>
#include <string>

#include "sketchcad/house_materials.h"

namespace {

std::string source_root() { return SKETCHCAD_SOURCE_DIR; }

}  // namespace

TEST(HouseMaterials, CatalogHasUniqueMaterialsAndSlots) {
  const auto& materials = sketchcad::house_materials();
  const auto& slots = sketchcad::house_material_slots();
  EXPECT_EQ(materials.size(), 11u);
  EXPECT_EQ(slots.size(), 10u);
  std::set<std::string> ids;
  for (const auto& material : materials) {
    EXPECT_FALSE(material.id.empty());
    EXPECT_TRUE(ids.insert(material.id).second) << material.id;
    EXPECT_FALSE(material.title.empty());
    EXPECT_GT(material.roughness, 0.0);
    EXPECT_LE(material.roughness, 1.0);
    EXPECT_GE(material.metallic, 0.0);
    EXPECT_LE(material.metallic, 1.0);
    EXPECT_GT(material.uv_scale, 0.0);
  }
  std::set<std::string> slot_ids;
  for (const auto& slot : slots) {
    EXPECT_TRUE(slot_ids.insert(slot.id).second) << slot.id;
    EXPECT_NE(sketchcad::find_house_material_slot(slot.id), nullptr);
  }
  EXPECT_EQ(sketchcad::find_house_material("plaster_beige")->id, "plaster_beige");
  EXPECT_EQ(sketchcad::find_house_material("missing"), nullptr);
  EXPECT_EQ(sketchcad::find_house_material_slot("roof")->kind,
            sketchcad::FacadeBoxKind::kRoof);
  EXPECT_EQ(sketchcad::house_material_slot_for_kind(
                sketchcad::FacadeBoxKind::kWindowFrame)->id,
            "window_frame");
}

TEST(HouseMaterials, FilamentSurfaceMaterialIsDoubleSided) {
  std::ifstream source(source_root() + "/assets/filament/house_surface.mat");
  ASSERT_TRUE(source.good());
  const std::string text((std::istreambuf_iterator<char>(source)),
                         std::istreambuf_iterator<char>());
  EXPECT_NE(text.find("doubleSided : true"), std::string::npos) << text;
}

TEST(HouseMaterials, TextureFilesExistForTexturedMaterials) {
  for (const auto& material : sketchcad::house_materials()) {
    if (material.albedo.empty()) continue;
    EXPECT_TRUE(std::ifstream(source_root() + "/assets/" + material.albedo).good())
        << material.id << " " << material.albedo;
    EXPECT_TRUE(std::ifstream(source_root() + "/assets/" + material.normal).good())
        << material.id << " " << material.normal;
    EXPECT_TRUE(std::ifstream(source_root() + "/assets/" + material.roughness_map).good())
        << material.id << " " << material.roughness_map;
  }
  EXPECT_TRUE(std::ifstream(source_root() + "/assets/materials/LICENSE.txt").good());
}
