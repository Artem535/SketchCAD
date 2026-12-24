#include <gtest/gtest.h>

#include <BRepBndLib.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <Bnd_Box.hxx>
#include <QColor>
#include <gp_Pnt.hxx>
#include <filesystem>
#include <set>
#include <string>
#include <variant>
#include <vector>

#include "house/house_component_builder.h"
#include "house/house_component_catalog.h"
#include "house/house_component_style.h"
#include "sketchcad/house_component.h"

namespace sketchcad {
namespace {

const std::filesystem::path kLibraryRoot =
    std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components";

HouseComponentInstance root_instance(const std::string& component_id,
                                     const std::string& version) {
  HouseComponentInstance instance;
  instance.id = "root";
  instance.component_id = component_id;
  instance.version = version;
  return instance;
}

struct Bounds {
  double x0 = 0;
  double x1 = 0;
  double y0 = 0;
  double y1 = 0;
  double z0 = 0;
  double z1 = 0;
};

Bounds bounds_of(const TopoDS_Shape& shape) {
  Bnd_Box box;
  BRepBndLib::Add(shape, box);
  Bounds bounds;
  box.Get(bounds.x0, bounds.y0, bounds.z0, bounds.x1, bounds.y1, bounds.z1);
  return bounds;
}

TEST(HouseComponentLibraryTest, LoadsRoofLibrary) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  std::set<std::string> ids;
  for (const HouseComponentDefinition& component : library.components()) {
    ids.insert(component.id);
    EXPECT_FALSE(component.parameters.empty()) << component.id;
    EXPECT_FALSE(component.material_slots.empty()) << component.id;
    EXPECT_EQ(component.version, "1.0.0");
  }
  for (const char* id :
       {"roof.hip", "roof.gable", "roof.gable_x", "roof.gable_y",
        "roof.lean_to", "roof.gable_carport", "roof.gable_trimmed",
        "roof.trim_gable_y", "roof.trim_gable_carport", "roof.trim_lean_to",
        "carport.roof", "gable.panel", "gable.infill", "gable.band"}) {
    EXPECT_EQ(ids.count(id), 1u) << id;
  }
  EXPECT_EQ(library.components().size(), 72u);
  const HouseComponentDefinition* composite =
      library.find("roof.gable_trimmed", "1.0.0");
  ASSERT_NE(composite, nullptr);
  ASSERT_EQ(composite->uses.size(), 1u);
  EXPECT_EQ(composite->uses.front().id, "trim");
  EXPECT_EQ(composite->uses.front().component, "roof.trim_gable_y");
  ASSERT_EQ(composite->anchors.size(), 3u);
  bool trim_anchor = false;
  for (const HouseComponentAnchor& anchor : composite->anchors) {
    if (anchor.id == "trim") trim_anchor = true;
  }
  EXPECT_TRUE(trim_anchor);
}

TEST(HouseComponentLibraryTest, BuildsEveryRoofComponent) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentBuilder builder;
  for (const HouseComponentDefinition& component : library.components()) {
    const auto resolved = resolve_house_component_instance(
        root_instance(component.id, component.version), library, {});
    ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
        << component.id << ": "
        << std::get<HouseComponentError>(resolved).message;
    const auto built =
        builder.build(std::get<ResolvedHouseComponent>(resolved), library);
    ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
        << component.id << ": " << std::get<HouseComponentError>(built).message;
    EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull())
        << component.id;
  }
}

TEST(HouseComponentLibraryTest, CatalogListsRoofComponents) {
  const std::string catalog = house_components::catalog_text();
  EXPECT_NE(catalog.find("roof.gable_y"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("roof.hip"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("width"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("roof"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("component"), std::string::npos) << catalog;
}

TEST(HouseComponentLibraryTest, RoofOverrideChangesShape) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance default_instance =
      root_instance("roof.gable_y", "1.0.0");
  HouseComponentInstance wide_instance = default_instance;
  wide_instance.parameters["width"] = "12000";
  const auto default_resolved =
      resolve_house_component_instance(default_instance, library, {});
  const auto wide_resolved =
      resolve_house_component_instance(wide_instance, library, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(default_resolved));
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(wide_resolved));
  HouseComponentBuilder builder;
  const auto default_built = builder.build(
      std::get<ResolvedHouseComponent>(default_resolved), library);
  const auto wide_built =
      builder.build(std::get<ResolvedHouseComponent>(wide_resolved), library);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(default_built));
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(wide_built));
  const Bounds default_bounds = bounds_of(compose_house_component_shape(
      std::get<HouseComponentGeometry>(default_built)));
  const Bounds wide_bounds = bounds_of(compose_house_component_shape(
      std::get<HouseComponentGeometry>(wide_built)));
  EXPECT_GT(wide_bounds.x1 - wide_bounds.x0,
            default_bounds.x1 - default_bounds.x0 + 100.0);
}

TEST(HouseComponentLibraryTest, LoadsFacadeLibrary) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const std::vector<std::string> ids{
      "facade.plaster",    "facade.wood",       "facade.panels",
      "facade.brick",      "facade.stone",      "window.standard",
      "window.trim",       "window.sill",       "window.curtain",
      "glazing.panel",     "door.standard",     "door.entry",
      "door.trim",         "trim.gable_band",   "trim.railing",
      "porch.column",      "porch.deck",        "porch.railing",
      "porch.step",        "porch.assembly",    "column.plain",
      "column.base",       "site.plinth",       "site.paving",
      "site.chimney",      "site.chimney_cap",  "site.step",
      "gutter.horizontal", "gutter.funnel",     "gutter.y",
      "downspout.elbow",   "downspout.vertical"};
  for (const std::string& id : ids) {
    const HouseComponentDefinition* component = library.find(id, "1.0.0");
    ASSERT_NE(component, nullptr) << id;
    EXPECT_FALSE(component->parameters.empty()) << id;
    EXPECT_FALSE(component->material_slots.empty()) << id;
    EXPECT_EQ(component->version, "1.0.0");
  }
  EXPECT_EQ(ids.size(), 32u);
}

TEST(HouseComponentLibraryTest, BuildsEveryFacadeComponent) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const std::vector<std::string> ids{
      "facade.plaster",    "facade.wood",       "facade.panels",
      "facade.brick",      "facade.stone",      "window.standard",
      "window.trim",       "window.sill",       "window.curtain",
      "glazing.panel",     "door.standard",     "door.entry",
      "door.trim",         "trim.gable_band",   "trim.railing",
      "porch.column",      "porch.deck",        "porch.railing",
      "porch.step",        "porch.assembly",    "column.plain",
      "column.base",       "site.plinth",       "site.paving",
      "site.chimney",      "site.chimney_cap",  "site.step",
      "gutter.horizontal", "gutter.funnel",     "gutter.y",
      "downspout.elbow",   "downspout.vertical"};
  HouseComponentBuilder builder;
  for (const std::string& id : ids) {
    const auto resolved = resolve_house_component_instance(
        root_instance(id, "1.0.0"), library, {});
    ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
        << id << ": " << std::get<HouseComponentError>(resolved).message;
    const auto built =
        builder.build(std::get<ResolvedHouseComponent>(resolved), library);
    ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
        << id << ": " << std::get<HouseComponentError>(built).message;
    EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull()) << id;
  }
}

TEST(HouseComponentLibraryTest, CatalogListsFacadeComponents) {
  const std::string catalog = house_components::catalog_text();
  EXPECT_NE(catalog.find("facade.plaster"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("window.standard"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("door.entry"), std::string::npos) << catalog;
}

TEST(HouseComponentStyleTest, OverrideMaterialWins) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentGeometry geometry;
  geometry.component_id = "roof.gable_y";
  geometry.version = "1.0.0";
  geometry.materials["roof"] = "roof_brown";
  const QColor color =
      house_component_color(geometry, library, {}, QColor("#123456"));
  EXPECT_EQ(color.name(), QStringLiteral("#3f3833"));
}

TEST(HouseComponentStyleTest, HouseAssignmentUsedWithoutOverride) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentGeometry geometry;
  geometry.component_id = "roof.gable_y";
  geometry.version = "1.0.0";
  const QColor color = house_component_color(
      geometry, library, {{"roof", "roof_gray"}}, QColor("#123456"));
  EXPECT_EQ(color.name(), QStringLiteral("#4d4f55"));
}

TEST(HouseComponentStyleTest, FallsBackToCategory) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentGeometry geometry;
  geometry.component_id = "roof.gable_y";
  geometry.version = "1.0.0";
  const QColor color =
      house_component_color(geometry, library, {}, QColor("#123456"));
  EXPECT_EQ(color.name(), QStringLiteral("#123456"));
}

TEST(HouseComponentLibraryTest, LoadsDetailComponents) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const std::vector<std::string> ids{
      "trim.fascia", "trim.bargeboard", "trim.soffit", "roof.ridge_cap",
      "roof.dormer", "facade.shutter", "facade.awning"};
  for (const std::string& id : ids) {
    const HouseComponentDefinition* component = library.find(id, "1.0.0");
    ASSERT_NE(component, nullptr) << id;
    EXPECT_FALSE(component->parameters.empty()) << id;
    EXPECT_FALSE(component->material_slots.empty()) << id;
    ASSERT_FALSE(component->anchors.empty()) << id;
    EXPECT_EQ(component->anchors.front().id, "support");
  }
}

TEST(HouseComponentLibraryTest, BuildsEveryDetailComponent) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentBuilder builder;
  for (const char* id :
       {"trim.fascia", "trim.bargeboard", "trim.soffit", "roof.ridge_cap",
        "roof.dormer", "facade.shutter", "facade.awning"}) {
    const auto resolved =
        resolve_house_component_instance(root_instance(id, "1.0.0"), library, {});
    ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
        << id << ": " << std::get<HouseComponentError>(resolved).message;
    const auto built =
        builder.build(std::get<ResolvedHouseComponent>(resolved), library);
    ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
        << id << ": " << std::get<HouseComponentError>(built).message;
    EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull()) << id;
  }
}

TEST(HouseComponentLibraryTest, CatalogListsDetailComponents) {
  const std::string catalog = house_components::catalog_text();
  EXPECT_NE(catalog.find("trim.fascia"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("facade.shutter"), std::string::npos) << catalog;
}

TEST(HouseComponentLibraryTest, RoofAnchorsAreParametric) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  for (const char* id : {"roof.gable_y", "roof.gable_x"}) {
    const HouseComponentDefinition* component = library.find(id, "1.0.0");
    ASSERT_NE(component, nullptr) << id;
    bool ridge = false;
    for (const HouseComponentAnchor& anchor : component->anchors) {
      if (anchor.id != "ridge") continue;
      ridge = true;
      EXPECT_TRUE(anchor.origin_expressions.has_value()) << id;
    }
    EXPECT_TRUE(ridge) << id;
  }
  const HouseComponentDefinition* composite =
      library.find("roof.gable_trimmed", "1.0.0");
  ASSERT_NE(composite, nullptr);
  EXPECT_GE(composite->anchors.size(), 2u);
}

TEST(HouseComponentLibraryTest, LoadsComplexForms) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  for (const char* id : {"roof.cross_gable", "window.arch", "window.bay",
                         "door.double", "roof.gable_xl"}) {
    const HouseComponentDefinition* component = library.find(id, "1.0.0");
    ASSERT_NE(component, nullptr) << id;
    EXPECT_FALSE(component->parameters.empty()) << id;
    EXPECT_FALSE(component->material_slots.empty()) << id;
  }
}

TEST(HouseComponentLibraryTest, BuildsEveryComplexForm) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentBuilder builder;
  for (const char* id : {"roof.cross_gable", "window.arch", "window.bay",
                         "door.double", "roof.gable_xl"}) {
    const auto resolved =
        resolve_house_component_instance(root_instance(id, "1.0.0"), library, {});
    ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
        << id << ": " << std::get<HouseComponentError>(resolved).message;
    const auto built =
        builder.build(std::get<ResolvedHouseComponent>(resolved), library);
    ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
        << id << ": " << std::get<HouseComponentError>(built).message;
    EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull()) << id;
  }
}

TEST(HouseComponentLibraryTest, CatalogListsComplexForms) {
  const std::string catalog = house_components::catalog_text();
  EXPECT_NE(catalog.find("roof.cross_gable"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("window.arch"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("window.bay"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("door.double"), std::string::npos) << catalog;
}

TEST(HouseComponentLibraryTest, LoadsHouseShell) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const HouseComponentDefinition* shell = library.find("house.shell", "1.0.0");
  ASSERT_NE(shell, nullptr);
  ASSERT_FALSE(shell->parameters.empty());
  ASSERT_FALSE(shell->material_slots.empty());
  HouseComponentBuilder builder;
  const auto resolved = resolve_house_component_instance(
      root_instance("house.shell", "1.0.0"), library, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  const auto built =
      builder.build(std::get<ResolvedHouseComponent>(resolved), library);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull());
}

TEST(HouseComponentLibraryTest, LoadsOpenHouseShell) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const HouseComponentDefinition* shell =
      library.find("house.shell_open", "1.0.0");
  ASSERT_NE(shell, nullptr);
  EXPECT_GE(shell->parameters.size(), 8u);
  HouseComponentBuilder builder;
  const auto resolved = resolve_house_component_instance(
      root_instance("house.shell_open", "1.0.0"), library, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  const auto built =
      builder.build(std::get<ResolvedHouseComponent>(resolved), library);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull());
}

TEST(HouseComponentLibraryTest, LoadsLegacyObjectMapping) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  ASSERT_NE(library.find_legacy_object_id("roof_gable_y"), nullptr);
  EXPECT_EQ(library.find_legacy_object_id("roof_gable_y")->id, "roof.gable_y");
  ASSERT_NE(library.find_legacy_object_id("window"), nullptr);
  EXPECT_EQ(library.find_legacy_object_id("window")->id, "window.standard");
  ASSERT_NE(library.find_legacy_object_id("downspout"), nullptr);
  EXPECT_EQ(library.find_legacy_object_id("downspout")->id,
            "downspout.vertical");
  EXPECT_EQ(library.find_legacy_object_id("house_full"), nullptr);
  EXPECT_EQ(library.find_legacy_object_id("house.shell"), nullptr);
}

TEST(HouseComponentLibraryTest, LoadsAdditionalForms) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  for (const char* id : {"roof.l_gable", "window.vitrine",
                         "trim.corner_board"}) {
    const HouseComponentDefinition* component = library.find(id, "1.0.0");
    ASSERT_NE(component, nullptr) << id;
    EXPECT_FALSE(component->parameters.empty()) << id;
    EXPECT_FALSE(component->material_slots.empty()) << id;
  }
}

TEST(HouseComponentLibraryTest, BuildsEveryAdditionalForm) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentBuilder builder;
  for (const char* id : {"roof.l_gable", "window.vitrine",
                         "trim.corner_board"}) {
    const auto resolved =
        resolve_house_component_instance(root_instance(id, "1.0.0"), library, {});
    ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
        << id << ": " << std::get<HouseComponentError>(resolved).message;
    const auto built =
        builder.build(std::get<ResolvedHouseComponent>(resolved), library);
    ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
        << id << ": " << std::get<HouseComponentError>(built).message;
    EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull()) << id;
  }
}

TEST(HouseComponentLibraryTest, CatalogListsAdditionalForms) {
  const std::string catalog = house_components::catalog_text();
  EXPECT_NE(catalog.find("roof.l_gable"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("window.vitrine"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("trim.corner_board"), std::string::npos) << catalog;
}

TEST(HouseComponentLibraryTest, LoadsBalconyAndPlane) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  for (const char* id : {"roof.plane", "porch.balcony"}) {
    const HouseComponentDefinition* component = library.find(id, "1.0.0");
    ASSERT_NE(component, nullptr) << id;
    EXPECT_FALSE(component->parameters.empty()) << id;
    EXPECT_FALSE(component->material_slots.empty()) << id;
  }
}

TEST(HouseComponentLibraryTest, BuildsEveryBalconyAndPlane) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentBuilder builder;
  for (const char* id : {"roof.plane", "porch.balcony"}) {
    const auto resolved =
        resolve_house_component_instance(root_instance(id, "1.0.0"), library, {});
    ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
        << id << ": " << std::get<HouseComponentError>(resolved).message;
    const auto built =
        builder.build(std::get<ResolvedHouseComponent>(resolved), library);
    ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
        << id << ": " << std::get<HouseComponentError>(built).message;
    EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull()) << id;
  }
}

TEST(HouseComponentLibraryTest, CatalogListsBalconyAndPlane) {
  const std::string catalog = house_components::catalog_text();
  EXPECT_NE(catalog.find("roof.plane"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("porch.balcony"), std::string::npos) << catalog;
}

TEST(HouseComponentLibraryTest, LoadsRoofValley) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const HouseComponentDefinition* valley = library.find("roof.valley", "1.0.0");
  ASSERT_NE(valley, nullptr);
  EXPECT_FALSE(valley->parameters.empty());
  EXPECT_FALSE(valley->material_slots.empty());
}

TEST(HouseComponentLibraryTest, BuildsRoofValley) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const auto resolved = resolve_house_component_instance(
      root_instance("roof.valley", "1.0.0"), library, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  HouseComponentBuilder builder;
  const auto built =
      builder.build(std::get<ResolvedHouseComponent>(resolved), library);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull());
}

TEST(HouseComponentLibraryTest, CatalogListsRoofValley) {
  EXPECT_NE(house_components::catalog_text().find("roof.valley"),
            std::string::npos);
}

TEST(HouseComponentLibraryTest, LoadsRoofLoft) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const HouseComponentDefinition* loft = library.find("roof.loft", "1.0.0");
  ASSERT_NE(loft, nullptr);
  EXPECT_FALSE(loft->parameters.empty());
  EXPECT_FALSE(loft->material_slots.empty());
}

TEST(HouseComponentLibraryTest, BuildsRoofLoft) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const auto resolved = resolve_house_component_instance(
      root_instance("roof.loft", "1.0.0"), library, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  HouseComponentBuilder builder;
  const auto built =
      builder.build(std::get<ResolvedHouseComponent>(resolved), library);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull());
}

TEST(HouseComponentLibraryTest, CatalogListsRoofLoft) {
  EXPECT_NE(house_components::catalog_text().find("roof.loft"),
            std::string::npos);
}

TEST(HouseComponentLibraryTest, CarportRoofUsesMainEaveOrigin) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const auto resolved = resolve_house_component_instance(
      root_instance("roof.gable_carport", "1.0.0"), library, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  HouseComponentBuilder builder;
  const auto built =
      builder.build(std::get<ResolvedHouseComponent>(resolved), library);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  Bnd_Box box;
  BRepBndLib::Add(std::get<HouseComponentGeometry>(built).shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_LT(z0, -1.0);
  EXPECT_GT(z1, 1.0);
}

TEST(HouseComponentLibraryTest, LoadsSceneComponents) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  for (const char* id : {"scene.tree", "scene.shrub", "scene.fence"}) {
    const HouseComponentDefinition* component = library.find(id, "1.0.0");
    ASSERT_NE(component, nullptr) << id;
    EXPECT_FALSE(component->parameters.empty()) << id;
    EXPECT_FALSE(component->material_slots.empty()) << id;
  }
}

TEST(HouseComponentLibraryTest, BuildsEverySceneComponent) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentBuilder builder;
  for (const char* id : {"scene.tree", "scene.shrub", "scene.fence"}) {
    const auto resolved =
        resolve_house_component_instance(root_instance(id, "1.0.0"), library, {});
    ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
        << id << ": " << std::get<HouseComponentError>(resolved).message;
    const auto built =
        builder.build(std::get<ResolvedHouseComponent>(resolved), library);
    ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
        << id << ": " << std::get<HouseComponentError>(built).message;
    EXPECT_FALSE(std::get<HouseComponentGeometry>(built).shape.IsNull()) << id;
  }
}

TEST(HouseComponentLibraryTest, CatalogListsSceneComponents) {
  const std::string catalog = house_components::catalog_text();
  EXPECT_NE(catalog.find("scene.tree"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("scene.shrub"), std::string::npos) << catalog;
  EXPECT_NE(catalog.find("scene.fence"), std::string::npos) << catalog;
}

TEST(HouseComponentLibraryTest, BuildsShellLWithNotch) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  const HouseComponentDefinition* component =
      library.find("house.shell_l", "1.0.0");
  ASSERT_NE(component, nullptr);
  HouseComponentBuilder builder;
  const auto resolved =
      resolve_house_component_instance(root_instance("house.shell_l", "1.0.0"),
                                       library, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  const auto built =
      builder.build(std::get<ResolvedHouseComponent>(resolved), library);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built));
  Bnd_Box box;
  BRepBndLib::Add(std::get<HouseComponentGeometry>(built).shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x1 - x0, 12000.0, 2.0);
  EXPECT_NEAR(y1 - y0, 8000.0, 2.0);
  EXPECT_NEAR(z1 - z0, 3000.0, 2.0);
  const TopoDS_Shape& shape = std::get<HouseComponentGeometry>(built).shape;
  BRepClass3d_SolidClassifier notch(shape, gp_Pnt(1000, 1000, 1500), 1e-6);
  EXPECT_NE(notch.State(), TopAbs_IN);
  BRepClass3d_SolidClassifier wall(shape, gp_Pnt(6000, 100, 1500), 1e-6);
  EXPECT_EQ(wall.State(), TopAbs_IN);
}

TEST(HouseComponentLibraryTest, BuildsPolygonShellWithNotch) {
  const auto loaded = load_house_component_library(kLibraryRoot);
  ASSERT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded));
  const auto& library = std::get<HouseComponentLibrary>(loaded);
  HouseComponentInstance instance = root_instance("house.shell_polygon", "1.0.0");
  instance.parameters["n"] = "6";
  const std::array<std::array<double, 2>, 6> points{{{4500, 0},    {12000, 0},
                                                     {12000, 8000}, {0, 8000},
                                                     {0, 2500},     {4500, 2500}}};
  for (int i = 0; i < 6; ++i) {
    instance.parameters["x" + std::to_string(i)] = std::to_string(points[i][0]);
    instance.parameters["y" + std::to_string(i)] = std::to_string(points[i][1]);
  }
  instance.parameters["width"] = "12000";
  instance.parameters["depth"] = "8000";
  instance.parameters["height"] = "3000";
  instance.parameters["wall_thickness"] = "200";
  const auto resolved =
      resolve_house_component_instance(instance, library, {});
  ASSERT_TRUE(std::holds_alternative<ResolvedHouseComponent>(resolved))
      << std::get<HouseComponentError>(resolved).message;
  HouseComponentBuilder builder;
  const auto built =
      builder.build(std::get<ResolvedHouseComponent>(resolved), library);
  ASSERT_TRUE(std::holds_alternative<HouseComponentGeometry>(built))
      << std::get<HouseComponentError>(built).message;
  Bnd_Box box;
  BRepBndLib::Add(std::get<HouseComponentGeometry>(built).shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x1 - x0, 12000.0, 2.0);
  EXPECT_NEAR(y1 - y0, 8000.0, 2.0);
  EXPECT_NEAR(z1 - z0, 3000.0, 2.0);
  const TopoDS_Shape& shape = std::get<HouseComponentGeometry>(built).shape;
  BRepClass3d_SolidClassifier notch(shape, gp_Pnt(1000, 1000, 1500), 1e-6);
  EXPECT_NE(notch.State(), TopAbs_IN);
  BRepClass3d_SolidClassifier wall(shape, gp_Pnt(6000, 100, 1500), 1e-6);
  EXPECT_EQ(wall.State(), TopAbs_IN);
}

}  // namespace
}  // namespace sketchcad
