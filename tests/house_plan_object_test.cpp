#include <gtest/gtest.h>

#include <limits>
#include <string>

#include "sketchcad/house_object_library.h"

TEST(HousePlanObject, WindowOnWallUsesKnownLibraryType) {
  sketchcad::HousePlanObject window;
  window.type_id = "window";
  window.wall = 2;
  window.offset = 1200.0;
  window.width = 1400.0;
  window.height = 1200.0;
  window.sill = 900.0;
  window.label = "Окно спальни";
  EXPECT_TRUE(sketchcad::valid_house_plan_object(window));

  sketchcad::HousePlanObject column;
  column.type_id = "column";
  column.wall = -1;
  column.offset = 0.0;
  column.width = 250.0;
  column.depth = 250.0;
  column.x = 1000.0;
  column.y = 2000.0;
  column.height = 3000.0;
  column.sill = 0.0;
  EXPECT_TRUE(sketchcad::valid_house_plan_object(column));
}

TEST(HousePlanObject, UnknownTypeOrMissingTypeIsRejected) {
  sketchcad::HousePlanObject object;
  object.wall = 0;
  object.offset = 0.0;
  object.width = 1000.0;
  object.height = 1000.0;
  EXPECT_FALSE(sketchcad::valid_house_plan_object(object));
  object.type_id = "no-such-object";
  EXPECT_FALSE(sketchcad::valid_house_plan_object(object));
}

TEST(HousePlanObject, InvalidWallAndNumbersAreRejected) {
  sketchcad::HousePlanObject window;
  window.type_id = "window";
  window.wall = -2;
  window.offset = 0.0;
  window.width = 1400.0;
  window.height = 1200.0;
  window.sill = 900.0;
  EXPECT_FALSE(sketchcad::valid_house_plan_object(window));

  window.wall = -1;
  EXPECT_FALSE(sketchcad::valid_house_plan_object(window));

  window.wall = 0;
  window.offset = -1.0;
  EXPECT_FALSE(sketchcad::valid_house_plan_object(window));

  window.offset = 0.0;
  window.width = 0.0;
  EXPECT_FALSE(sketchcad::valid_house_plan_object(window));

  window.width = 1400.0;
  window.height = -1.0;
  EXPECT_FALSE(sketchcad::valid_house_plan_object(window));

  window.height = 1200.0;
  window.sill = -1.0;
  EXPECT_FALSE(sketchcad::valid_house_plan_object(window));

  window.sill = 900.0;
  window.width = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(sketchcad::valid_house_plan_object(window));
}
