#include "sketchcad/ai_provider.h"
#include "sketchcad/image_trace.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/sketch_profile.h"

#include <gtest/gtest.h>

#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>

namespace sketchcad {
namespace {

double area(const std::vector<Position>& loop) {
  double sum = 0;
  for (std::size_t i = 0; i < loop.size(); ++i) {
    const Position& a = loop[i];
    const Position& b = loop[(i + 1) % loop.size()];
    sum += a.x * b.y - b.x * a.y;
  }
  return std::abs(0.5 * sum);
}

std::vector<std::uint8_t> rectangle_with_hole(int width, int height) {
  std::vector<std::uint8_t> mask(static_cast<std::size_t>(width) * height, 0);
  for (int y = 5; y < 20; ++y)
    for (int x = 5; x < 25; ++x) mask[y * width + x] = 1;
  for (int y = 10; y < 15; ++y)
    for (int x = 12; x < 18; ++x) mask[y * width + x] = 0;
  // A tiny unrelated blob must not win over the main object.
  mask[2 * width + 2] = 1;
  return mask;
}

TEST(ImageTrace, OtsuSeparatesLightObjectOnDarkBackground) {
  constexpr int kWidth = 20, kHeight = 10;
  std::vector<std::uint8_t> gray(kWidth * kHeight, 20);
  for (int y = 0; y < kHeight; ++y)
    for (int x = kWidth / 2; x < kWidth; ++x) gray[y * kWidth + x] = 210;
  const auto mask = otsu_foreground_mask(gray, kWidth, kHeight);
  ASSERT_EQ(mask.size(), gray.size());
  EXPECT_EQ(mask[0], 0u);
  EXPECT_EQ(mask[kWidth - 1], 1u);
}

std::vector<std::uint8_t> multi_region_mask() {
  constexpr int kWidth = 60, kHeight = 40;
  std::vector<std::uint8_t> mask(kWidth * kHeight, 0);
  for (int y = 5; y < 25; ++y)
    for (int x = 5; x < 25; ++x) mask[y * kWidth + x] = 1;
  for (int y = 10; y < 16; ++y)
    for (int x = 12; x < 18; ++x) mask[y * kWidth + x] = 0;
  for (int y = 5; y < 21; ++y)
    for (int x = 32; x < 52; ++x) mask[y * kWidth + x] = 1;
  // A large object touching the image border and a tiny noise blob.
  for (int y = 0; y < kHeight; ++y)
    for (int x = 0; x < 4; ++x) mask[y * kWidth + x] = 1;
  for (int y = 35; y < 37; ++y)
    for (int x = 55; x < 57; ++x) mask[y * kWidth + x] = 1;
  return mask;
}

TEST(ImageTrace, TracesAllRegionsLargestFirstAndKeepsHoles) {
  constexpr int kWidth = 60, kHeight = 40;
  const auto mask = multi_region_mask();
  const auto regions =
      trace_mask_regions(mask, kWidth, kHeight, 1.0, 20.0, 20.0, false);
  ASSERT_EQ(regions.size(), std::size_t(3));
  EXPECT_GT(area(regions[0].outer), area(regions[1].outer));
  EXPECT_GT(area(regions[1].outer), area(regions[2].outer));
  EXPECT_EQ(regions[0].holes.size(), std::size_t(1));
  EXPECT_NEAR(area(regions[0].holes.front()), 6.0 * 6.0, 2.0);
  EXPECT_TRUE(regions[1].holes.empty());
}

TEST(ImageTrace, FiltersBorderAndTinyComponents) {
  constexpr int kWidth = 60, kHeight = 40;
  const auto mask = multi_region_mask();
  const auto without_border = trace_mask_regions(
      mask, kWidth, kHeight, 1.0, 20.0, 20.0, true);
  ASSERT_EQ(without_border.size(), std::size_t(2));
  EXPECT_NEAR(area(without_border[0].outer), 20.0 * 20.0, 4.0);
  EXPECT_NEAR(area(without_border[1].outer), 20.0 * 16.0, 3.0);
  const auto large_only = trace_mask_regions(
      mask, kWidth, kHeight, 1.0, 330.0, 20.0, false);
  ASSERT_EQ(large_only.size(), std::size_t(1));
  const auto coarse_holes = trace_mask_regions(
      mask, kWidth, kHeight, 1.0, 20.0, 40.0, false);
  ASSERT_EQ(coarse_holes.size(), std::size_t(3));
  EXPECT_TRUE(coarse_holes[0].holes.empty());
}

TEST(ImageTrace, TracesOuterContourAndHole) {
  constexpr int kWidth = 40, kHeight = 30;
  const auto mask = rectangle_with_hole(kWidth, kHeight);
  const auto contours = trace_foreground_mask(mask, kWidth, kHeight, 1.0, 20.0);
  ASSERT_GE(contours.outer.size(), 4u);
  EXPECT_LE(contours.outer.size(), 8u);
  EXPECT_NEAR(area(contours.outer), 20.0 * 15.0, 2.0);
  ASSERT_EQ(contours.holes.size(), 1u);
  EXPECT_NEAR(area(contours.holes.front()), 6.0 * 5.0, 2.0);
}

TEST(ImageTrace, AcceptsDarkObjectOnLightBackground) {
  constexpr int kWidth = 20, kHeight = 10;
  std::vector<std::uint8_t> gray(kWidth * kHeight, 220);
  for (int y = 3; y < 7; ++y)
    for (int x = 4; x < 16; ++x) gray[y * kWidth + x] = 10;
  const auto mask = otsu_foreground_mask(gray, kWidth, kHeight);
  EXPECT_EQ(mask[0], 0u);
  EXPECT_EQ(mask[5 * kWidth + 10], 1u);
}

TEST(ImageTrace, RejectsInvalidMask) {
  const std::vector<std::uint8_t> empty;
  EXPECT_TRUE(trace_foreground_mask(empty, 0, 0).outer.empty());
  std::vector<std::uint8_t> mask(10, 0);
  EXPECT_TRUE(trace_foreground_mask(mask, 3, 4).outer.empty());
  EXPECT_TRUE(trace_mask_regions(empty, 0, 0).empty());
  EXPECT_TRUE(trace_mask_regions(mask, 3, 4).empty());
}

TEST(ImageTrace, TraceToolBuildsOneProfileWithHoles) {
  ModelSession session;
  session.set_trace_provider([](double width) {
    TraceContours contours;
    contours.outer = {{-width / 2, -10}, {width / 2, -10},
                      {width / 2, 10},  {-width / 2, 10}};
    contours.holes = {{{-2, -2}, {2, -2}, {2, 2}, {-2, 2}}};
    return std::optional<TraceContours>(contours);
  });
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(TraceImageTool{"S1", 40}).ok);
  const auto& sketch =
      std::get<PartSketch>(session.definition().features.front().operation)
          .sketch;
  EXPECT_EQ(sketch.entities().size(), 10u);
  const auto profile = analyze_profiles(sketch);
  ASSERT_TRUE(profile.ready_for_extrude());
  ASSERT_EQ(profile.faces.size(), 1u);
  EXPECT_EQ(profile.faces[0].holes.size(), 1u);
  EXPECT_GT(profile.faces[0].area, 0.0);
  EXPECT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 4}).ok);
}

TEST(ImageTrace, TraceToolRejectsMissingProviderAndWidth) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  EXPECT_FALSE(session.apply(TraceImageTool{"S1", 40}).ok);
  session.set_trace_provider([](double) {
    return std::optional<TraceContours>(TraceContours{});
  });
  EXPECT_FALSE(session.apply(TraceImageTool{"S1", 0}).ok);
}

TEST(ImageTrace, ParserAndSchemaKnowSketchTrace) {
  const auto parsed =
      parse_tool_call("sketch_trace", R"({"sketch":"S1","width":42})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* tool = std::get_if<TraceImageTool>(&*parsed.tool);
  ASSERT_TRUE(tool);
  EXPECT_EQ(tool->sketch, "S1");
  EXPECT_DOUBLE_EQ(tool->width, 42.0);
  const auto default_width =
      parse_tool_call("sketch_trace", R"({"sketch":"S1"})");
  ASSERT_TRUE(default_width.ok) << default_width.error;
  EXPECT_DOUBLE_EQ(std::get<TraceImageTool>(*default_width.tool).width, 45.0);
  EXPECT_FALSE(parse_tool_call("sketch_trace", R"({"sketch":"S1","width":0})").ok);
  bool found = false;
  for (const auto& definition : tool_definitions())
    found = found || definition.name == "sketch_trace";
  EXPECT_TRUE(found);
}


class TraceScriptedProvider final : public AiProvider {
 public:
  ProviderResponse complete(const ProviderRequest&) override {
    ProviderResponse response;
    if (step_++ == 0) {
      response.calls = {
          {"sketch_create", R"({"name":"S1","plane":"xy"})"},
          {"sketch_trace", R"({"sketch":"S1","width":40})"},
          {"feature_extrude", R"({"sketch":"S1","height":4,"name":"B1"})"}};
      return response;
    }
    response.done = true;
    response.text = "traced";
    return response;
  }

 private:
  int step_ = 0;
};

TEST(ImageTrace, AgentCallsSketchTraceAndExtrudes) {
  ModelSession session;
  session.set_trace_provider([](double width) {
    TraceContours contours;
    contours.outer = {{-width / 2, -15}, {width / 2, -15},
                      {width / 2, 15},  {-width / 2, 15}};
    contours.holes = {{{-3, -3}, {3, -3}, {3, 3}, {-3, 3}}};
    return std::optional<TraceContours>(contours);
  });
  TraceScriptedProvider provider;
  AiModelAgent agent(provider, session);
  const auto result = agent.run("build the keychain from the image", 8);
  EXPECT_TRUE(result.ok);
  EXPECT_TRUE(result.done);
  EXPECT_EQ(session.definition().features.size(), 2u);
  const auto& sketch =
      std::get<PartSketch>(session.definition().features.front().operation)
          .sketch;
  EXPECT_TRUE(analyze_profiles(sketch).ready_for_extrude());
  EXPECT_EQ(analyze_profiles(sketch).faces[0].holes.size(), 1u);
}

}  // namespace
}  // namespace sketchcad
