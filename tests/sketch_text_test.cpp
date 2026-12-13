#include "sketchcad/sketch_text.h"

#include <gtest/gtest.h>

namespace sketchcad {
namespace {

TEST(SketchText, BuildsFilledBlockLetters) {
  const auto sketch = make_text_sketch("PASTA", 14);
  ASSERT_TRUE(sketch);
  EXPECT_GT(sketch->entities().size(), std::size_t(50));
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
