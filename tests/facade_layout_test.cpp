#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "sketchcad/facade_layout.h"

namespace {

using sketchcad::FacadeBox;
using sketchcad::FacadeBoxKind;
using sketchcad::FacadeLayout;
using sketchcad::FacadeOpening;
using sketchcad::FacadeParams;

std::vector<FacadeBox> kinds(const FacadeLayout& layout, FacadeBoxKind kind) {
  std::vector<FacadeBox> result;
  for (const auto& box : layout.boxes)
    if (box.kind == kind) result.push_back(box);
  return result;
}

bool boxes_overlap_2d(const FacadeBox& a, const FacadeBox& b) {
  return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1;
}

void expect_valid_boxes(const FacadeLayout& layout) {
  for (const auto& box : layout.boxes) {
    EXPECT_TRUE(std::isfinite(box.x0) && std::isfinite(box.x1));
    EXPECT_TRUE(std::isfinite(box.y0) && std::isfinite(box.y1));
    EXPECT_TRUE(std::isfinite(box.z0) && std::isfinite(box.z1));
    EXPECT_LT(box.x0, box.x1);
    EXPECT_LT(box.y0, box.y1);
    EXPECT_LT(box.z0, box.z1);
  }
}

TEST(FacadeLayout, DefaultWallPlacesBattensPanelsCornersAndTrim) {
  FacadeParams params;
  const FacadeLayout layout = sketchcad::layout_facade(params);
  EXPECT_EQ(layout.error, "");
  EXPECT_EQ(layout.batten_count, 16);
  EXPECT_EQ(layout.framing_count, 0);
  EXPECT_EQ(layout.row_count, 10);
  EXPECT_EQ(layout.panel_count, 40);
  EXPECT_NEAR(layout.step, 397.0, 1e-9);
  expect_valid_boxes(layout);

  // One wall box, full 6000 x 3000 x 200 behind z = 0.
  const auto walls = kinds(layout, FacadeBoxKind::kWall);
  ASSERT_EQ(walls.size(), 1u);
  EXPECT_DOUBLE_EQ(walls[0].x0, 0);
  EXPECT_DOUBLE_EQ(walls[0].x1, 6000);
  EXPECT_DOUBLE_EQ(walls[0].y0, 0);
  EXPECT_DOUBLE_EQ(walls[0].y1, 3000);
  EXPECT_DOUBLE_EQ(walls[0].z0, -200);
  EXPECT_DOUBLE_EQ(walls[0].z1, 0);

  // Vertical battens: 45 wide, at 397 mm axes, stand-off inside the vent gap.
  const auto battens = kinds(layout, FacadeBoxKind::kBatten);
  ASSERT_EQ(battens.size(), 16u);
  std::vector<double> centres;
  for (const auto& batten : battens) centres.push_back((batten.x0 + batten.x1) / 2);
  std::sort(centres.begin(), centres.end());
  EXPECT_NEAR(centres.front(), 22.5, 1e-9);
  EXPECT_NEAR(centres.back(), 5977.5, 1e-9);
  for (std::size_t i = 1; i < centres.size(); ++i)
    EXPECT_NEAR(centres[i] - centres[i - 1], 397.0, 1e-9);
  for (const auto& batten : battens) {
    EXPECT_DOUBLE_EQ(batten.y0, 30);
    EXPECT_DOUBLE_EQ(batten.y1, 3000);
    EXPECT_DOUBLE_EQ(batten.z0, 5);   // vent_gap 50 - depth 45
    EXPECT_DOUBLE_EQ(batten.z1, 50);
    EXPECT_NEAR(batten.x1 - batten.x0, 45, 1e-9);
  }

  // Panels sit on the batten front plane, 8 mm thick, 100 mm from each edge.
  const auto panels = kinds(layout, FacadeBoxKind::kPanel);
  ASSERT_EQ(panels.size(), 40u);
  for (const auto& panel : panels) {
    EXPECT_DOUBLE_EQ(panel.z0, 50);
    EXPECT_DOUBLE_EQ(panel.z1, 58);
    EXPECT_GE(panel.x0, 100 - 1e-9);
    EXPECT_LE(panel.x1, 5900 + 1e-9);
  }
  // The first row starts at the bottom gap and is not staggered.
  int first_row = 0;
  for (const auto& panel : panels)
    if (std::abs(panel.y0 - 30) < 1e-9) ++first_row;
  EXPECT_EQ(first_row, 4);

  // Outer corners: front legs and side returns, 8 mm top/bottom expansion gap.
  const auto corners = kinds(layout, FacadeBoxKind::kCorner);
  ASSERT_EQ(corners.size(), 4u);
  for (const auto& corner : corners) {
    EXPECT_DOUBLE_EQ(corner.y0, 38);
    EXPECT_DOUBLE_EQ(corner.y1, 2992);
  }

  const auto j_profiles = kinds(layout, FacadeBoxKind::kJProfile);
  ASSERT_EQ(j_profiles.size(), 1u);
  EXPECT_DOUBLE_EQ(j_profiles[0].y0, 2975);
  EXPECT_DOUBLE_EQ(j_profiles[0].y1, 3000);

  const auto drip = kinds(layout, FacadeBoxKind::kDripCap);
  ASSERT_EQ(drip.size(), 1u);
  EXPECT_DOUBLE_EQ(drip[0].y0, 0);
  EXPECT_DOUBLE_EQ(drip[0].y1, 12);
  EXPECT_DOUBLE_EQ(drip[0].z1, 58 + 80);
}

TEST(FacadeLayout, IsDeterministicAndRespectsRowOffset) {
  FacadeParams params;
  const FacadeLayout first = sketchcad::layout_facade(params);
  const FacadeLayout second = sketchcad::layout_facade(params);
  ASSERT_EQ(first.error, "");
  ASSERT_EQ(second.error, "");
  ASSERT_EQ(first.boxes.size(), second.boxes.size());
  for (std::size_t i = 0; i < first.boxes.size(); ++i) {
    EXPECT_EQ(first.boxes[i].kind, second.boxes[i].kind);
    EXPECT_DOUBLE_EQ(first.boxes[i].x0, second.boxes[i].x0);
    EXPECT_DOUBLE_EQ(first.boxes[i].y0, second.boxes[i].y0);
    EXPECT_DOUBLE_EQ(first.boxes[i].z0, second.boxes[i].z0);
  }

  // Row 1 (second row) is shifted by 200 mm: its first panel is clipped at
  // the left field edge but ends at 100 - 200 + 1536 = 1436.
  const auto panels = kinds(first, FacadeBoxKind::kPanel);
  bool found_shifted = false;
  for (const auto& panel : panels)
    if (std::abs(panel.y0 - 336) < 1e-9 && std::abs(panel.x0 - 100) < 1e-9 &&
        std::abs(panel.x1 - 1436) < 1e-9)
      found_shifted = true;
  EXPECT_TRUE(found_shifted);

  params.row_offset = 0;
  const FacadeLayout unshifted = sketchcad::layout_facade(params);
  EXPECT_EQ(unshifted.error, "");
  EXPECT_EQ(unshifted.panel_count, 40);
}

TEST(FacadeLayout, RejectsParametersThatBreakTheInstruction) {
  auto expect_error = [](FacadeParams params, const std::string& key) {
    const FacadeLayout layout = sketchcad::layout_facade(params);
    EXPECT_EQ(layout.error, key);
    EXPECT_TRUE(layout.boxes.empty());
  };
  {
    FacadeParams p;
    p.max_batten_step = 401;
    expect_error(p, "step_too_large");
  }
  {
    FacadeParams p;
    p.bottom_gap = 29.5;
    expect_error(p, "bottom_gap_too_small");
  }
  {
    FacadeParams p;
    p.vent_gap = 49;
    expect_error(p, "vent_gap_too_small");
  }
  {
    FacadeParams p;
    p.batten_width = 44;
    expect_error(p, "batten_too_small");
  }
  {
    FacadeParams p;
    p.batten_depth = 44;
    expect_error(p, "batten_too_small");
  }
  {
    FacadeParams p;
    p.vent_gap = 50;
    p.batten_depth = 51;
    expect_error(p, "batten_too_deep");
  }
  {
    FacadeParams p;
    p.expansion_gap = 5.9;
    expect_error(p, "expansion_gap_out_of_range");
  }
  {
    FacadeParams p;
    p.expansion_gap = 10.1;
    expect_error(p, "expansion_gap_out_of_range");
  }
  {
    FacadeParams p;
    p.row_offset = 199;
    expect_error(p, "row_offset_too_small");
  }
  {
    FacadeParams p;
    p.wall_width = -1;
    expect_error(p, "wall_invalid");
  }
  {
    FacadeParams p;
    p.wall_width = std::numeric_limits<double>::quiet_NaN();
    expect_error(p, "wall_invalid");
  }
  {
    FacadeParams p;
    p.panel_length = 0;
    expect_error(p, "panel_invalid");
  }
  {
    FacadeParams p;
    p.corner_width = 3000;
    expect_error(p, "panel_field_empty");
  }
  {
    FacadeParams p;
    p.j_profile_size = 3000;
    expect_error(p, "panel_field_empty");
  }
}

TEST(FacadeLayout, AcceptsTheInstructionBoundaryValues) {
  FacadeParams params;
  params.max_batten_step = 400;
  params.bottom_gap = 30;
  params.vent_gap = 50;
  params.batten_width = 45;
  params.batten_depth = 45;
  params.expansion_gap = 6;
  params.row_offset = 200;
  EXPECT_EQ(sketchcad::layout_facade(params).error, "");
  params.expansion_gap = 10;
  EXPECT_EQ(sketchcad::layout_facade(params).error, "");
  params.row_offset = 0;
  EXPECT_EQ(sketchcad::layout_facade(params).error, "");
}

TEST(FacadeLayout, WindowCutsWallAndPanelsAndAddsFramingBattens) {
  FacadeParams params;
  FacadeOpening window;
  window.x = 2000;
  window.y = 900;
  window.width = 1200;
  window.height = 1200;
  params.openings.push_back(window);

  const FacadeLayout layout = sketchcad::layout_facade(params);
  ASSERT_EQ(layout.error, "");
  EXPECT_EQ(layout.batten_count, 12);
  EXPECT_EQ(layout.framing_count, 4);
  expect_valid_boxes(layout);

  const auto frame = kinds(layout, FacadeBoxKind::kFraming);
  ASSERT_EQ(frame.size(), 4u);
  bool left = false, right = false, above = false, below = false;
  for (const auto& box : frame) {
    if (std::abs(box.x0 - 1880) < 1e-9 && std::abs(box.x1 - 2000) < 1e-9) left = true;
    if (std::abs(box.x0 - 3200) < 1e-9 && std::abs(box.x1 - 3320) < 1e-9) right = true;
    if (std::abs(box.y0 - 780) < 1e-9 && std::abs(box.y1 - 900) < 1e-9) above = true;
    if (std::abs(box.y0 - 2100) < 1e-9 && std::abs(box.y1 - 2220) < 1e-9) below = true;
  }
  EXPECT_TRUE(left && right && above && below);

  // Wall area loses exactly the opening.
  double wall_area = 0;
  for (const auto& box : kinds(layout, FacadeBoxKind::kWall))
    wall_area += (box.x1 - box.x0) * (box.y1 - box.y0);
  EXPECT_NEAR(wall_area, 6000.0 * 3000.0 - 1200.0 * 1200.0, 1e-3);

  // No batten, framing or panel overlaps the opening's face rectangle.
  FacadeBox opening;
  opening.kind = FacadeBoxKind::kPanel;
  opening.x0 = window.x;
  opening.x1 = window.x + window.width;
  opening.y0 = window.y;
  opening.y1 = window.y + window.height;
  for (const auto& box : layout.boxes) {
    if (box.kind == FacadeBoxKind::kWall) continue;
    if (box.kind == FacadeBoxKind::kCorner || box.kind == FacadeBoxKind::kJProfile ||
        box.kind == FacadeBoxKind::kDripCap)
      continue;
    EXPECT_FALSE(boxes_overlap_2d(box, opening))
        << "element overlaps the opening: kind " << static_cast<int>(box.kind);
  }

  // Panels around the window are clipped, so more boxes than the plain wall.
  EXPECT_GT(layout.panel_count, 40);
}

TEST(FacadeLayout, RejectsInvalidAndOverlappingOpenings) {
  {
    FacadeParams params;
    FacadeOpening bad;
    bad.x = 100;
    bad.y = 100;
    bad.width = 0;
    bad.height = 500;
    params.openings.push_back(bad);
    EXPECT_EQ(sketchcad::layout_facade(params).error, "opening_invalid");
  }
  {
    FacadeParams params;
    FacadeOpening bad;
    bad.x = 5900;
    bad.y = 100;
    bad.width = 500;
    bad.height = 500;
    params.openings.push_back(bad);
    EXPECT_EQ(sketchcad::layout_facade(params).error, "opening_invalid");
  }
  {
    FacadeParams params;
    FacadeOpening first;
    first.x = 1000;
    first.y = 800;
    first.width = 1200;
    first.height = 1200;
    FacadeOpening second = first;
    second.x = 1800;
    params.openings = {first, second};
    EXPECT_EQ(sketchcad::layout_facade(params).error, "openings_overlap");
  }
  {
    FacadeParams params;
    FacadeOpening window;
    window.x = 1000;
    window.y = 800;
    window.width = 1200;
    window.height = 1200;
    params.openings.push_back(window);
    params.framing_width = 90;
    EXPECT_EQ(sketchcad::layout_facade(params).error,
              "framing_width_out_of_range");
    params.framing_width = 120;
    EXPECT_EQ(sketchcad::layout_facade(params).error, "");
  }
}

TEST(FacadeLayout, StepIsEvenlyDistributedForDifferentWidths) {
  for (const double width : {2000.0, 3001.0, 4321.0, 6000.0, 7200.0}) {
    FacadeParams params;
    params.wall_width = width;
    const FacadeLayout layout = sketchcad::layout_facade(params);
    ASSERT_EQ(layout.error, "") << width;
    EXPECT_LE(layout.step, 400 + 1e-9);
    EXPECT_GT(layout.step, 0);
    const auto battens = kinds(layout, FacadeBoxKind::kBatten);
    ASSERT_EQ(static_cast<int>(battens.size()), layout.batten_count);
    EXPECT_GE(layout.batten_count, 2);
    // First and last battens sit at the wall edges.
    double min_x0 = battens.front().x0;
    double max_x1 = battens.front().x1;
    for (const auto& batten : battens) {
      min_x0 = std::min(min_x0, batten.x0);
      max_x1 = std::max(max_x1, batten.x1);
    }
    EXPECT_NEAR(min_x0, 0, 1e-9);
    EXPECT_NEAR(max_x1, width, 1e-9);
  }
}

}  // namespace

namespace {

bool has_box_at(const FacadeLayout& layout, FacadeBoxKind kind, int axis,
                double value) {
  for (const FacadeBox& box : layout.boxes) {
    if (box.kind != kind) continue;
    const double v0 = axis == 0 ? box.x0 : axis == 1 ? box.y0 : box.z0;
    const double v1 = axis == 0 ? box.x1 : axis == 1 ? box.y1 : box.z1;
    if (std::abs(v0 - value) < 1e-6 || std::abs(v1 - value) < 1e-6) return true;
  }
  return false;
}

TEST(HouseLayout, DefaultRectangularHouseHasFourFacades) {
  sketchcad::HouseParams house;
  const FacadeLayout layout = sketchcad::layout_house(house);
  ASSERT_EQ(layout.error, "");
  EXPECT_EQ(layout.batten_count, 74);
  EXPECT_EQ(layout.framing_count, 0);
  EXPECT_EQ(layout.panel_count, 200);
  EXPECT_EQ(layout.row_count, 10);
  EXPECT_NEAR(layout.step, 397.75, 1e-9);
  expect_valid_boxes(layout);

  // Front panels extend out of z = depth, back panels behind z = 0, right
  // panels beyond x = width and left panels before x = 0.
  EXPECT_TRUE(has_box_at(layout, FacadeBoxKind::kPanel, 2, 8000 + 50));
  EXPECT_TRUE(has_box_at(layout, FacadeBoxKind::kPanel, 2, -58));
  EXPECT_TRUE(has_box_at(layout, FacadeBoxKind::kPanel, 0, 6000 + 50));
  EXPECT_TRUE(has_box_at(layout, FacadeBoxKind::kPanel, 0, -58));

  // Wall boxes stay in the footprint thickness: front z 7800..8000, back
  // 0..200, right x 7800..8000, left 0..200.
  EXPECT_TRUE(has_box_at(layout, FacadeBoxKind::kWall, 2, 7800));
  EXPECT_TRUE(has_box_at(layout, FacadeBoxKind::kWall, 2, 200));
  EXPECT_TRUE(has_box_at(layout, FacadeBoxKind::kWall, 0, 5800));
  EXPECT_TRUE(has_box_at(layout, FacadeBoxKind::kWall, 0, 200));
}

TEST(HouseLayout, WallParametersFollowThePlanAndKeepOwnOpenings) {
  sketchcad::HouseParams house;
  FacadeOpening window;
  window.x = 2000;
  window.y = 900;
  window.width = 1200;
  window.height = 1200;
  house.openings[0].push_back(window);

  const auto front = sketchcad::house_wall_params(house, sketchcad::HouseWall::kFront);
  EXPECT_DOUBLE_EQ(front.wall_width, 6000);
  EXPECT_DOUBLE_EQ(front.wall_height, 3000);
  EXPECT_DOUBLE_EQ(front.wall_thickness, 200);
  ASSERT_EQ(front.openings.size(), 1u);
  const auto right = sketchcad::house_wall_params(house, sketchcad::HouseWall::kRight);
  EXPECT_DOUBLE_EQ(right.wall_width, 8000);
  EXPECT_TRUE(right.openings.empty());
  const auto left = sketchcad::house_wall_params(house, sketchcad::HouseWall::kLeft);
  EXPECT_DOUBLE_EQ(left.wall_width, 8000);

  const FacadeLayout layout = sketchcad::layout_house(house);
  ASSERT_EQ(layout.error, "");
  EXPECT_EQ(layout.framing_count, 4);
  EXPECT_EQ(layout.batten_count, 70);
  EXPECT_GT(layout.panel_count, 200);

  // The opening is a hole in the front plane only: no right/back/left panel
  // is cut, so the side walls keep their panel counts.
  FacadeParams side;
  side.wall_width = 8000;
  side.wall_height = 3000;
  EXPECT_EQ(sketchcad::layout_facade(side).panel_count, 60);
}

TEST(HouseLayout, ErrorsNameTheBrokenWall) {
  {
    sketchcad::HouseParams house;
    house.facade.max_batten_step = 500;
    EXPECT_EQ(sketchcad::layout_house(house).error, "front_step_too_large");
  }
  {
    sketchcad::HouseParams house;
    house.depth = 100;
    EXPECT_EQ(sketchcad::layout_house(house).error, "right_panel_field_empty");
  }
  {
    sketchcad::HouseParams house;
    house.facade.max_batten_step = 400;
    house.openings[1].push_back(sketchcad::FacadeOpening{0, 0, 0, 0});
    EXPECT_EQ(sketchcad::layout_house(house).error, "right_opening_invalid");
  }
}

}  // namespace
