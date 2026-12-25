#include <gtest/gtest.h>

#include <BRepAlgoAPI_Common.hxx>
#include <BRepBndLib.hxx>
#include <BRepGProp.hxx>
#include <Bnd_Box.hxx>
#include <GProp_GProps.hxx>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <string>
#include <variant>

#include "house/house_object_builder.h"
#include "sketchcad/house_object_library.h"
#include "sketchcad/house_levels.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/project_io.h"

namespace {

const std::string kRoot = std::string(SKETCHCAD_SOURCE_DIR) + "/examples";

}  // namespace

TEST(HouseObjectBuilder, EverySourceBuildsGeometry) {
  for (const auto& type : sketchcad::house_object_library()) {
    const auto result =
        sketchcad::build_house_object_shape(type, kRoot);
    ASSERT_TRUE(result.ok) << type.id << ": " << result.error;
    EXPECT_FALSE(result.shape.IsNull()) << type.id;
  }
}

TEST(HouseObjectBuilder, EveryObjectFileHasParameterMetadata) {
  for (const auto& type : sketchcad::house_object_library()) {
    std::ifstream file(kRoot + "/" + type.source, std::ios::binary);
    ASSERT_TRUE(file) << type.source;
    const std::string bytes((std::istreambuf_iterator<char>(file)),
                            std::istreambuf_iterator<char>());
    const auto decoded = sketchcad::decode_project(bytes);
    ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded))
        << type.source;
    const auto& data = std::get<sketchcad::ProjectData>(decoded);
    ASSERT_TRUE(data.part.has_value()) << type.source;
    EXPECT_FALSE(data.part->parameter_specs.empty()) << type.source;
    EXPECT_FALSE(data.part->parameters.empty()) << type.source;
  }
}

TEST(HouseObjectBuilder, CombinedRoofParametersControlOverhang) {
  std::ifstream file(kRoot + "/house-objects/roof_gable_carport.sketchcad",
                     std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto decoded = sketchcad::decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded));
  const auto& data = std::get<sketchcad::ProjectData>(decoded);
  ASSERT_TRUE(data.part.has_value());
  sketchcad::PartDefinition part = *data.part;
  const auto has_parameter = [&part](const std::string& name) {
    return std::any_of(part.parameter_specs.begin(),
                       part.parameter_specs.end(),
                       [&name](const sketchcad::PartParameterSpec& spec) {
                         return spec.name == name;
                       });
  };
  EXPECT_TRUE(has_parameter("overhang"));
  EXPECT_TRUE(has_parameter("center"));
  const auto narrow = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(narrow));
  for (auto& parameter : part.parameters)
    if (parameter.name == "overhang") parameter.expression = "1000";
  const auto wide = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(wide));
  Bnd_Box narrow_box;
  BRepBndLib::Add(std::get<sketchcad::PartBuild>(narrow).body.shape,
                  narrow_box);
  Bnd_Box wide_box;
  BRepBndLib::Add(std::get<sketchcad::PartBuild>(wide).body.shape, wide_box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  narrow_box.Get(x0, y0, z0, x1, y1, z1);
  const double narrow_x = x1 - x0;
  const double narrow_y = y1 - y0;
  wide_box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_GT(x1 - x0, narrow_x + 1.0);
  EXPECT_GT(y1 - y0, narrow_y + 1.0);
}

TEST(HouseObjectBuilder, RoofDoesNotIntersectGableOrColumns) {
  std::ifstream file(kRoot + "/photo-house-declarative.sketchcad",
                     std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto decoded = sketchcad::decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded));
  const auto& project = std::get<sketchcad::ProjectData>(decoded);
  ASSERT_TRUE(project.house.has_value());
  const auto& objects = project.house->levels.front().objects;
  const auto build = [&objects](const char* type) {
    const auto it = std::find_if(
        objects.begin(), objects.end(), [type](const auto& object) {
          return object.type_id == type;
        });
    if (it == objects.end()) return sketchcad::HouseObjectBuildResult{};
    const auto* known = sketchcad::find_house_object_type(type);
    if (!known) return sketchcad::HouseObjectBuildResult{};
    return sketchcad::build_house_object_shape(*known, kRoot, *it, 0.0);
  };
  const auto roof = build("roof_gable_carport");
  const auto gable = build("gable_panel");
  const auto column = build("column");
  ASSERT_TRUE(roof.ok && gable.ok && column.ok);
  const auto overlap = [](const TopoDS_Shape& a, const TopoDS_Shape& b) {
    BRepAlgoAPI_Common common(a, b);
    if (!common.IsDone()) return -1.0;
    GProp_GProps properties;
    BRepGProp::VolumeProperties(common.Shape(), properties);
    return properties.Mass();
  };
  EXPECT_NEAR(overlap(roof.shape, gable.shape), 0.0, 1.0);
  EXPECT_NEAR(overlap(roof.shape, column.shape), 0.0, 1.0);
}

TEST(HouseObjectBuilder, ScriptObjectUsesPerPlanScript) {
  const auto* type = sketchcad::find_house_object_type("script_object");
  ASSERT_NE(type, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "script_object";
  object.wall = -1;
  object.x = 3000.0;
  object.y = 4000.0;
  object.width = 1000.0;
  object.depth = 1000.0;
  object.height = 1000.0;
  object.sill = 0.0;
  object.script = "cube([1000,1000,1000]);";
  const auto result =
      sketchcad::build_house_object_shape(*type, kRoot, object, 0.0);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, 2500.0, 1.0);
  EXPECT_NEAR(x1, 3500.0, 1.0);
  EXPECT_NEAR(y0, 3500.0, 1.0);
  EXPECT_NEAR(y1, 4500.0, 1.0);
  EXPECT_NEAR(z0, 0.0, 1.0);
  EXPECT_NEAR(z1, 1000.0, 1.0);
}

TEST(HouseObjectBuilder, MultiSolidScriptObjectBecomesCompound) {
  const auto* type = sketchcad::find_house_object_type("script_object");
  ASSERT_NE(type, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "script_object";
  object.wall = -1;
  object.x = 3000.0;
  object.y = 4000.0;
  object.width = 2000.0;
  object.depth = 1000.0;
  object.height = 1000.0;
  object.sill = 0.0;
  object.script =
      "cube([1000,1000,1000]);"
      " translate([1000,0,0]) cube([1000,1000,1000]);";
  const auto result =
      sketchcad::build_house_object_shape(*type, kRoot, object, 0.0);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, 2000.0, 1.0);
  EXPECT_NEAR(x1, 4000.0, 1.0);
  EXPECT_NEAR(y0, 3500.0, 1.0);
  EXPECT_NEAR(y1, 4500.0, 1.0);
  EXPECT_NEAR(z0, 0.0, 1.0);
  EXPECT_NEAR(z1, 1000.0, 1.0);
}

TEST(HouseObjectBuilder, SegmentGableInfillBuilds) {
  const auto* type = sketchcad::find_house_object_type("gable_segment_infill");
  ASSERT_NE(type, nullptr);
  const auto result = sketchcad::build_house_object_shape(*type, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_FALSE(result.shape.IsNull());
}

TEST(HouseObjectBuilder, RoofSegmentGableWallsBuildGeometry) {
  for (const char* id : {"gable_segment_wall_x", "gable_segment_wall_y"}) {
    const auto* type = sketchcad::find_house_object_type(id);
    ASSERT_NE(type, nullptr) << id;
    const auto result = sketchcad::build_house_object_shape(*type, kRoot);
    ASSERT_TRUE(result.ok) << id << ": " << result.error;
    EXPECT_FALSE(result.shape.IsNull()) << id;
  }
}

TEST(HouseObjectBuilder, InfillFlushIsOptIn) {
  const std::pair<const char*, double> cases[] = {
      {"gable_infill", 0.0}, {"shed_infill", 0.0},
      {"gable_infill_flush", -75.0}, {"shed_infill_flush", -75.0}};
  for (const auto& item : cases) {
    const char* id = item.first;
    const auto* type = sketchcad::find_house_object_type(id);
    ASSERT_NE(type, nullptr) << id;
    sketchcad::PlanWall wall;
    wall.start = sketchcad::Position{0.0, 0.0};
    wall.end = sketchcad::Position{6000.0, 0.0};
    wall.thickness = 250.0;
    wall.top_z = 3000.0;
    sketchcad::HousePlanObject object;
    object.type_id = id;
    object.wall = 0;
    object.width = 6000.0;
    object.height = 4000.0;
    object.sill = 3000.0;
    const auto result =
        sketchcad::build_house_object_shape(*type, kRoot, object, wall, 0.0);
    ASSERT_TRUE(result.ok) << id << ": " << result.error;
    Bnd_Box box;
    BRepBndLib::Add(result.shape, box);
    double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
    box.Get(x0, y0, z0, x1, y1, z1);
    EXPECT_NEAR(y0, item.second - 50.0, 1.0) << id;
    EXPECT_NEAR(y1, item.second + 50.0, 1.0) << id;
  }
}

TEST(HouseObjectBuilder, ScriptWallObjectUsesPerPlanScript) {
  const auto* type = sketchcad::find_house_object_type("script_wall_object");
  ASSERT_NE(type, nullptr);
  sketchcad::PlanWall wall;
  wall.start = sketchcad::Position{0.0, 0.0};
  wall.end = sketchcad::Position{6000.0, 0.0};
  wall.thickness = 250.0;
  wall.top_z = 3000.0;
  sketchcad::HousePlanObject object;
  object.type_id = "script_wall_object";
  object.wall = 0;
  object.offset = 1000.0;
  object.width = 1000.0;
  object.height = 1000.0;
  object.sill = 500.0;
  object.script = "cube([1000,1000,100]);";
  const auto result =
      sketchcad::build_house_object_shape(*type, kRoot, object, wall, 0.0);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, 1000.0, 1.0);
  EXPECT_NEAR(x1, 2000.0, 1.0);
  EXPECT_NEAR(y0, -50.0, 1.0);
  EXPECT_NEAR(y1, 50.0, 1.0);
  EXPECT_NEAR(z0, 500.0, 1.0);
  EXPECT_NEAR(z1, 1500.0, 1.0);
}

TEST(HouseObjectBuilder, MissingSourceIsAnError) {
  sketchcad::HouseObjectType type = *sketchcad::find_house_object_type("window");
  type.source = "house-objects/does-not-exist.sketchcad";
  const auto result = sketchcad::build_house_object_shape(type, kRoot);
  EXPECT_FALSE(result.ok);
  EXPECT_FALSE(result.error.empty());
}

TEST(HouseObjectBuilder, FileWithoutGeometryIsAnError) {
  sketchcad::HouseObjectType type = *sketchcad::find_house_object_type("window");
  type.source = "photo-house-reference.sketchcad";
  const auto result = sketchcad::build_house_object_shape(type, kRoot);
  EXPECT_FALSE(result.ok);
  EXPECT_FALSE(result.error.empty());
}

TEST(HouseObjectBuilder, PlacesWindowOnWallByOffsetSillAndSize) {
  const auto* window = sketchcad::find_house_object_type("window");
  ASSERT_NE(window, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "window";
  object.wall = 0;
  object.offset = 1000.0;
  object.width = 1400.0;
  object.height = 1200.0;
  object.sill = 900.0;
  sketchcad::PlanWall wall;
  wall.start = {0.0, 0.0};
  wall.end = {4000.0, 0.0};
  wall.thickness = 250.0;
  const auto result =
      sketchcad::build_house_object_shape(*window, kRoot, object, wall, 100.0);
  ASSERT_TRUE(result.ok) << result.error;
  ASSERT_FALSE(result.shape.IsNull());
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, 1000.0, 1.0);
  EXPECT_NEAR(x1, 2400.0, 1.0);
  EXPECT_NEAR(y0, -50.0, 1.0);
  EXPECT_NEAR(y1, 50.0, 1.0);
  EXPECT_NEAR(z0, 1000.0, 1.0);
  EXPECT_NEAR(z1, 2200.0, 1.0);
}

TEST(HouseObjectBuilder, PlacesWindowOnWallAlongY) {
  const auto* window = sketchcad::find_house_object_type("window");
  ASSERT_NE(window, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "window";
  object.wall = 0;
  object.offset = 500.0;
  object.width = 1400.0;
  object.height = 1200.0;
  object.sill = 900.0;
  sketchcad::PlanWall wall;
  wall.start = {0.0, 0.0};
  wall.end = {0.0, 4000.0};
  wall.thickness = 250.0;
  const auto result =
      sketchcad::build_house_object_shape(*window, kRoot, object, wall, 0.0);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, -50.0, 1.0);
  EXPECT_NEAR(x1, 50.0, 1.0);
  EXPECT_NEAR(y0, 500.0, 1.0);
  EXPECT_NEAR(y1, 1900.0, 1.0);
  EXPECT_NEAR(z0, 900.0, 1.0);
  EXPECT_NEAR(z1, 2100.0, 1.0);
}

TEST(HouseObjectBuilder, PlacesColumnAtFloorPosition) {
  const auto* column = sketchcad::find_house_object_type("column");
  ASSERT_NE(column, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "column";
  object.wall = -1;
  object.x = 1000.0;
  object.y = 2000.0;
  object.width = 250.0;
  object.depth = 250.0;
  object.height = 3000.0;
  object.sill = 0.0;
  const auto result =
      sketchcad::build_house_object_shape(*column, kRoot, object, 0.0);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, 875.0, 1.0);
  EXPECT_NEAR(x1, 1125.0, 1.0);
  EXPECT_NEAR(y0, 1875.0, 1.0);
  EXPECT_NEAR(y1, 2125.0, 1.0);
  EXPECT_NEAR(z0, 0.0, 1.0);
  EXPECT_NEAR(z1, 3000.0, 1.0);
}

TEST(HouseObjectBuilder, PlacesPorchPlatformBelowFloorLevel) {
  const auto* porch = sketchcad::find_house_object_type("porch");
  ASSERT_NE(porch, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "porch";
  object.wall = -1;
  object.x = 2250.0;
  object.y = 1250.0;
  object.width = 4500.0;
  object.depth = 2500.0;
  object.height = 300.0;
  object.sill = -300.0;
  const auto result =
      sketchcad::build_house_object_shape(*porch, kRoot, object, 0.0);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, 0.0, 1.0);
  EXPECT_NEAR(x1, 4500.0, 1.0);
  EXPECT_NEAR(y0, 0.0, 1.0);
  EXPECT_NEAR(y1, 2500.0, 1.0);
  EXPECT_NEAR(z0, -300.0, 1.0);
  EXPECT_NEAR(z1, 0.0, 1.0);
}

TEST(HouseObjectBuilder, WindowFileIsAnOpenFrame) {
  const auto* window = sketchcad::find_house_object_type("window");
  ASSERT_NE(window, nullptr);
  const auto result = sketchcad::build_house_object_shape(*window, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  GProp_GProps props;
  BRepGProp::VolumeProperties(result.shape, props);
  const double volume = std::abs(props.Mass());
  EXPECT_GT(volume, 1.0);
  EXPECT_LT(volume, 0.5 * 1400.0 * 1200.0 * 100.0);
}

TEST(HouseObjectBuilder, WindowOverrideChangesPlanObjectGeometry) {
  const auto* window = sketchcad::find_house_object_type("window");
  ASSERT_NE(window, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "window";
  object.wall = 0;
  object.offset = 1000.0;
  object.width = 1400.0;
  object.height = 1200.0;
  object.sill = 900.0;
  sketchcad::PlanWall wall;
  wall.start = {0.0, 0.0};
  wall.end = {4000.0, 0.0};
  wall.thickness = 250.0;
  const auto base =
      sketchcad::build_house_object_shape(*window, kRoot, object, wall, 100.0);
  ASSERT_TRUE(base.ok) << base.error;
  object.parameter_overrides = {{"columns", "3"}};
  const auto overridden =
      sketchcad::build_house_object_shape(*window, kRoot, object, wall, 100.0);
  ASSERT_TRUE(overridden.ok) << overridden.error;
  GProp_GProps base_props;
  GProp_GProps overridden_props;
  BRepGProp::VolumeProperties(base.shape, base_props);
  BRepGProp::VolumeProperties(overridden.shape, overridden_props);
  EXPECT_GT(std::abs(overridden_props.Mass()),
            std::abs(base_props.Mass()) * 1.04);
  object.parameter_overrides = {{"half_width", "700"}};
  const auto derived =
      sketchcad::build_house_object_shape(*window, kRoot, object, wall, 100.0);
  EXPECT_FALSE(derived.ok);
}

TEST(HouseObjectBuilder, WindowFileIsParametricAndRecomputesMuntins) {
  std::ifstream file(kRoot + "/house-objects/window.sketchcad",
                     std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto decoded = sketchcad::decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded));
  const auto& data = std::get<sketchcad::ProjectData>(decoded);
  ASSERT_TRUE(data.part.has_value());
  sketchcad::PartDefinition part = *data.part;
  const auto has_spec = [&part](const char* name, bool favorite) {
    for (const auto& spec : part.parameter_specs)
      if (spec.name == name) return spec.favorite == favorite;
    return false;
  };
  EXPECT_TRUE(has_spec("width", true));
  EXPECT_TRUE(has_spec("columns", true));
  EXPECT_TRUE(has_spec("depth", false));
  EXPECT_FALSE(part.parameter_bindings.empty());
  const auto default_build = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(default_build));
  const double default_volume =
      std::get<sketchcad::PartBuild>(default_build).body.volume;
  for (auto& parameter : part.parameters)
    if (parameter.name == "columns") parameter.expression = "3";
  const auto wider_build = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(wider_build));
  EXPECT_GT(std::get<sketchcad::PartBuild>(wider_build).body.volume,
            default_volume * 1.04);
}

TEST(HouseObjectBuilder, GableRoofScriptParametersDriveGeometry) {
  std::ifstream file(kRoot + "/house-objects/roof_gable.sketchcad",
                     std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto decoded = sketchcad::decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded));
  const auto& data = std::get<sketchcad::ProjectData>(decoded);
  ASSERT_TRUE(data.part.has_value());
  sketchcad::PartDefinition part = *data.part;
  bool has_height = false;
  for (const auto& spec : part.parameter_specs)
    if (spec.name == "height") has_height = true;
  EXPECT_TRUE(has_height);
  const auto tall = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(tall));
  for (auto& parameter : part.parameters)
    if (parameter.name == "height") parameter.expression = "1200";
  const auto low = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(low));
  EXPECT_LT(std::get<sketchcad::PartBuild>(low).body.volume,
            std::get<sketchcad::PartBuild>(tall).body.volume);
}

TEST(HouseObjectBuilder, ColumnScriptParametersDriveGeometry) {
  std::ifstream file(kRoot + "/house-objects/column.sketchcad",
                     std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto decoded = sketchcad::decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded));
  const auto& data = std::get<sketchcad::ProjectData>(decoded);
  ASSERT_TRUE(data.part.has_value());
  sketchcad::PartDefinition part = *data.part;
  const auto wide = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(wide));
  for (auto& parameter : part.parameters)
    if (parameter.name == "height") parameter.expression = "1500";
  const auto short_part = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(short_part));
  EXPECT_NEAR(std::get<sketchcad::PartBuild>(short_part).body.volume,
              std::get<sketchcad::PartBuild>(wide).body.volume * 0.5, 1e-4);
}

TEST(HouseObjectBuilder, GlazingLayersRecomputeThickness) {
  std::ifstream file(kRoot + "/house-objects/glazing.sketchcad",
                     std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto decoded = sketchcad::decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded));
  const auto& data = std::get<sketchcad::ProjectData>(decoded);
  ASSERT_TRUE(data.part.has_value());
  sketchcad::PartDefinition part = *data.part;
  bool has_layers = false;
  for (const auto& spec : part.parameter_specs)
    if (spec.name == "glazing_layers" && spec.favorite) has_layers = true;
  EXPECT_TRUE(has_layers);
  const auto two = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(two));
  const double two_volume = std::get<sketchcad::PartBuild>(two).body.volume;
  for (auto& parameter : part.parameters)
    if (parameter.name == "glazing_layers") parameter.expression = "3";
  const auto three = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(three));
  EXPECT_GT(std::get<sketchcad::PartBuild>(three).body.volume, two_volume * 1.5);
}

TEST(HouseObjectBuilder, RailingPostCountRecomputesFromSpacing) {
  std::ifstream file(kRoot + "/house-objects/railing.sketchcad",
                     std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto decoded = sketchcad::decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded));
  const auto& data = std::get<sketchcad::ProjectData>(decoded);
  ASSERT_TRUE(data.part.has_value());
  sketchcad::PartDefinition part = *data.part;
  bool has_count = false;
  for (const auto& spec : part.parameter_specs)
    if (spec.name == "post_count" &&
        spec.role == sketchcad::PartParameterRole::kDerived)
      has_count = true;
  EXPECT_TRUE(has_count);
  const auto wide = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(wide));
  const double wide_volume = std::get<sketchcad::PartBuild>(wide).body.volume;
  for (auto& parameter : part.parameters)
    if (parameter.name == "max_spacing") parameter.expression = "450";
  const auto dense = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(dense));
  EXPECT_GT(std::get<sketchcad::PartBuild>(dense).body.volume,
            wide_volume * 1.1);
}

TEST(HouseObjectBuilder, SidePorchRoofsBuildGeometry) {
  for (const char* id : {"side_roof_shed_right", "side_roof_shed_left"}) {
    const auto* type = sketchcad::find_house_object_type(id);
    ASSERT_NE(type, nullptr) << id;
    const auto result = sketchcad::build_house_object_shape(*type, kRoot);
    ASSERT_TRUE(result.ok) << id << ": " << result.error;
    EXPECT_FALSE(result.shape.IsNull()) << id;
  }
}

TEST(HouseObjectBuilder, DormerWindowAndGlazingBuildGeometry) {
  for (const char* id : {"dormer_window", "dormer_glazing"}) {
    const auto* type = sketchcad::find_house_object_type(id);
    ASSERT_NE(type, nullptr) << id;
    const auto result = sketchcad::build_house_object_shape(*type, kRoot);
    ASSERT_TRUE(result.ok) << id << ": " << result.error;
    EXPECT_FALSE(result.shape.IsNull()) << id;
  }
}

TEST(HouseObjectBuilder, PorchShedRoofAndTrimBuildGeometry) {
  for (const char* id : {"porch_roof_shed", "porch_roof_trim_shed"}) {
    const auto* type = sketchcad::find_house_object_type(id);
    ASSERT_NE(type, nullptr) << id;
    const auto result = sketchcad::build_house_object_shape(*type, kRoot);
    ASSERT_TRUE(result.ok) << id << ": " << result.error;
    EXPECT_FALSE(result.shape.IsNull()) << id;
  }
}

TEST(HouseObjectBuilder, PorchRailingBalusterCountRecomputesFromLength) {
  std::ifstream file(kRoot + "/house-objects/porch_railing.sketchcad",
                     std::ios::binary);
  ASSERT_TRUE(file);
  const std::string bytes((std::istreambuf_iterator<char>(file)),
                          std::istreambuf_iterator<char>());
  const auto decoded = sketchcad::decode_project(bytes);
  ASSERT_TRUE(std::holds_alternative<sketchcad::ProjectData>(decoded));
  const auto& data = std::get<sketchcad::ProjectData>(decoded);
  ASSERT_TRUE(data.part.has_value());
  sketchcad::PartDefinition part = *data.part;
  bool has_count = false;
  for (const auto& spec : part.parameter_specs)
    if (spec.name == "baluster_count" &&
        spec.role == sketchcad::PartParameterRole::kDerived)
      has_count = true;
  EXPECT_TRUE(has_count);
  const auto short_rail = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(short_rail));
  const double short_volume = std::get<sketchcad::PartBuild>(short_rail).body.volume;
  for (auto& parameter : part.parameters)
    if (parameter.name == "length") parameter.expression = "5000";
  const auto long_rail = sketchcad::rebuild_part(part);
  ASSERT_TRUE(std::holds_alternative<sketchcad::PartBuild>(long_rail));
  EXPECT_GT(std::get<sketchcad::PartBuild>(long_rail).body.volume,
            short_volume * 1.5);
}

TEST(HouseObjectBuilder, DoorFileIsAnOpenFrame) {
  const auto* door = sketchcad::find_house_object_type("door");
  ASSERT_NE(door, nullptr);
  const auto result = sketchcad::build_house_object_shape(*door, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  GProp_GProps props;
  BRepGProp::VolumeProperties(result.shape, props);
  const double volume = std::abs(props.Mass());
  EXPECT_GT(volume, 1.0);
  EXPECT_LT(volume, 0.5 * 2400.0 * 2100.0 * 80.0);
}

TEST(HouseObjectBuilder, PlacesChimneyFromFileAboveFloor) {
  const auto* chimney = sketchcad::find_house_object_type("chimney");
  ASSERT_NE(chimney, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "chimney";
  object.wall = -1;
  object.x = 8000.0;
  object.y = 4000.0;
  object.width = 500.0;
  object.depth = 500.0;
  object.height = 3000.0;
  object.sill = 3000.0;
  const auto result =
      sketchcad::build_house_object_shape(*chimney, kRoot, object, 0.0);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, 7750.0, 1.0);
  EXPECT_NEAR(x1, 8250.0, 1.0);
  EXPECT_NEAR(y0, 3750.0, 1.0);
  EXPECT_NEAR(y1, 4250.0, 1.0);
  EXPECT_NEAR(z0, 3000.0, 1.0);
  EXPECT_NEAR(z1, 6000.0, 1.0);
}

TEST(HouseObjectBuilder, PlacesGutterAtEave) {
  const auto* gutter = sketchcad::find_house_object_type("gutter");
  ASSERT_NE(gutter, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "gutter";
  object.wall = -1;
  object.x = 6000.0;
  object.y = -755.0;
  object.width = 13650.0;
  object.depth = 140.0;
  object.height = 100.0;
  object.sill = 3000.0;
  const auto result =
      sketchcad::build_house_object_shape(*gutter, kRoot, object, 0.0);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, -825.0, 1.0);
  EXPECT_NEAR(x1, 12825.0, 1.0);
  EXPECT_NEAR(y0, -825.0, 1.0);
  EXPECT_NEAR(y1, -685.0, 1.0);
  EXPECT_NEAR(z0, 3000.0, 1.0);
  EXPECT_NEAR(z1, 3100.0, 1.0);
}

TEST(HouseObjectBuilder, PlacesDownspoutAtCorner) {
  const auto* downspout = sketchcad::find_house_object_type("downspout");
  ASSERT_NE(downspout, nullptr);
  sketchcad::HousePlanObject object;
  object.type_id = "downspout";
  object.wall = -1;
  object.x = 11800.0;
  object.y = 200.0;
  object.width = 90.0;
  object.depth = 90.0;
  object.height = 3000.0;
  object.sill = 0.0;
  const auto result =
      sketchcad::build_house_object_shape(*downspout, kRoot, object, 0.0);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_LT(x0, 11800.0);
  EXPECT_GT(x1, 11800.0);
  EXPECT_LT(y0, 200.0);
  EXPECT_GT(y1, 200.0);
  EXPECT_NEAR(z0, 0.0, 1.0);
  EXPECT_NEAR(z1, 3000.0, 1.0);
}

TEST(HouseObjectBuilder, WindowFileHasMuntins) {
  const auto* window = sketchcad::find_house_object_type("window");
  ASSERT_NE(window, nullptr);
  const auto result = sketchcad::build_house_object_shape(*window, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  GProp_GProps props;
  BRepGProp::VolumeProperties(result.shape, props);
  const double volume = std::abs(props.Mass());
  EXPECT_GT(volume, 30.0e6);
  EXPECT_LT(volume, 0.5 * 1400.0 * 1200.0 * 100.0);
}

TEST(HouseObjectBuilder, DoorFileHasMuntins) {
  const auto* door = sketchcad::find_house_object_type("door");
  ASSERT_NE(door, nullptr);
  const auto result = sketchcad::build_house_object_shape(*door, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  GProp_GProps props;
  BRepGProp::VolumeProperties(result.shape, props);
  const double volume = std::abs(props.Mass());
  EXPECT_GT(volume, 80.0e6);
}

TEST(HouseObjectBuilder, RoofFileIsHipRoof) {
  const auto* roof = sketchcad::find_house_object_type("roof");
  ASSERT_NE(roof, nullptr);
  const auto result = sketchcad::build_house_object_shape(*roof, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  Bnd_Box box;
  BRepBndLib::Add(result.shape, box);
  double x0 = 0, y0 = 0, z0 = 0, x1 = 0, y1 = 0, z1 = 0;
  box.Get(x0, y0, z0, x1, y1, z1);
  EXPECT_NEAR(x0, 0.0, 1.0);
  EXPECT_NEAR(x1, 13650.0, 1.0);
  EXPECT_NEAR(y0, 0.0, 1.0);
  EXPECT_NEAR(y1, 9650.0, 1.0);
  EXPECT_NEAR(z0, 0.0, 1.0);
  EXPECT_NEAR(z1, 2800.0, 1.0);
  GProp_GProps props;
  BRepGProp::VolumeProperties(result.shape, props);
  const double volume = std::abs(props.Mass());
  EXPECT_GT(volume, 0.2 * 13650.0 * 9650.0 * 2800.0);
  EXPECT_LT(volume, 0.5 * 13650.0 * 9650.0 * 2800.0);
}

TEST(HouseObjectBuilder, ArchedWindowBuildsGeometry) {
  const auto* type = sketchcad::find_house_object_type("window_arch");
  ASSERT_NE(type, nullptr);
  const auto result = sketchcad::build_house_object_shape(*type, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_FALSE(result.shape.IsNull());
}

TEST(HouseObjectBuilder, LeanToRidgeXBuildsGeometry) {
  const auto* type = sketchcad::find_house_object_type("roof_lean_to_x");
  ASSERT_NE(type, nullptr);
  const auto result = sketchcad::build_house_object_shape(*type, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_FALSE(result.shape.IsNull());
}

TEST(HouseObjectBuilder, ShedInfillBuildsGeometry) {
  const auto* type = sketchcad::find_house_object_type("shed_infill");
  ASSERT_NE(type, nullptr);
  const auto result = sketchcad::build_house_object_shape(*type, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_FALSE(result.shape.IsNull());
}

TEST(HouseObjectBuilder, SidePorchRailingBuildsGeometry) {
  const auto* type = sketchcad::find_house_object_type("porch_railing_x");
  ASSERT_NE(type, nullptr);
  const auto result = sketchcad::build_house_object_shape(*type, kRoot);
  ASSERT_TRUE(result.ok) << result.error;
  EXPECT_FALSE(result.shape.IsNull());
}
