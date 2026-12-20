#include "sketchcad/parameters.h"

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <variant>
#include <vector>

#include "sketchcad/dimension_parameters.h"
#include "sketchcad/part_definition.h"
#include "sketchcad/solver.h"

namespace sketchcad {
namespace {

PartParameter parameter(std::string name, std::string expression) {
  return PartParameter{std::move(name), std::move(expression)};
}

ParameterValues values(std::initializer_list<PartParameter> parameters) {
  const auto evaluated =
      evaluate_parameters(std::vector<PartParameter>(parameters));
  EXPECT_TRUE(std::holds_alternative<ParameterValues>(evaluated));
  return std::get<ParameterValues>(evaluated);
}

ParameterFailure failure_of(std::initializer_list<PartParameter> parameters) {
  const auto evaluated =
      evaluate_parameters(std::vector<PartParameter>(parameters));
  EXPECT_TRUE(std::holds_alternative<ParameterFailure>(evaluated));
  if (const auto* failure = std::get_if<ParameterFailure>(&evaluated))
    return *failure;
  return {};
}

double expression(std::string text, const ParameterValues& known = {}) {
  const auto result = evaluate_expression(text, known);
  EXPECT_TRUE(std::holds_alternative<double>(result)) << text;
  if (const auto* value = std::get_if<double>(&result)) return *value;
  return std::nan("");
}

TEST(Parameters, EvaluatesPrecedenceAndParentheses) {
  EXPECT_DOUBLE_EQ(expression("2 + 3*4"), 14);
  EXPECT_DOUBLE_EQ(expression("(2 + 3) * 4"), 20);
  EXPECT_DOUBLE_EQ(expression("-2*3"), -6);
  EXPECT_DOUBLE_EQ(expression("10/4"), 2.5);
  EXPECT_DOUBLE_EQ(expression(" 2 * (3 - -1) "), 8);
  EXPECT_DOUBLE_EQ(expression("3 - 2 - 1"), 0);
  EXPECT_DOUBLE_EQ(expression("12 / 3 / 2"), 2);
}

TEST(Parameters, EvaluatesComputedParameterFunctions) {
  EXPECT_DOUBLE_EQ(expression("ceil(2.1)"), 3);
  EXPECT_DOUBLE_EQ(expression("floor(2.9)"), 2);
  EXPECT_DOUBLE_EQ(expression("round(2.5)"), 3);
  EXPECT_DOUBLE_EQ(expression("abs(-3)"), 3);
  EXPECT_DOUBLE_EQ(expression("min(8, 3, 5)"), 3);
  EXPECT_DOUBLE_EQ(expression("max(8, 3, 5)"), 8);
  EXPECT_DOUBLE_EQ(expression("clamp(12, 0, 10)"), 10);
  EXPECT_DOUBLE_EQ(expression("clamp(-2, 0, 10)"), 0);
  EXPECT_DOUBLE_EQ(expression("ceil(width / 900) + 1", {{"width", 2700}}), 4);
  EXPECT_EQ(evaluate_expression("unknown(2)", {}).index(), std::size_t(1));
}

TEST(Parameters, ResolvesForwardReferencesRegardlessOfRowOrder) {
  const auto forward = values(
      {parameter("a", "2"), parameter("b", "a*3"), parameter("c", "b/4")});
  EXPECT_DOUBLE_EQ(forward.at("a"), 2);
  EXPECT_DOUBLE_EQ(forward.at("b"), 6);
  EXPECT_DOUBLE_EQ(forward.at("c"), 1.5);
  const auto reversed = values(
      {parameter("c", "b/4"), parameter("b", "a*3"), parameter("a", "2")});
  EXPECT_EQ(forward, reversed);
}

TEST(Parameters, RejectsCycles) {
  const auto failure = failure_of({parameter("a", "b"), parameter("b", "a")});
  EXPECT_EQ(failure.reason, ParameterError::kCycle);
  EXPECT_FALSE(failure.name.empty());
  const auto self = failure_of({parameter("a", "a + 1")});
  EXPECT_EQ(self.reason, ParameterError::kCycle);
}

TEST(Parameters, RejectsUnknownNamesAndNamesTheReference) {
  const auto failure = failure_of({parameter("a", "b + 1")});
  EXPECT_EQ(failure.reason, ParameterError::kUnknownName);
  EXPECT_EQ(failure.reference, "b");
  EXPECT_EQ(evaluate_expression("missing", {}).index(), std::size_t(1));
}

TEST(Parameters, RejectsDivisionByZeroAndNonFiniteResults) {
  EXPECT_EQ(failure_of({parameter("a", "1/(2-2)")}).reason,
            ParameterError::kDivisionByZero);
  const std::string huge(154, '9');
  EXPECT_EQ(failure_of({parameter("b", huge), parameter("a", "b*b*b")}).reason,
            ParameterError::kNotFinite);
}

TEST(Parameters, RejectsInvalidEmptyAndDuplicateDefinitions) {
  EXPECT_EQ(failure_of({parameter("2h", "1")}).reason,
            ParameterError::kInvalidName);
  EXPECT_EQ(failure_of({parameter("", "1")}).reason,
            ParameterError::kInvalidName);
  EXPECT_EQ(failure_of({parameter("h", "  ")}).reason,
            ParameterError::kEmptyExpression);
  EXPECT_EQ(failure_of({parameter("h", "1"), parameter("h", "2")}).reason,
            ParameterError::kDuplicateName);
  EXPECT_EQ(failure_of({parameter("h", "1 +")}).reason,
            ParameterError::kSyntax);
  EXPECT_EQ(failure_of({parameter("h", "(1")}).reason, ParameterError::kSyntax);
  EXPECT_EQ(failure_of({parameter("h", "1 2")}).reason,
            ParameterError::kSyntax);
  EXPECT_EQ(failure_of({parameter("h", "1.2.3")}).reason,
            ParameterError::kSyntax);
}

TEST(Parameters, EnforcesCountAndLengthLimits) {
  std::vector<PartParameter> many;
  for (std::size_t index = 0; index <= kParameterMaxCount; ++index)
    many.push_back(parameter("p" + std::to_string(index), "1"));
  const auto evaluated = evaluate_parameters(many);
  ASSERT_TRUE(std::holds_alternative<ParameterFailure>(evaluated));
  EXPECT_EQ(std::get<ParameterFailure>(evaluated).reason,
            ParameterError::kLimit);
  const std::string long_expression(kParameterMaxExpressionLength + 1, '1');
  EXPECT_EQ(failure_of({parameter("h", long_expression)}).reason,
            ParameterError::kLimit);
}

TEST(Parameters, LengthKeepsLiteralOrExpression) {
  const Length literal(16);
  EXPECT_FALSE(literal.is_expression());
  EXPECT_DOUBLE_EQ(literal.millimetres(), 16);
  const Length expression_length(std::string("h*2"));
  EXPECT_TRUE(expression_length.is_expression());
  EXPECT_EQ(expression_length.expression(), "h*2");
  const auto resolved = expression_length.resolve({{"h", 8}});
  ASSERT_TRUE(std::holds_alternative<double>(resolved));
  EXPECT_DOUBLE_EQ(std::get<double>(resolved), 16);
  EXPECT_EQ(Length::from_text("16").is_expression(), false);
  EXPECT_EQ(Length::from_text(" 16.5 ").is_expression(), false);
  EXPECT_EQ(Length::from_text("2*8").is_expression(), true);
  EXPECT_DOUBLE_EQ(Length::from_text("16").millimetres(), 16);
  const auto empty = Length::from_text("   ").resolve({});
  ASSERT_TRUE(std::holds_alternative<ParameterFailure>(empty));
  EXPECT_EQ(std::get<ParameterFailure>(empty).reason,
            ParameterError::kEmptyExpression);
}


struct DimensionedRectangle {
  Sketch sketch;
  EntityId line = 0;
  EntityId dimension = 0;
  double width = 0;
};

DimensionedRectangle dimensioned_rectangle(double width, double height) {
  DimensionedRectangle result;
  const auto polyline = result.sketch.create_rectangle({0, 0}, width, height);
  EXPECT_TRUE(polyline);
  if (!polyline) return result;
  EXPECT_TRUE(result.sketch.add_constraint(ConstraintKind::kHorizontal,
                                           polyline->lines[0]));
  EXPECT_TRUE(result.sketch.add_constraint(ConstraintKind::kVertical,
                                           polyline->lines[1]));
  EXPECT_TRUE(result.sketch.add_constraint(ConstraintKind::kHorizontal,
                                           polyline->lines[2]));
  EXPECT_TRUE(result.sketch.add_constraint(ConstraintKind::kVertical,
                                           polyline->lines[3]));
  result.line = polyline->lines[0];
  const auto measured = measure(result.sketch, ConstraintKind::kLength,
                                result.line);
  EXPECT_TRUE(measured);
  result.width = measured.value_or(0);
  const auto id = result.sketch.add_dimension(
      ConstraintKind::kLength, result.line, 0, result.width);
  EXPECT_TRUE(id);
  result.dimension = id.value_or(0);
  return result;
}

TEST(Parameters, DimensionExpressionFollowsParameterAndSolves) {
  auto rectangle = dimensioned_rectangle(60, 40);
  ASSERT_NE(rectangle.dimension, 0);
  ASSERT_TRUE(rectangle.sketch.set_dimension(
      rectangle.dimension, rectangle.width, std::string("w")));
  PartDefinition part{
      {{1, PartSketch{rectangle.sketch, SketchSupport::plane(SketchPlane::kXy)}}},
      {{"w", "60"}}};
  auto resolved = resolve_part_dimensions(part);
  ASSERT_TRUE(std::holds_alternative<PartDefinition>(resolved));
  const auto& first = std::get<PartDefinition>(resolved);
  EXPECT_DOUBLE_EQ(*measure(std::get<PartSketch>(first.features[0].operation).sketch,
                            ConstraintKind::kLength, rectangle.line),
                   60);

  part.parameters.front().expression = "80";
  resolved = resolve_part_dimensions(part);
  ASSERT_TRUE(std::holds_alternative<PartDefinition>(resolved));
  const auto& second = std::get<PartDefinition>(resolved);
  const auto& sketch = std::get<PartSketch>(second.features[0].operation).sketch;
  EXPECT_NEAR(*measure(sketch, ConstraintKind::kLength, rectangle.line), 80,
              1e-6);
  EXPECT_EQ(check_constraints(sketch).status, SolveStatus::kSolved);
}

TEST(Parameters, NumericDimensionEditClearsExpression) {
  auto rectangle = dimensioned_rectangle(60, 40);
  ASSERT_NE(rectangle.dimension, 0);
  ASSERT_TRUE(rectangle.sketch.set_dimension(
      rectangle.dimension, rectangle.width, std::string("w")));
  ASSERT_EQ(rectangle.sketch.constraint(rectangle.dimension)->expression, "w");
  ASSERT_TRUE(rectangle.sketch.set_dimension(rectangle.dimension, 50));
  EXPECT_TRUE(rectangle.sketch.constraint(rectangle.dimension)->expression.empty());
}

TEST(Parameters, RejectsInvalidDimensionValuesAndFormulas) {
  auto rectangle = dimensioned_rectangle(60, 40);
  ASSERT_NE(rectangle.dimension, 0);
  ASSERT_TRUE(rectangle.sketch.set_dimension(
      rectangle.dimension, rectangle.width, std::string("w")));
  PartDefinition part{
      {{1, PartSketch{rectangle.sketch, SketchSupport::plane(SketchPlane::kXy)}}},
      {{"w", "-5"}}};
  auto resolved = resolve_part_dimensions(part);
  ASSERT_TRUE(std::holds_alternative<DimensionParameterFailure>(resolved));
  const auto& negative = std::get<DimensionParameterFailure>(resolved);
  EXPECT_EQ(negative.constraint, rectangle.dimension);
  EXPECT_TRUE(negative.invalid_value);

  part.parameters.front().expression = "missing";
  resolved = resolve_part_dimensions(part);
  ASSERT_TRUE(std::holds_alternative<DimensionParameterFailure>(resolved));
  EXPECT_EQ(std::get<DimensionParameterFailure>(resolved).parameter.reason,
            ParameterError::kUnknownName);
}

TEST(Parameters, ValidDefinitionRejectsStaleDimensionValue) {
  auto rectangle = dimensioned_rectangle(60, 40);
  ASSERT_NE(rectangle.dimension, 0);
  ASSERT_TRUE(rectangle.sketch.set_dimension(
      rectangle.dimension, rectangle.width, std::string("w")));
  PartDefinition part{
      {{1, PartSketch{rectangle.sketch, SketchSupport::plane(SketchPlane::kXy)}}},
      {{"w", "60"}}};
  EXPECT_TRUE(valid_part_definition(part));
  std::get<PartSketch>(part.features[0].operation)
      .sketch.set_dimension(rectangle.dimension, 55, std::string("w"));
  EXPECT_FALSE(valid_part_definition(part));
}

}  // namespace
}  // namespace sketchcad
