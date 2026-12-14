#include "sketchcad/sketch_pattern.h"

#include <gtest/gtest.h>

namespace sketchcad {
namespace {

TEST(SketchPattern, LinearGridDuplicatesEveryEntity) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 10, 5));
  const auto before = sketch.snapshot().entities.size();
  const auto created = pattern_linear(sketch, {2, 2, 20.0, 10.0});
  ASSERT_TRUE(created);
  EXPECT_EQ(sketch.snapshot().entities.size(), before * 4);
  EXPECT_EQ(created->size(), before * 3);
}

TEST(SketchPattern, TranslatesPointsAndDependentGeometry) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({0, 0}, 10, 5));
  ASSERT_TRUE(pattern_linear(sketch, {2, 1, 20.0, 0.0}));
  bool has_translated = false;
  for (const auto& [id, entity] : sketch.entities()) {
    (void)id;
    if (const auto* point = std::get_if<SketchPoint>(&entity))
      has_translated = has_translated || std::abs(point->position.x - 20.0) < 1e-9;
  }
  EXPECT_TRUE(has_translated);
}

TEST(SketchPattern, RejectsInvalidCountsWithoutChangingTheSketch) {
  Sketch sketch;
  const auto center = sketch.create_point({0, 0});
  ASSERT_TRUE(center);
  ASSERT_TRUE(sketch.create_circle(*center, 4));
  const auto before = sketch;
  EXPECT_FALSE(pattern_linear(sketch, {0, 1, 10.0, 0.0}));
  EXPECT_FALSE(pattern_linear(sketch, {1, 1, 0.0, 0.0}));
  EXPECT_TRUE(sketch == before);
}


TEST(SketchPattern, MirrorAddsGeometryAcrossYAxis) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({5, 0}, 10, 5));
  const auto before = sketch.entities().size();
  const auto created = mirror_sketch(sketch, MirrorAxis::kY);
  ASSERT_TRUE(created);
  EXPECT_EQ(sketch.entities().size(), before * 2);
  bool has_negative = false;
  for (const auto& [id, entity] : sketch.entities()) {
    (void)id;
    if (const auto* point = std::get_if<SketchPoint>(&entity))
      has_negative = has_negative || point->position.x < -4.0;
  }
  EXPECT_TRUE(has_negative);
}

TEST(SketchPattern, CircularPatternRotatesSelectedComponent) {
  Sketch sketch;
  ASSERT_TRUE(sketch.create_rectangle({-2, 8}, 4, 2));
  EntityId seed = 0;
  for (const auto& [id, entity] : sketch.entities())
    if (std::holds_alternative<SketchLine>(entity)) {
      seed = id;
      break;
    }
  ASSERT_TRUE(seed);
  const auto before = sketch.entities().size();
  const auto created = pattern_circular(sketch, std::span<const EntityId>(&seed, 1),
                                        4, {0, 0}, 90.0);
  ASSERT_TRUE(created);
  EXPECT_EQ(sketch.entities().size(), before * 4);
}
}  // namespace
}  // namespace sketchcad
