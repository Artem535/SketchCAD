#include "sketchcad/sketch_frame.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <limits>

namespace sketchcad {
namespace {

using V = std::array<double, 3>;

V cross(const V& a, const V& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
          a[0] * b[1] - a[1] * b[0]};
}

void expect_near(const V& actual, const V& expected) {
  for (int i = 0; i < 3; ++i) EXPECT_NEAR(actual[i], expected[i], 1e-12);
}

void expect_valid_frame(const SketchFrame& frame) {
  expect_near(cross(frame.u, frame.v), frame.normal);
  for (const auto& axis : {frame.u, frame.v, frame.normal})
    EXPECT_NEAR(std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]),
                1, 1e-12);
}

TEST(SketchFrame, GlobalXyAndModelPlanesUseDocumentedBases) {
  const auto xy = plane_frame(SketchPlane::kXy);
  ASSERT_TRUE(xy);
  expect_near(xy->origin, V{0, 0, 0});
  expect_near(xy->u, V{1, 0, 0});
  expect_near(xy->v, V{0, 1, 0});
  expect_near(xy->normal, V{0, 0, 1});
  expect_valid_frame(*xy);

  const auto xz = plane_frame(SketchPlane::kXz);
  ASSERT_TRUE(xz);
  expect_near(xz->u, V{1, 0, 0});
  expect_near(xz->v, V{0, 0, 1});
  expect_near(xz->normal, V{0, -1, 0});
  expect_valid_frame(*xz);

  const auto yz = plane_frame(SketchPlane::kYz);
  ASSERT_TRUE(yz);
  expect_near(yz->u, V{0, 1, 0});
  expect_near(yz->v, V{0, 0, 1});
  expect_near(yz->normal, V{1, 0, 0});
  expect_valid_frame(*yz);

  EXPECT_FALSE(plane_frame(static_cast<SketchPlane>(3)));
}

TEST(SketchFrame, BodySupportsCenterTheSketchOnTheBoundingBox) {
  // xmin ymin zmin xmax ymax zmax of a 60x40x16 base.
  const std::array<double, 6> box{0, 0, 0, 60, 40, 16};
  const struct {
    BodyFace face;
    V origin;
    V u;
    V v;
    V normal;
  } expected[] = {
      {BodyFace::kTop, {30, 20, 16}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
      {BodyFace::kBottom, {30, 20, 0}, {1, 0, 0}, {0, -1, 0}, {0, 0, -1}},
      {BodyFace::kFront, {30, 0, 8}, {1, 0, 0}, {0, 0, 1}, {0, -1, 0}},
      {BodyFace::kBack, {30, 40, 8}, {1, 0, 0}, {0, 0, -1}, {0, 1, 0}},
      {BodyFace::kRight, {60, 20, 8}, {0, 1, 0}, {0, 0, 1}, {1, 0, 0}},
      {BodyFace::kLeft, {0, 20, 8}, {0, -1, 0}, {0, 0, 1}, {-1, 0, 0}},
  };
  for (const auto& entry : expected) {
    const auto frame = body_frame(box, entry.face);
    ASSERT_TRUE(frame);
    expect_near(frame->origin, entry.origin);
    expect_near(frame->u, entry.u);
    expect_near(frame->v, entry.v);
    expect_near(frame->normal, entry.normal);
    expect_valid_frame(*frame);
  }
  EXPECT_FALSE(body_frame(box, static_cast<BodyFace>(6)));
  EXPECT_FALSE(body_frame({std::numeric_limits<double>::quiet_NaN(), 0, 0, 60, 40, 16},
                          BodyFace::kTop));
  EXPECT_FALSE(body_frame({60, 0, 0, 0, 40, 16}, BodyFace::kTop));
}

TEST(SketchFrame, CanonicalFaceFramesMatchTheSemanticFaceBases) {
  const auto top = canonical_plane_frame({30, 20, 16}, {0, 0, 1});
  const auto bottom = canonical_plane_frame({30, 20, 0}, {0, 0, -1});
  const auto front = canonical_plane_frame({30, 0, 8}, {0, -1, 0});
  const auto back = canonical_plane_frame({30, 40, 8}, {0, 1, 0});
  const auto right = canonical_plane_frame({60, 20, 8}, {1, 0, 0});
  const auto left = canonical_plane_frame({0, 20, 8}, {-1, 0, 0});
  ASSERT_TRUE(top && bottom && front && back && right && left);
  expect_near(top->u, V{1, 0, 0});
  expect_near(top->v, V{0, 1, 0});
  expect_near(bottom->u, V{1, 0, 0});
  expect_near(bottom->v, V{0, -1, 0});
  expect_near(front->u, V{1, 0, 0});
  expect_near(front->v, V{0, 0, 1});
  expect_near(back->u, V{1, 0, 0});
  expect_near(back->v, V{0, 0, -1});
  expect_near(right->u, V{0, 1, 0});
  expect_near(right->v, V{0, 0, 1});
  expect_near(left->u, V{0, -1, 0});
  expect_near(left->v, V{0, 0, 1});
  for (const auto* frame : {&*top, &*bottom, &*front, &*back, &*right,
                            &*left})
    expect_valid_frame(*frame);
  const auto oblique = canonical_plane_frame({1, 2, 3}, {1, 1, 1});
  ASSERT_TRUE(oblique);
  expect_valid_frame(*oblique);
  EXPECT_FALSE(canonical_plane_frame({0, 0, 0}, {0, 0, 0}));
}

TEST(SketchFrame, PlacementMapsLocalCoordinatesIntoWorldSpace) {
  const auto frame = body_frame({0, 0, 0, 60, 40, 16}, BodyFace::kRight);
  ASSERT_TRUE(frame);
  expect_near(frame->to_world({0, 0}), V{60, 20, 8});
  // u = +Y and v = +Z on the right face.
  expect_near(frame->to_world({3, 0}), V{60, 23, 8});
  expect_near(frame->to_world({0, -2}), V{60, 20, 6});
  // v = +Z on the right face, so a local +y offset raises the point in world Z.
  expect_near(frame->to_world({0, 4}), V{60, 20, 12});
  // The extrusion normal of a right-face sketch points along +X.
  expect_near(frame->direction(), V{1, 0, 0});
}

TEST(SketchFrame, RejectsNonFiniteOriginsAndSweeps) {
  SketchFrame frame{.origin = {0, 0, 0}, .u = {1, 0, 0}, .v = {0, 1, 0},
                    .normal = {0, 0, 1}};
  EXPECT_TRUE(valid_frame(frame));
  frame.origin[2] = std::numeric_limits<double>::infinity();
  EXPECT_FALSE(valid_frame(frame));
  frame = {.origin = {0, 0, 0}, .u = {1, 0, 0}, .v = {1, 0, 0}, .normal = {0, 0, 1}};
  EXPECT_FALSE(valid_frame(frame));
  EXPECT_FALSE(valid_frame({.origin = {0, 0, 0}, .u = {2, 0, 0}, .v = {0, 1, 0},
                            .normal = {0, 0, 1}}));
  // Left-handed bases are not valid frames.
  EXPECT_FALSE(valid_frame({.origin = {0, 0, 0}, .u = {1, 0, 0}, .v = {0, 1, 0},
                            .normal = {0, 0, -1}}));
}


TEST(SketchFrame, FixedPlaneOrthonormalizesAndRejectsDegenerateData) {
  const auto frame = fixed_plane_frame(
      FixedPlane{{10, 0, 10}, {0, 0, 2}, {1, 0, 0}});
  ASSERT_TRUE(frame);
  EXPECT_EQ(frame->origin, (WorldPoint{10, 0, 10}));
  EXPECT_NEAR(frame->normal[2], 1, 1e-12);
  EXPECT_NEAR(frame->u[0], 1, 1e-12);
  EXPECT_TRUE(valid_frame(*frame));

  // A skewed x_axis is projected into the plane, not normalized as is.
  const auto skew = fixed_plane_frame(
      FixedPlane{{0, 0, 0}, {1, 0, 0}, {1, 1, 0}});
  ASSERT_TRUE(skew);
  EXPECT_NEAR(skew->u[0] * skew->normal[0] + skew->u[1] * skew->normal[1] +
                  skew->u[2] * skew->normal[2],
              0, 1e-12);

  EXPECT_FALSE(fixed_plane_frame(FixedPlane{{0, 0, 0}, {0, 0, 0}, {1, 0, 0}}));
  EXPECT_FALSE(
      fixed_plane_frame(FixedPlane{{0, 0, 0}, {0, 0, 1}, {0, 0, 2}}));
  EXPECT_FALSE(fixed_plane_frame(
      FixedPlane{{std::nan(""), 0, 0}, {0, 0, 1}, {1, 0, 0}}));
}

}  // namespace
}  // namespace sketchcad