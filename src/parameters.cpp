#include "sketchcad/parameters.h"

#include <charconv>
#include <cmath>
#include <functional>
#include <optional>
#include <set>
#include <utility>

namespace sketchcad {
namespace {

bool ascii_letter(char c) {
  return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool ascii_digit(char c) { return c >= '0' && c <= '9'; }

bool ascii_space(char c) {
  return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' ||
         c == '\v';
}

std::string_view trim(std::string_view text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && ascii_space(text[begin])) ++begin;
  while (end > begin && ascii_space(text[end - 1])) --end;
  return text.substr(begin, end - begin);
}

ParameterFailure failure(ParameterError reason) {
  return ParameterFailure{reason, {}, {}};
}

// Parses and evaluates one formula. Errors stop evaluation and are reported
// once; no exception escapes.
class Parser {
 public:
  Parser(std::string_view text, const ParameterValues& values)
      : text_(text), values_(values) {}

  std::variant<double, ParameterFailure> parse() {
    skip_space();
    const double value = expression();
    if (failure_) return *failure_;
    skip_space();
    if (position_ != text_.size()) return remember(ParameterError::kSyntax);
    return value;
  }

 private:
  char peek() const {
    return position_ < text_.size() ? text_[position_] : '\0';
  }

  void skip_space() {
    while (position_ < text_.size() && ascii_space(text_[position_]))
      ++position_;
  }

  ParameterFailure remember(ParameterError reason, std::string reference = {}) {
    if (!failure_) {
      failure_ = ParameterFailure{reason, {}, std::move(reference)};
    }
    return *failure_;
  }

  void check_finite(double value) {
    if (!failure_ && !std::isfinite(value))
      remember(ParameterError::kNotFinite);
  }

  double expression() {
    double value = term();
    while (!failure_) {
      skip_space();
      const char token = peek();
      if (token == '+') {
        ++position_;
        value += term();
        check_finite(value);
      } else if (token == '-') {
        ++position_;
        value -= term();
        check_finite(value);
      } else {
        break;
      }
    }
    return value;
  }

  double term() {
    double value = unary();
    while (!failure_) {
      skip_space();
      const char token = peek();
      if (token == '*') {
        ++position_;
        value *= unary();
        check_finite(value);
      } else if (token == '/') {
        ++position_;
        const double divisor = unary();
        if (failure_) return value;
        if (divisor == 0) {
          remember(ParameterError::kDivisionByZero);
          return value;
        }
        value /= divisor;
        check_finite(value);
      } else {
        break;
      }
    }
    return value;
  }

  double unary() {
    skip_space();
    if (peek() == '+') {
      ++position_;
      return unary();
    }
    if (peek() == '-') {
      ++position_;
      return -unary();
    }
    return primary();
  }

  double primary() {
    skip_space();
    const char token = peek();
    if (token == '(') {
      ++position_;
      const double value = expression();
      skip_space();
      if (failure_) return value;
      if (peek() != ')') {
        remember(ParameterError::kSyntax);
        return value;
      }
      ++position_;
      return value;
    }
    if (ascii_digit(token) || token == '.') return number();
    if (ascii_letter(token) || token == '_') return name();
    remember(ParameterError::kSyntax);
    return 0;
  }

  double number() {
    const std::size_t begin = position_;
    bool seen_digit = false;
    bool seen_point = false;
    while (position_ < text_.size()) {
      const char token = text_[position_];
      if (ascii_digit(token)) {
        seen_digit = true;
      } else if (token == '.' && !seen_point) {
        seen_point = true;
      } else {
        break;
      }
      ++position_;
    }
    const std::string_view literal = text_.substr(begin, position_ - begin);
    if (!seen_digit) {
      remember(ParameterError::kSyntax);
      return 0;
    }
    double value = 0;
    const auto [end, error] =
        std::from_chars(literal.data(), literal.data() + literal.size(), value);
    if (error == std::errc::result_out_of_range) {
      remember(ParameterError::kNotFinite);
      return 0;
    }
    if (error != std::errc() || end != literal.data() + literal.size() ||
        !std::isfinite(value)) {
      remember(ParameterError::kSyntax);
      return 0;
    }
    return value;
  }

  double name() {
    const std::size_t begin = position_;
    while (position_ < text_.size() &&
           (ascii_letter(text_[position_]) || ascii_digit(text_[position_]) ||
            text_[position_] == '_' || text_[position_] == '.')) {
      ++position_;
    }
    const std::string reference(text_.substr(begin, position_ - begin));
    std::size_t lookahead = position_;
    while (lookahead < text_.size() && ascii_space(text_[lookahead]))
      ++lookahead;
    if (lookahead < text_.size() && text_[lookahead] == '(') {
      position_ = lookahead + 1;
      return function(reference);
    }
    const auto found = values_.find(reference);
    if (found == values_.end()) {
      remember(ParameterError::kUnknownName, reference);
      return 0;
    }
    return found->second;
  }

  double function(const std::string& name) {
    std::vector<double> arguments;
    skip_space();
    if (peek() == ')') {
      ++position_;
    } else {
      while (!failure_) {
        arguments.push_back(expression());
        skip_space();
        if (peek() == ',') {
          ++position_;
          continue;
        }
        if (peek() == ')') {
          ++position_;
          break;
        }
        remember(ParameterError::kSyntax);
        break;
      }
    }
    if (failure_) return 0;
    if (name == "ceil" || name == "floor" || name == "round" || name == "abs") {
      if (arguments.size() != 1) {
        remember(ParameterError::kSyntax);
        return 0;
      }
      double value = arguments.front();
      if (name == "ceil")
        value = std::ceil(value);
      else if (name == "floor")
        value = std::floor(value);
      else if (name == "round")
        value = std::round(value);
      else
        value = std::abs(value);
      check_finite(value);
      return value;
    }
    if (name == "min" || name == "max") {
      if (arguments.empty()) {
        remember(ParameterError::kSyntax);
        return 0;
      }
      double value = arguments.front();
      for (double argument : arguments)
        value = name == "min" ? std::min(value, argument)
                              : std::max(value, argument);
      check_finite(value);
      return value;
    }
    if (name == "clamp") {
      if (arguments.size() != 3) {
        remember(ParameterError::kSyntax);
        return 0;
      }
      const double low = std::min(arguments[1], arguments[2]);
      const double high = std::max(arguments[1], arguments[2]);
      return std::min(std::max(arguments[0], low), high);
    }
    remember(ParameterError::kUnknownName, name);
    return 0;
  }

  std::string_view text_;
  const ParameterValues& values_;
  std::size_t position_ = 0;
  std::optional<ParameterFailure> failure_;
};

void collect_references(std::string_view expression,
                        std::vector<std::string>& references) {
  std::size_t position = 0;
  while (position < expression.size()) {
    const char token = expression[position];
    if (ascii_digit(token) || token == '.') {
      while (
          position < expression.size() &&
          (ascii_digit(expression[position]) || expression[position] == '.')) {
        ++position;
      }
      continue;
    }
    if (ascii_letter(token) || token == '_') {
      const std::size_t begin = position;
      while (position < expression.size() &&
             (ascii_letter(expression[position]) ||
              ascii_digit(expression[position]) ||
              expression[position] == '_')) {
        ++position;
      }
      std::size_t lookahead = position;
      while (lookahead < expression.size() &&
             ascii_space(expression[lookahead]))
        ++lookahead;
      if (lookahead >= expression.size() || expression[lookahead] != '(') {
        references.emplace_back(expression.substr(begin, position - begin));
      }
      continue;
    }
    ++position;
  }
}

}  // namespace

bool valid_parameter_name(std::string_view name) {
  if (name.empty() || name.size() > kParameterMaxNameLength) return false;
  if (!ascii_letter(name.front()) && name.front() != '_') return false;
  for (const char token : name) {
    if (!ascii_letter(token) && !ascii_digit(token) && token != '_')
      return false;
  }
  return true;
}

namespace {

std::variant<ParameterValues, ParameterFailure> evaluate_parameters_impl(
    const std::vector<PartParameter>& parameters,
    const ParameterValues& fixed_values) {
  if (parameters.size() > kParameterMaxCount)
    return failure(ParameterError::kLimit);
  std::map<std::string, const PartParameter*> by_name;
  for (const auto& parameter : parameters) {
    if (!valid_parameter_name(parameter.name))
      return ParameterFailure{ParameterError::kInvalidName, parameter.name, {}};
    if (parameter.expression.size() > kParameterMaxExpressionLength)
      return ParameterFailure{ParameterError::kLimit, parameter.name, {}};
    if (!by_name.emplace(parameter.name, &parameter).second)
      return ParameterFailure{
          ParameterError::kDuplicateName, parameter.name, {}};
  }
  for (const auto& [name, value] : fixed_values) {
    if (by_name.find(name) == by_name.end())
      return ParameterFailure{ParameterError::kUnknownName, name, {}};
    if (!std::isfinite(value))
      return ParameterFailure{ParameterError::kNotFinite, name, {}};
  }
  for (const auto& [name, parameter] : by_name) {
    if (fixed_values.find(name) == fixed_values.end() &&
        trim(parameter->expression).empty())
      return ParameterFailure{ParameterError::kEmptyExpression, name, {}};
  }

  ParameterValues values;
  // 0 = unseen, 1 = visiting, 2 = evaluated.
  std::map<std::string, int> marks;
  std::function<std::optional<ParameterFailure>(const std::string&)> visit =
      [&](const std::string& name) -> std::optional<ParameterFailure> {
    const int mark = marks[name];
    if (mark == 2) return std::nullopt;
    const auto fixed = fixed_values.find(name);
    if (fixed != fixed_values.end()) {
      values[name] = fixed->second;
      marks[name] = 2;
      return std::nullopt;
    }
    marks[name] = 1;
    const PartParameter& parameter = *by_name.at(name);
    std::vector<std::string> references;
    collect_references(parameter.expression, references);
    for (const auto& reference : references) {
      if (by_name.find(reference) == by_name.end())
        return ParameterFailure{ParameterError::kUnknownName, name, reference};
      if (marks[reference] == 1)
        return ParameterFailure{ParameterError::kCycle, name, reference};
      if (auto nested = visit(reference)) return nested;
    }
    auto result = evaluate_expression(parameter.expression, values);
    if (auto* failed = std::get_if<ParameterFailure>(&result)) {
      ParameterFailure labelled = *failed;
      labelled.name = name;
      return labelled;
    }
    values[name] = std::get<double>(result);
    marks[name] = 2;
    return std::nullopt;
  };

  for (const auto& [name, parameter] : by_name) {
    if (auto failed = visit(name)) return *failed;
  }
  return values;
}

}  // namespace

std::variant<ParameterValues, ParameterFailure> evaluate_parameters(
    const std::vector<PartParameter>& parameters) {
  return evaluate_parameters_impl(parameters, {});
}

std::variant<ParameterValues, ParameterFailure> evaluate_parameters(
    const std::vector<PartParameter>& parameters,
    const ParameterValues& fixed_values) {
  return evaluate_parameters_impl(parameters, fixed_values);
}

std::optional<ParameterFailure> validate_parameter_values(
    const std::vector<PartParameterSpec>& specs,
    const ParameterValues& values) {
  for (const auto& spec : specs) {
    const auto found = values.find(spec.name);
    if (found == values.end())
      return ParameterFailure{ParameterError::kUnknownName, spec.name, {}};
    const double value = found->second;
    if (!std::isfinite(value))
      return ParameterFailure{ParameterError::kNotFinite, spec.name, {}};
    if (spec.type == PartParameterType::kInteger && value != std::floor(value))
      return ParameterFailure{ParameterError::kOutOfRange, spec.name, {}};
    if (spec.type == PartParameterType::kBoolean && value != 0.0 &&
        value != 1.0)
      return ParameterFailure{ParameterError::kOutOfRange, spec.name, {}};
    if (spec.minimum && value < *spec.minimum)
      return ParameterFailure{ParameterError::kOutOfRange, spec.name, {}};
    if (spec.maximum && value > *spec.maximum)
      return ParameterFailure{ParameterError::kOutOfRange, spec.name, {}};
  }
  return std::nullopt;
}

std::variant<double, ParameterFailure> evaluate_expression(
    std::string_view expression, const ParameterValues& values) {
  const auto text = trim(expression);
  if (text.empty()) return failure(ParameterError::kEmptyExpression);
  if (expression.size() > kParameterMaxExpressionLength)
    return failure(ParameterError::kLimit);
  return Parser(text, values).parse();
}

Length::Length(double millimetres) : value_(millimetres) {}

Length::Length(std::string expression) : value_(std::move(expression)) {}

Length Length::from_text(std::string_view text) {
  const auto literal = trim(text);
  if (literal.empty()) return Length(std::string());
  double value = 0;
  const auto [end, error] =
      std::from_chars(literal.data(), literal.data() + literal.size(), value);
  if (error == std::errc() && end == literal.data() + literal.size() &&
      std::isfinite(value))
    return Length(value);
  return Length(std::string(literal));
}

bool Length::is_expression() const {
  return std::holds_alternative<std::string>(value_);
}

double Length::millimetres() const {
  const auto* literal = std::get_if<double>(&value_);
  return literal ? *literal : 0;
}

const std::string& Length::expression() const {
  const auto* expression_text = std::get_if<std::string>(&value_);
  static const std::string empty;
  return expression_text ? *expression_text : empty;
}

std::variant<double, ParameterFailure> Length::resolve(
    const ParameterValues& values) const {
  if (const auto* literal = std::get_if<double>(&value_)) return *literal;
  return evaluate_expression(std::get<std::string>(value_), values);
}

}  // namespace sketchcad
