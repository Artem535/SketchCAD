#include "sketchcad/sketch_text.h"

#include "sketchcad/sketch_profile.h"

#include <gtest/gtest.h>

namespace sketchcad {
namespace {

TEST(SketchText, BuildsFilledBlockLetters) {
  const auto sketch = make_text_sketch("PASTA", 14);
  ASSERT_TRUE(sketch);
  EXPECT_GT(sketch->entities().size(), std::size_t(50));
}

TEST(SketchText, MergesGlyphCellsIntoOneSolidContour) {
  const auto sketch = make_text_sketch("I", 7);
  ASSERT_TRUE(sketch);
  const auto profiles = analyze_profiles(*sketch);
  ASSERT_TRUE(profiles.ready_for_extrude());
  EXPECT_EQ(profiles.faces.size(), std::size_t(1));
  EXPECT_TRUE(profiles.open_endpoints.empty());
}

TEST(SketchText, KeepsGlyphsAsSeparateSolidContours) {
  const auto sketch = make_text_sketch("AIR", 7);
  ASSERT_TRUE(sketch);
  const auto profiles = analyze_profiles(*sketch);
  ASSERT_TRUE(profiles.ready_for_extrude());
  EXPECT_EQ(profiles.faces.size(), std::size_t(3));
  EXPECT_TRUE(profiles.open_endpoints.empty());
}

TEST(SketchText, EveryBlockGlyphIsOneSolidProfile) {
  for (char letter = 'A'; letter <= 'Z'; ++letter) {
    const auto sketch =
        make_text_sketch(std::string(1, letter), 7);
    ASSERT_TRUE(sketch) << letter;
    const auto profiles = analyze_profiles(*sketch);
    EXPECT_TRUE(profiles.ready_for_extrude()) << letter;
    EXPECT_EQ(profiles.faces.size(), std::size_t(1)) << letter;
  }
  const auto dash = make_text_sketch("-", 7);
  ASSERT_TRUE(dash);
  EXPECT_EQ(analyze_profiles(*dash).faces.size(), std::size_t(1));
}

TEST(SketchText, KeepsCountersAsHoles) {
  const auto sketch = make_text_sketch("B", 7);
  ASSERT_TRUE(sketch);
  const auto profiles = analyze_profiles(*sketch);
  ASSERT_TRUE(profiles.ready_for_extrude());
  ASSERT_EQ(profiles.faces.size(), std::size_t(1));
  EXPECT_EQ(profiles.faces[0].holes.size(), std::size_t(2));
}

TEST(SketchText, RejectsEmptyAndInvalidHeight) {
  EXPECT_FALSE(make_text_sketch("", 10));
  EXPECT_FALSE(make_text_sketch("A", 0));
}

TEST(SketchText, CentersTextAroundOrigin) {
  const auto sketch = make_text_sketch("I", 7);
  ASSERT_TRUE(sketch);
  double min_x = 1e9, max_x = -1e9;
  for (const auto& [id, entity] : sketch->entities()) {
    (void)id;
    if (const auto* point = std::get_if<SketchPoint>(&entity)) {
      min_x = std::min(min_x, point->position.x);
      max_x = std::max(max_x, point->position.x);
    }
  }
  EXPECT_NEAR(min_x + max_x, 0.0, 1e-9);
}

}  // namespace
}  // namespace sketchcad
