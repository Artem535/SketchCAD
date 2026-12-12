#include "sketchcad/parameters.h"

#include <gtest/gtest.h>

#include <cmath>
#include <string>
#include <vector>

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

}  // namespace
}  // namespace sketchcad
