#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace sketchcad {

// One named millimetre value: `name` is the identifier used inside formulas,
// `expression` is a formula over other parameters and number literals.
struct PartParameter {
  std::string name;
  std::string expression;
  bool operator==(const PartParameter&) const = default;
};

// UI metadata for one entry in PartDefinition::parameters. It never stores a
// second value: the value and formula stay in PartParameter.
enum class PartParameterType {
  kLength,
  kNumber,
  kInteger,
  kBoolean,
  kEnum,
  kString,
};

enum class PartParameterRole {
  kInput,
  kDerived,
};

struct PartParameterBinding {
  std::string parameter;
  std::string target;
  bool operator==(const PartParameterBinding&) const = default;
};

struct PartParameterSpec {
  std::string name;
  std::string label;
  PartParameterType type = PartParameterType::kLength;
  PartParameterRole role = PartParameterRole::kInput;
  std::string unit = "mm";
  bool favorite = false;
  std::string group;
  int order = 0;
  std::optional<double> minimum;
  std::optional<double> maximum;
  std::optional<double> step;
  std::vector<std::string> enum_values;
  bool operator==(const PartParameterSpec&) const = default;
};

enum class ParameterError {
  kNone,
  kInvalidName,
  kDuplicateName,
  kEmptyExpression,
  kLimit,
  kSyntax,
  kUnknownName,
  kCycle,
  kDivisionByZero,
  kNotFinite,
  kOutOfRange,
};

// `name` is the parameter being evaluated, `reference` is the other parameter
// named by the failing formula (unknown name, cycle) when there is one.
struct ParameterFailure {
  ParameterError reason = ParameterError::kNone;
  std::string name;
  std::string reference;
  bool operator==(const ParameterFailure&) const = default;
};

using ParameterValues = std::map<std::string, double>;

inline constexpr std::size_t kParameterMaxCount = 128;
inline constexpr std::size_t kParameterMaxNameLength = 64;
inline constexpr std::size_t kParameterMaxExpressionLength = 256;

bool valid_parameter_name(std::string_view name);

// Evaluates every parameter. References may point at rows declared later;
// cycles, unknown names, division by zero and non-finite results fail the
// whole table. Declaration order is not evaluation order.
std::variant<ParameterValues, ParameterFailure> evaluate_parameters(
    const std::vector<PartParameter>& parameters);

// Evaluates the table with already-resolved values for selected input
// parameters. Fixed names must exist in the table; their expressions are not
// evaluated. Used by component bindings.
std::variant<ParameterValues, ParameterFailure> evaluate_parameters(
    const std::vector<PartParameter>& parameters,
    const ParameterValues& fixed_values);

std::variant<double, ParameterFailure> evaluate_expression(
    std::string_view expression, const ParameterValues& values);

// Checks the per-parameter type and range metadata against evaluated values.
// Absent metadata and enum/string types (until typed values exist) are
// accepted as-is.
std::optional<ParameterFailure> validate_parameter_values(
    const std::vector<PartParameterSpec>& specs, const ParameterValues& values);

// A feature length: either a literal millimetre value or a formula resolved
// against the part parameter table. Literal values stay literals so projects
// that never used formulas keep their previous format version.
class Length {
 public:
  Length() = default;
  Length(double millimetres);
  Length(std::string expression);
  static Length from_text(std::string_view text);
  bool is_expression() const;
  double millimetres() const;
  const std::string& expression() const;
  std::variant<double, ParameterFailure> resolve(
      const ParameterValues& values) const;
  bool operator==(const Length&) const = default;

 private:
  std::variant<double, std::string> value_ = 0.0;
};

}  // namespace sketchcad
