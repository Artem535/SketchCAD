#include "sketchcad/assembly_solver.h"

#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <numbers>
#include <utility>

namespace sketchcad {
namespace {
AssemblyComponentRef body(std::uint64_t id) {
  AssemblyComponentRef ref;
  ref.mesh = false;
  ref.id = id;
  return ref;
}
AssemblyComponentRef mesh(std::uint64_t id) {
  AssemblyComponentRef ref;
  ref.mesh = true;
  ref.id = id;
  return ref;
}
AssemblyComponentRef model(std::uint64_t id) {
  AssemblyComponentRef ref;
  ref.model = true;
  ref.id = id;
  return ref;
}

AssemblyFrame frame(AssemblyComponentRef component,
                    std::array<double, 3> center,
                    std::array<double, 3> rotation = {0, 0, 0},
                    std::array<double, 3> translation = {0, 0, 0}) {
  AssemblyFrame result;
  result.component = component;
  result.center = center;
  result.translation = translation;
  result.rotation = rotation;
  return result;
}

AssemblyConstraint fixed(std::uint64_t id, AssemblyComponentRef component) {
  AssemblyConstraint result;
  result.id = id;
  result.kind = AssemblyConstraintKind::kFixed;
  result.first = component;
  return result;
}

AssemblyConstraint link(std::uint64_t id, AssemblyConstraintKind kind,
                        AssemblyComponentRef first,
                        AssemblyComponentRef second,
                        PrimitiveAxis first_axis = PrimitiveAxis::kZ,
                        PrimitiveAxis second_axis = PrimitiveAxis::kZ,
                        double value = 0) {
  AssemblyConstraint result;
  result.id = id;
  result.kind = kind;
  result.first = first;
  result.second = second;
  result.first_axis = first_axis;
  result.second_axis = second_axis;
  result.value = value;
  return result;
}

std::array<double, 3> axis_direction(const std::array<double, 3>& degrees,
                                    PrimitiveAxis axis) {
  const double x = degrees[0] * std::numbers::pi_v<double> / 180.0;
  const double y = degrees[1] * std::numbers::pi_v<double> / 180.0;
  const double z = degrees[2] * std::numbers::pi_v<double> / 180.0;
  const std::array<double, 3> input = {
      axis == PrimitiveAxis::kX ? 1.0 : 0.0,
      axis == PrimitiveAxis::kY ? 1.0 : 0.0,
      axis == PrimitiveAxis::kZ ? 1.0 : 0.0};
  // Euclidean Rz * Ry * Rx, the same order as place_assembly_shape.
  const double cx = std::cos(x), sx = std::sin(x);
  const double cy = std::cos(y), sy = std::sin(y);
  const double cz = std::cos(z), sz = std::sin(z);
  const std::array<double, 3> rx = {
      input[0], cx * input[1] - sx * input[2],
      sx * input[1] + cx * input[2]};
  const std::array<double, 3> ry = {
      cy * rx[0] + sy * rx[2], rx[1], -sy * rx[0] + cy * rx[2]};
  return {cz * ry[0] - sz * ry[1], sz * ry[0] + cz * ry[1], ry[2]};
}

const AssemblyFrame* find(const AssemblySolveResult& result,
                          AssemblyComponentRef component) {
  for (const auto& candidate : result.components)
    if (candidate.component == component) return &candidate;
  return nullptr;
}

std::array<double, 3> assembly_center(const AssemblyFrame& frame) {
  return {frame.center[0] + frame.translation[0],
          frame.center[1] + frame.translation[1],
          frame.center[2] + frame.translation[2]};
}
}  // namespace

TEST(AssemblySolver, FixedComponentsDoNotMoveAndDoFCountsTheRest) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {10, 0, 0})};
  const std::vector<AssemblyConstraint> constraints = {fixed(1, a)};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  ASSERT_EQ(solved.components.size(), 2u);
  EXPECT_EQ(solved.components[1].translation, (std::array<double, 3>{0, 0, 0}));
  const auto diagnosis = diagnose_assembly(frames, constraints);
  EXPECT_EQ(diagnosis.status, AssemblyDiagnosisStatus::kConsistent);
  EXPECT_EQ(diagnosis.dof, 6);
  EXPECT_EQ(diagnosis.rank, 0);

  const std::vector<AssemblyConstraint> both = {fixed(1, a), fixed(2, b)};
  const auto both_solved = solve_assembly(frames, both);
  ASSERT_EQ(both_solved.status, AssemblySolveStatus::kSolved);
  EXPECT_EQ(diagnose_assembly(frames, both).dof, 0);
}

TEST(AssemblySolver, CoincidentMovesAFreeCenterAndRemovesThreeDof) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {10, 0, 0})};
  const std::vector<AssemblyConstraint> constraints = {
      fixed(1, a),
      link(2, AssemblyConstraintKind::kCoincident, a, b)};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto* moved = find(solved, b);
  ASSERT_NE(moved, nullptr);
  const auto center = assembly_center(*moved);
  EXPECT_NEAR(center[0], 0.0, 1e-6);
  EXPECT_NEAR(center[1], 0.0, 1e-6);
  EXPECT_NEAR(center[2], 0.0, 1e-6);
  const auto diagnosis = diagnose_assembly(frames, constraints);
  EXPECT_EQ(diagnosis.status, AssemblyDiagnosisStatus::kConsistent);
  EXPECT_EQ(diagnosis.dof, 3);
  EXPECT_EQ(diagnosis.rank, 3);
  EXPECT_TRUE(diagnosis.violated.empty());
}

TEST(AssemblySolver, CoaxialLeavesSlideAndSpinDof) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}),
      frame(b, {7, 3, 4}, {30, 0, 0})};
  const std::vector<AssemblyConstraint> constraints = {
      fixed(1, a),
      link(2, AssemblyConstraintKind::kCoaxial, a, b, PrimitiveAxis::kZ,
           PrimitiveAxis::kZ)};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto* moved = find(solved, b);
  ASSERT_NE(moved, nullptr);
  const auto center = assembly_center(*moved);
  EXPECT_NEAR(center[0], 0.0, 1e-6);
  EXPECT_NEAR(center[1], 0.0, 1e-6);
  const auto direction = axis_direction(moved->rotation, PrimitiveAxis::kZ);
  EXPECT_NEAR(std::abs(direction[2]), 1.0, 1e-6);
  const auto diagnosis = diagnose_assembly(frames, constraints);
  EXPECT_EQ(diagnosis.status, AssemblyDiagnosisStatus::kConsistent);
  EXPECT_EQ(diagnosis.dof, 2);
  EXPECT_EQ(diagnosis.rank, 4);
}

TEST(AssemblySolver, ParallelPerpendicularAngleAndDistance) {
  const auto a = body(1);
  const auto b = body(2);
  const auto fixed_a = fixed(1, a);
  {
    const std::vector<AssemblyFrame> frames = {
        frame(a, {0, 0, 0}), frame(b, {0, 0, 0}, {30, 0, 0})};
    const std::vector<AssemblyConstraint> constraints = {
        fixed_a, link(2, AssemblyConstraintKind::kParallel, a, b,
                      PrimitiveAxis::kZ, PrimitiveAxis::kZ)};
    const auto solved = solve_assembly(frames, constraints);
    ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
    const auto direction =
        axis_direction(find(solved, b)->rotation, PrimitiveAxis::kZ);
    EXPECT_NEAR(std::abs(direction[2]), 1.0, 1e-6);
    const auto diagnosis = diagnose_assembly(frames, constraints);
    EXPECT_EQ(diagnosis.dof, 4);
    EXPECT_EQ(diagnosis.rank, 2);
  }
  {
    const std::vector<AssemblyFrame> frames = {
        frame(a, {0, 0, 0}), frame(b, {0, 0, 0})};
    const std::vector<AssemblyConstraint> constraints = {
        fixed_a, link(2, AssemblyConstraintKind::kPerpendicular, a, b,
                      PrimitiveAxis::kZ, PrimitiveAxis::kZ)};
    const auto solved = solve_assembly(frames, constraints);
    ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
    const auto direction =
        axis_direction(find(solved, b)->rotation, PrimitiveAxis::kZ);
    EXPECT_NEAR(direction[2], 0.0, 1e-6);
    const auto diagnosis = diagnose_assembly(frames, constraints);
    EXPECT_EQ(diagnosis.dof, 5);
    EXPECT_EQ(diagnosis.rank, 1);
  }
  {
    const std::vector<AssemblyFrame> frames = {
        frame(a, {0, 0, 0}), frame(b, {0, 0, 0})};
    const std::vector<AssemblyConstraint> constraints = {
        fixed_a, link(2, AssemblyConstraintKind::kAngle, a, b,
                      PrimitiveAxis::kZ, PrimitiveAxis::kZ, 60)};
    const auto solved = solve_assembly(frames, constraints);
    ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
    const auto direction =
        axis_direction(find(solved, b)->rotation, PrimitiveAxis::kZ);
    EXPECT_NEAR(direction[2], 0.5, 1e-5);
    const auto diagnosis = diagnose_assembly(frames, constraints);
    EXPECT_EQ(diagnosis.dof, 5);
    EXPECT_EQ(diagnosis.rank, 1);
  }
  {
    const std::vector<AssemblyFrame> frames = {
        frame(a, {0, 0, 0}), frame(b, {10, 0, 0})};
    const std::vector<AssemblyConstraint> constraints = {
        fixed_a, link(2, AssemblyConstraintKind::kDistance, a, b,
                      PrimitiveAxis::kZ, PrimitiveAxis::kZ, 5)};
    const auto solved = solve_assembly(frames, constraints);
    ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
    const auto center = assembly_center(*find(solved, b));
    EXPECT_NEAR(std::hypot(center[0], center[1], center[2]), 5.0, 1e-6);
    const auto diagnosis = diagnose_assembly(frames, constraints);
    EXPECT_EQ(diagnosis.dof, 5);
    EXPECT_EQ(diagnosis.rank, 1);
  }
}

TEST(AssemblySolver, ConflictsLeaveInputFramesUntouched) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {10, 0, 0})};
  const std::vector<AssemblyConstraint> constraints = {
      fixed(1, a), fixed(2, b),
      link(3, AssemblyConstraintKind::kCoincident, a, b)};
  const auto solved = solve_assembly(frames, constraints);
  EXPECT_EQ(solved.status, AssemblySolveStatus::kUnsatisfied);
  ASSERT_EQ(solved.components.size(), 2u);
  EXPECT_EQ(solved.components[0].translation, frames[0].translation);
  EXPECT_EQ(solved.components[1].translation, frames[1].translation);
  EXPECT_EQ(solved.violated, std::vector<std::uint64_t>{3});
  const auto diagnosis = diagnose_assembly(frames, constraints);
  EXPECT_EQ(diagnosis.status, AssemblyDiagnosisStatus::kConflicting);
  EXPECT_EQ(diagnosis.dof, 0);
  EXPECT_EQ(diagnosis.violated, std::vector<std::uint64_t>{3});
}

TEST(AssemblySolver, RedundantConstraintsAreReported) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {10, 0, 0})};
  const std::vector<AssemblyConstraint> constraints = {
      fixed(1, a),
      link(2, AssemblyConstraintKind::kCoincident, a, b),
      link(3, AssemblyConstraintKind::kCoincident, a, b)};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto diagnosis = diagnose_assembly(frames, constraints);
  EXPECT_EQ(diagnosis.status, AssemblyDiagnosisStatus::kRedundant);
  EXPECT_EQ(diagnosis.dof, 3);
  EXPECT_EQ(diagnosis.rank, 3);
  EXPECT_FALSE(diagnosis.dependent.empty());
}

TEST(AssemblySolver, BodyAndStlComponentsUseTheSameFrameSolver) {
  const auto a = body(1);
  const auto b = mesh(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {4, 0, 0})};
  const std::vector<AssemblyConstraint> constraints = {
      fixed(1, a),
      link(2, AssemblyConstraintKind::kCoincident, a, b)};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto center = assembly_center(*find(solved, b));
  EXPECT_NEAR(center[0], 0.0, 1e-6);
  EXPECT_EQ(diagnose_assembly(frames, constraints).dof, 3);
}

AssemblyReference point_reference(const std::array<double, 3>& point) {
  AssemblyReference reference;
  reference.kind = AssemblyReferenceKind::kPoint;
  reference.point = point;
  return reference;
}

AssemblyReference axis_reference(const std::array<double, 3>& point,
                                 const std::array<double, 3>& direction) {
  AssemblyReference reference;
  reference.kind = AssemblyReferenceKind::kAxis;
  reference.point = point;
  reference.direction = direction;
  return reference;
}

AssemblyReference plane_reference(const std::array<double, 3>& point,
                                  const std::array<double, 3>& direction) {
  AssemblyReference reference;
  reference.kind = AssemblyReferenceKind::kPlane;
  reference.point = point;
  reference.direction = direction;
  return reference;
}

TEST(AssemblySolver, ReferencePointsMoveComponentsTogether) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {10, 5, 0})};
  AssemblyConstraint constraint =
      link(2, AssemblyConstraintKind::kCoincident, a, b);
  constraint.first_reference = point_reference({0, 0, 0});
  constraint.second_reference = point_reference({10, 5, 0});
  const std::vector<AssemblyConstraint> constraints = {fixed(1, a), constraint};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto center = assembly_center(*find(solved, b));
  EXPECT_NEAR(center[0], 0.0, 1e-6);
  EXPECT_NEAR(center[1], 0.0, 1e-6);
  EXPECT_NEAR(center[2], 0.0, 1e-6);
  EXPECT_EQ(diagnose_assembly(frames, constraints).dof, 3);
}

TEST(AssemblySolver, ReferencePlanesCoincide) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {0, 0, 10})};
  AssemblyConstraint constraint =
      link(2, AssemblyConstraintKind::kCoincident, a, b);
  constraint.first_reference = plane_reference({0, 0, 0}, {0, 0, 1});
  constraint.second_reference = plane_reference({0, 0, 10}, {0, 0, 1});
  const std::vector<AssemblyConstraint> constraints = {fixed(1, a), constraint};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto center = assembly_center(*find(solved, b));
  EXPECT_NEAR(center[2], 0.0, 1e-6);
  EXPECT_EQ(diagnose_assembly(frames, constraints).dof, 3);
}

TEST(AssemblySolver, ReferencePlaneNormalsAlign) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {0, 0, 0})};
  AssemblyConstraint constraint =
      link(2, AssemblyConstraintKind::kCoincident, a, b);
  constraint.first_reference = plane_reference({0, 0, 0}, {0, 0, 1});
  constraint.second_reference = plane_reference({0, 0, 0}, {1, 0, 0});
  const std::vector<AssemblyConstraint> constraints = {fixed(1, a), constraint};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto normal =
      axis_direction(find(solved, b)->rotation, PrimitiveAxis::kX);
  EXPECT_NEAR(std::abs(normal[2]), 1.0, 1e-5);
}

TEST(AssemblySolver, ReferenceAxisDirectionsAlign) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {0, 0, 0})};
  AssemblyConstraint constraint =
      link(2, AssemblyConstraintKind::kCoaxial, a, b);
  constraint.first_reference = axis_reference({0, 0, 0}, {0, 0, 1});
  constraint.second_reference = axis_reference({0, 0, 0}, {1, 0, 0});
  const std::vector<AssemblyConstraint> constraints = {fixed(1, a), constraint};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto direction =
      axis_direction(find(solved, b)->rotation, PrimitiveAxis::kX);
  EXPECT_NEAR(std::abs(direction[2]), 1.0, 1e-5);
}

TEST(AssemblySolver, ReferenceAxesBecomeCoaxial) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {10, 5, 0})};
  AssemblyConstraint constraint =
      link(2, AssemblyConstraintKind::kCoaxial, a, b);
  constraint.first_reference = axis_reference({0, 0, 0}, {0, 0, 1});
  constraint.second_reference = axis_reference({10, 5, 0}, {0, 0, 1});
  const std::vector<AssemblyConstraint> constraints = {fixed(1, a), constraint};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto center = assembly_center(*find(solved, b));
  EXPECT_NEAR(center[0], 0.0, 1e-6);
  EXPECT_NEAR(center[1], 0.0, 1e-6);
  EXPECT_EQ(diagnose_assembly(frames, constraints).dof, 2);
}

TEST(AssemblySolver, ReferenceKindsMustMatchTheConstraint) {
  const auto a = body(1);
  const auto b = body(2);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {10, 0, 0})};
  AssemblyConstraint constraint =
      link(2, AssemblyConstraintKind::kCoincident, a, b);
  constraint.first_reference = point_reference({0, 0, 0});
  constraint.second_reference = axis_reference({10, 0, 0}, {0, 0, 1});
  const auto solved =
      solve_assembly(frames, {fixed(1, a), constraint});
  EXPECT_EQ(solved.status, AssemblySolveStatus::kInvalidInput);
}

TEST(AssemblySolver, RejectsUnknownReferences) {
  const auto a = body(1);
  const std::vector<AssemblyFrame> frames = {frame(a, {0, 0, 0})};
  const std::vector<AssemblyConstraint> constraints = {
      link(1, AssemblyConstraintKind::kCoincident, a, body(9))};
  const auto solved = solve_assembly(frames, constraints);
  EXPECT_EQ(solved.status, AssemblySolveStatus::kInvalidInput);
  EXPECT_TRUE(solved.components.empty());
  EXPECT_EQ(diagnose_assembly(frames, constraints).status,
            AssemblyDiagnosisStatus::kUnknown);
}

TEST(AssemblySolver, ModelComponentsAreDistinctFromBodiesAndSolve) {
  const auto a = body(1);
  const auto b = model(1);
  const std::vector<AssemblyFrame> frames = {
      frame(a, {0, 0, 0}), frame(b, {10, 0, 0})};
  const std::vector<AssemblyConstraint> constraints = {
      fixed(1, a), link(2, AssemblyConstraintKind::kCoincident, a, b)};
  const auto solved = solve_assembly(frames, constraints);
  ASSERT_EQ(solved.status, AssemblySolveStatus::kSolved);
  const auto* body_frame = find(solved, a);
  const auto* model_frame = find(solved, b);
  ASSERT_NE(body_frame, nullptr);
  ASSERT_NE(model_frame, nullptr);
  EXPECT_NEAR(body_frame->translation[0], 0.0, 1e-6);
  EXPECT_NEAR(body_frame->translation[1], 0.0, 1e-6);
  EXPECT_NEAR(body_frame->translation[2], 0.0, 1e-6);
  EXPECT_NEAR(model_frame->translation[0], -10.0, 1e-4);
  EXPECT_NEAR(model_frame->translation[1], 0.0, 1e-6);
  EXPECT_NEAR(model_frame->translation[2], 0.0, 1e-6);
  const auto diagnosis = diagnose_assembly(frames, constraints);
  EXPECT_EQ(diagnosis.status, AssemblyDiagnosisStatus::kConsistent);
  EXPECT_EQ(diagnosis.dof, 3);
}
}  // namespace sketchcad
