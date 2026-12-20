#include <gtest/gtest.h>

#include <string>

#include "house/house_object_builder.h"
#include "sketchcad/house_object_library.h"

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
