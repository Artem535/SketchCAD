#include "sketchcad/script_model.h"

#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <optional>
#include <string>
#include <sstream>
#include <utility>
#include <variant>
#include <vector>

namespace sketchcad {
namespace {

enum class TokenKind {
  kNumber,
  kIdentifier,
  kLParen,
  kRParen,
  kLBracket,
  kRBracket,
  kLBrace,
  kRBrace,
  kComma,
  kSemicolon,
  kAssign,
  kString,
  kPlus,
  kMinus,
  kStar,
  kSlash,
  kEnd,
};

struct Token {
  TokenKind kind = TokenKind::kEnd;
  double number = 0;
  std::string text;
  int line = 1;
  std::size_t begin = 0;
  std::size_t end = 0;
};

struct LexFailure {
  int line = 1;
  std::string message;
};

bool identifier_start(char c) {
  return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

bool identifier_char(char c) {
  return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

std::variant<std::vector<Token>, LexFailure> lex(std::string_view code) {
  if (code.size() > kScriptMaxBytes)
    return LexFailure{1, "line 1: script is too long"};
  std::vector<Token> tokens;
  std::size_t position = 0;
  int line = 1;
  const auto failure = [&](const std::string& message) {
    return LexFailure{line, "line " + std::to_string(line) + ": " + message};
  };
  while (position < code.size()) {
    if (tokens.size() > kScriptMaxTokens)
      return failure("token limit exceeded");
    const char token = code[position];
    if (token == '\n') {
      ++line;
      ++position;
      continue;
    }
    if (token == ' ' || token == '\t' || token == '\r' || token == '\f' ||
        token == '\v') {
      ++position;
      continue;
    }
    if (token == '/' && position + 1 < code.size() &&
        code[position + 1] == '/') {
      while (position < code.size() && code[position] != '\n') ++position;
      continue;
    }
    if (token == '"') {
      const std::size_t begin = position;
      ++position;
      std::string text;
      while (position < code.size() && code[position] != '"') {
        const char current = code[position];
        if (current == '\n')
          return failure("unterminated string");
        if (current == '\\' && position + 1 < code.size()) {
          ++position;
          const char escaped = code[position];
          text += escaped == 'n' ? '\n' : escaped == 't' ? '\t' : escaped;
          ++position;
          continue;
        }
        text += current;
        ++position;
      }
      if (position >= code.size())
        return failure("unterminated string");
      ++position;
      tokens.push_back({TokenKind::kString, 0, std::move(text), line, begin, position});
      continue;
    }
    if (token == '/' && position + 1 < code.size() &&
        code[position + 1] == '*') {
      position += 2;
      while (position + 1 < code.size() &&
             !(code[position] == '*' && code[position + 1] == '/')) {
        if (code[position] == '\n') ++line;
        ++position;
      }
      if (position + 1 >= code.size())
        return failure("unterminated block comment");
      position += 2;
      continue;
    }
    if (std::isdigit(static_cast<unsigned char>(token)) ||
        (token == '.' && position + 1 < code.size() &&
         std::isdigit(static_cast<unsigned char>(code[position + 1])))) {
      const std::size_t begin = position;
      bool seen_point = false;
      while (position < code.size()) {
        const char digit = code[position];
        if (std::isdigit(static_cast<unsigned char>(digit))) {
          ++position;
        } else if (digit == '.' && !seen_point) {
          seen_point = true;
          ++position;
        } else {
          break;
        }
      }
      if (position < code.size() &&
          (code[position] == 'e' || code[position] == 'E')) {
        const std::size_t save = position;
        ++position;
        if (position < code.size() &&
            (code[position] == '+' || code[position] == '-'))
          ++position;
        const std::size_t digits = position;
        while (position < code.size() &&
               std::isdigit(static_cast<unsigned char>(code[position])))
          ++position;
        if (position == digits) position = save;
      }
      const std::string text(code.substr(begin, position - begin));
      double value = 0;
      char* end = nullptr;
      value = std::strtod(text.c_str(), &end);
      if (end != text.c_str() + text.size() || !std::isfinite(value))
        return failure("invalid number '" + text + "'");
      tokens.push_back({TokenKind::kNumber, value, {}, line, begin, position});
      continue;
    }
    if (identifier_start(token) || token == '$') {
      const std::size_t begin = position;
      if (token == '$') {
        ++position;
        if (position >= code.size() || !identifier_char(code[position]))
          return failure("expected a name after '$'");
      }
      ++position;
      while (position < code.size() && identifier_char(code[position]))
        ++position;
      tokens.push_back({TokenKind::kIdentifier, 0,
                        std::string(code.substr(begin, position - begin)),
                        line, begin, position});
      continue;
    }
    TokenKind kind = TokenKind::kEnd;
    switch (token) {
      case '(': kind = TokenKind::kLParen; break;
      case ')': kind = TokenKind::kRParen; break;
      case '[': kind = TokenKind::kLBracket; break;
      case ']': kind = TokenKind::kRBracket; break;
      case '{': kind = TokenKind::kLBrace; break;
      case '}': kind = TokenKind::kRBrace; break;
      case ',': kind = TokenKind::kComma; break;
      case ';': kind = TokenKind::kSemicolon; break;
      case '=': kind = TokenKind::kAssign; break;
      case '+': kind = TokenKind::kPlus; break;
      case '-': kind = TokenKind::kMinus; break;
      case '*': kind = TokenKind::kStar; break;
      case '/': kind = TokenKind::kSlash; break;
      default:
        return failure(std::string("unexpected character '") + token + "'");
    }
    tokens.push_back({kind, 0, {}, line, position, position + 1});
    ++position;
  }
  tokens.push_back({TokenKind::kEnd, 0, {}, line, code.size(), code.size()});
  return tokens;
}

using Value = std::variant<double, ScriptVector, std::string,
                             std::vector<ScriptVector>>;

struct Argument {
  std::string name;
  Value value;
};

class Parser {
 public:
  Parser(std::vector<Token> tokens, std::string_view source)
      : tokens_(std::move(tokens)), source_(source) {}

  std::variant<ScriptProgram, ScriptFailure> run() {
    ScriptProgram program;
    Environment environment;
    if (!statements(environment, program.roots, 0, false, true))
      return failure();
    program.parameters = parameters_;
    return program;
  }

 private:
  using Environment = std::map<std::string, Value>;

  struct Module {
    std::size_t begin = 0;
    std::size_t end = 0;
  };

  bool failed() const { return failure_.has_value(); }

  ScriptFailure failure() const {
    return failure_.value_or(ScriptFailure{1, "line 1: script is empty"});
  }

  const Token& peek(std::size_t offset = 0) const {
    const std::size_t index = position_ + offset;
    return tokens_[index < tokens_.size() ? index : tokens_.size() - 1];
  }

  bool at(TokenKind kind) const { return peek().kind == kind; }

  bool fail(const std::string& message) {
    return fail_at(peek().line, message);
  }

  bool fail_at(int line, const std::string& message) {
    if (!failure_) {
      failure_ = ScriptFailure{
          line, "line " + std::to_string(line) + ": " + message};
    }
    return false;
  }

  bool append(std::vector<ScriptNode>& out, ScriptNode node) {
    if (++nodes_ > kScriptMaxNodes) return fail("node limit exceeded");
    out.push_back(std::move(node));
    return true;
  }

  bool statements(Environment& environment, std::vector<ScriptNode>& out,
                  int depth, bool stop_at_brace, bool top_level = false) {
    while (!failed() && !at(TokenKind::kEnd) &&
           !(stop_at_brace && at(TokenKind::kRBrace))) {
      if (at(TokenKind::kSemicolon)) {
        ++position_;
        continue;
      }
      if (!statement(environment, out, depth, top_level)) return false;
    }
    return !failed();
  }

  bool statement(Environment& environment, std::vector<ScriptNode>& out,
                 int depth, bool top_level = false) {
    const Token& token = peek();
    if (token.kind == TokenKind::kSemicolon) {
      ++position_;
      return true;
    }
    if (token.kind == TokenKind::kLBrace) {
      std::vector<ScriptNode> children;
      if (!block_nodes(environment, children, depth)) return false;
      if (children.empty()) return true;
      if (children.size() == 1) return append(out, std::move(children.front()));
      ScriptNode group;
      group.kind = ScriptNode::Kind::kUnion;
      group.children = std::move(children);
      return append(out, std::move(group));
    }
    if (token.kind == TokenKind::kIdentifier) {
      if (token.text == "module") return module_declaration();
      if (token.text == "for") return for_loop(environment, out, depth);
      if (peek(1).kind == TokenKind::kAssign)
        return assignment(environment, top_level);
      if (peek(1).kind == TokenKind::kLParen)
        return call(environment, out, depth);
      return fail("unexpected identifier '" + token.text + "'");
    }
    return fail("unexpected token");
  }

  bool for_loop(Environment& environment, std::vector<ScriptNode>& out,
                int depth) {
    const int line = peek().line;
    if (depth + 1 > kScriptMaxDepth)
      return fail_at(line, "loop nesting is too deep");
    ++position_;
    if (!at(TokenKind::kLParen)) return fail_at(line, "for needs '('");
    ++position_;
    if (!at(TokenKind::kIdentifier)) return fail_at(line, "for needs a name");
    const std::string name = peek().text;
    ++position_;
    if (!at(TokenKind::kAssign)) return fail_at(line, "for needs '='");
    ++position_;
    std::vector<double> values;
    if (!parse_for_values(environment, values)) return false;
    if (!at(TokenKind::kRParen)) return fail_at(line, "for needs ')'");
    ++position_;
    if (values.empty()) return fail_at(line, "for needs a non-empty list");
    if (values.size() > kScriptMaxLoopValues)
      return fail_at(line, "for list is too long");
    const std::size_t child_begin = position_;
    std::size_t child_end = child_begin;
    for (std::size_t index = 0; index < values.size(); ++index) {
      position_ = child_begin;
      Environment scope = environment;
      scope[name] = values[index];
      if (at(TokenKind::kLBrace)) {
        if (!block_nodes(scope, out, depth + 1)) return false;
      } else {
        if (!statement(scope, out, depth + 1)) return false;
      }
      if (index == 0) child_end = position_;
    }
    position_ = child_end;
    return true;
  }

  bool parse_for_values(Environment& environment,
                        std::vector<double>& values) {
    if (!at(TokenKind::kLBracket))
      return fail("for needs [value, ...]");
    ++position_;
    if (at(TokenKind::kRBracket))
      return fail("for needs a non-empty list");
    while (true) {
      double value = 0;
      if (!parse_expression(environment, value)) return false;
      values.push_back(value);
      if (!at(TokenKind::kComma)) break;
      ++position_;
    }
    if (!at(TokenKind::kRBracket))
      return fail("for list needs ']'");
    ++position_;
    return true;
  }

  bool module_declaration() {
    const int line = peek().line;
    ++position_;
    if (!at(TokenKind::kIdentifier)) return fail("module needs a name");
    const std::string name = peek().text;
    ++position_;
    if (!at(TokenKind::kLParen)) return fail("module needs '()'");
    ++position_;
    if (!at(TokenKind::kRParen))
      return fail("module parameters are not supported");
    ++position_;
    if (!at(TokenKind::kLBrace)) return fail("module needs a body");
    if (modules_.count(name))
      return fail("duplicate module '" + name + "'");
    if (modules_.size() >= kScriptMaxModules)
      return fail("too many modules");
    const std::size_t open = position_;
    int nesting = 0;
    std::size_t close = open;
    for (; close < tokens_.size(); ++close) {
      if (tokens_[close].kind == TokenKind::kLBrace) {
        ++nesting;
      } else if (tokens_[close].kind == TokenKind::kRBrace) {
        --nesting;
        if (nesting == 0) break;
      }
    }
    if (close >= tokens_.size())
      return fail_at(line, "unterminated module body");
    modules_[name] = Module{open + 1, close};
    position_ = close + 1;
    return true;
  }

  bool assignment(Environment& environment, bool record = false) {
    const std::string name = peek().text;
    position_ += 2;
    const std::size_t first = position_;
    Value value;
    if (!parse_value(environment, value)) return false;
    if (!at(TokenKind::kSemicolon)) return fail("expected ';'");
    if (record && std::holds_alternative<double>(value)) {
      const Token& first_token = tokens_[first];
      const Token& last_token = tokens_[position_ - 1];
      ScriptParameter parameter;
      parameter.name = name;
      parameter.value = std::get<double>(value);
      parameter.expression = std::string(
          source_.substr(first_token.begin,
                         last_token.end - first_token.begin));
      parameter.begin = first_token.begin;
      parameter.end = last_token.end;
      bool replaced = false;
      for (auto& existing : parameters_) {
        if (existing.name != name) continue;
        existing = parameter;
        replaced = true;
        break;
      }
      if (!replaced) parameters_.push_back(std::move(parameter));
    }
    ++position_;
    environment[name] = std::move(value);
    return true;
  }

  bool block_nodes(Environment& environment, std::vector<ScriptNode>& out,
                   int depth) {
    if (!at(TokenKind::kLBrace)) return fail("expected '{'");
    ++position_;
    Environment scope = environment;
    if (!statements(scope, out, depth, true)) return false;
    if (!at(TokenKind::kRBrace)) return fail("unterminated block");
    ++position_;
    return true;
  }

  bool call(Environment& environment, std::vector<ScriptNode>& out,
            int depth) {
    const int line = peek().line;
    const std::string name = peek().text;
    position_ += 2;
    std::vector<Argument> arguments;
    if (!at(TokenKind::kRParen)) {
      while (true) {
        if (at(TokenKind::kIdentifier) &&
            peek(1).kind == TokenKind::kAssign) {
          std::string argument_name = peek().text;
          position_ += 2;
          Value value;
          if (!parse_value(environment, value)) return false;
          arguments.push_back({std::move(argument_name), std::move(value)});
        } else {
          Value value;
          if (!parse_value(environment, value)) return false;
          arguments.push_back({{}, std::move(value)});
        }
        if (at(TokenKind::kComma)) {
          ++position_;
          continue;
        }
        break;
      }
    }
    if (!at(TokenKind::kRParen)) return fail("expected ')'");
    ++position_;
    std::vector<ScriptNode> child;
    if (at(TokenKind::kSemicolon)) {
      ++position_;
    } else if (at(TokenKind::kLBrace)) {
      if (!block_nodes(environment, child, depth)) return false;
    } else {
      if (!statement(environment, child, depth)) return false;
    }
    return dispatch(name, line, arguments, child, environment, out, depth);
  }

  bool dispatch(const std::string& name, int line,
                const std::vector<Argument>& arguments,
                std::vector<ScriptNode>& child, Environment& environment,
                std::vector<ScriptNode>& out, int depth) {
    if (name == "cube") {
      if (!child.empty()) return fail_at(line, "cube takes no child");
      if (arguments.size() != 1)
        return fail_at(line, "cube needs [x, y, z]");
      ScriptVector size;
      if (!as_vector(arguments.front().value, size))
        return fail_at(line, "cube needs [x, y, z]");
      if (!positive(size.x) || !positive(size.y) || !positive(size.z))
        return fail_at(line, "cube size must be positive");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kBox;
      node.size = size;
      return append(out, std::move(node));
    }
    if (name == "cylinder") {
      if (!child.empty()) return fail_at(line, "cylinder takes no child");
      bool centered = false;
      for (const auto& argument : arguments) {
        if (!argument.name.empty() && argument.name.front() == '$') continue;
        if (argument.name == "h" || argument.name == "d" ||
            argument.name == "r")
          continue;
        if (argument.name == "center") {
          double value = 0;
          if (!as_scalar(argument.value, value))
            return fail_at(line, "'center' must be a number");
          centered = value != 0;
          continue;
        }
        if (argument.name.empty())
          return fail_at(line, "cylinder needs named arguments");
        return fail_at(line, "unknown cylinder argument '" + argument.name +
                                 "'");
      }
      const double height = named_scalar(arguments, "h", line);
      if (failed()) return false;
      const bool has_diameter = named_present(arguments, "d");
      const bool has_radius = named_present(arguments, "r");
      if (has_diameter == has_radius)
        return fail_at(line, "cylinder needs h and exactly one of d or r");
      const double extent =
          named_scalar(arguments, has_diameter ? "d" : "r", line);
      if (failed()) return false;
      if (!positive(height) || !positive(extent))
        return fail_at(line, "cylinder dimensions must be positive");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kCylinder;
      node.height = height;
      node.radius = has_diameter ? extent / 2 : extent;
      node.centered = centered;
      return append(out, std::move(node));
    }
    if (name == "polygon") {
      if (!child.empty()) return fail_at(line, "polygon takes no child");
      if (arguments.size() != 1)
        return fail_at(line, "polygon needs [[x, y], ...]");
      const auto& argument = arguments.front();
      if (!argument.name.empty() && argument.name != "points")
        return fail_at(line, "unknown polygon argument '" + argument.name +
                                 "'");
      std::vector<ScriptVector> points;
      if (!as_points(argument.value, points))
        return fail_at(line, "polygon needs [[x, y], ...]");
      if (points.size() < 3)
        return fail_at(line, "polygon needs at least three points");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kPolygon;
      node.points = std::move(points);
      return append(out, std::move(node));
    }
    if (name == "square") {
      if (!child.empty()) return fail_at(line, "square takes no child");
      ScriptVector size;
      bool have_size = false;
      bool centered = false;
      for (const auto& argument : arguments) {
        if (!argument.name.empty() && argument.name.front() == '$') continue;
        if (argument.name == "center") {
          double value = 0;
          if (!as_scalar(argument.value, value))
            return fail_at(line, "'center' must be a number");
          centered = value != 0;
          continue;
        }
        if (argument.name == "size" || argument.name.empty()) {
          if (have_size) return fail_at(line, "square needs one size");
          if (!as_size(argument.value, size))
            return fail_at(line, "square size must be a number or [x, y]");
          have_size = true;
          continue;
        }
        return fail_at(line, "unknown square argument '" + argument.name +
                                 "'");
      }
      if (!have_size) return fail_at(line, "square needs size");
      if (!positive(size.x) || !positive(size.y) || size.z != 0)
        return fail_at(line, "square size must be a positive [x, y]");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kSquare2D;
      node.size = size;
      node.centered = centered;
      return append(out, std::move(node));
    }
    if (name == "circle") {
      if (!child.empty()) return fail_at(line, "circle takes no child");
      double extent = 0;
      bool have_extent = false;
      bool diameter = false;
      for (const auto& argument : arguments) {
        if (!argument.name.empty() && argument.name.front() == '$') continue;
        if (argument.name.empty() || argument.name == "r" ||
            argument.name == "d") {
          if (have_extent)
            return fail_at(line, "circle needs exactly one of r or d");
          if (!as_scalar(argument.value, extent))
            return fail_at(line, "circle radius or diameter must be a number");
          diameter = argument.name == "d";
          have_extent = true;
          continue;
        }
        return fail_at(line, "unknown circle argument '" + argument.name +
                                 "'");
      }
      if (!have_extent)
        return fail_at(line, "circle needs exactly one of r or d");
      if (!positive(extent))
        return fail_at(line, "circle radius or diameter must be positive");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kCircle2D;
      node.radius = diameter ? extent / 2.0 : extent;
      return append(out, std::move(node));
    }
    if (name == "linear_extrude") {
      double height = 0;
      bool have_height = false;
      bool centered = false;
      double scale = 1.0;
      bool have_scale = false;
      for (const auto& argument : arguments) {
        if (!argument.name.empty() && argument.name.front() == '$') continue;
        if (argument.name.empty() || argument.name == "height") {
          if (have_height)
            return fail_at(line, "linear_extrude needs one height");
          if (!as_scalar(argument.value, height))
            return fail_at(line, "linear_extrude height must be a number");
          have_height = true;
          continue;
        }
        if (argument.name == "center") {
          double value = 0;
          if (!as_scalar(argument.value, value))
            return fail_at(line, "'center' must be a number");
          centered = value != 0;
          continue;
        }
        if (argument.name == "scale") {
          if (have_scale || !as_scalar(argument.value, scale) ||
              !positive(scale))
            return fail_at(line, "linear_extrude scale must be positive");
          have_scale = true;
          continue;
        }
        if (argument.name == "convexity") continue;
        return fail_at(line, "unknown linear_extrude argument '" +
                                 argument.name + "'");
      }
      if (!have_height || !positive(height))
        return fail_at(line, "linear_extrude height must be positive");
      if (child.empty())
        return fail_at(line, "linear_extrude needs a child");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kLinearExtrude;
      node.height = height;
      node.centered = centered;
      node.scale = scale;
      node.children = std::move(child);
      return append(out, std::move(node));
    }
    if (name == "rotate_extrude") {
      double angle = 360.0;
      bool have_angle = false;
      for (const auto& argument : arguments) {
        if (!argument.name.empty() && argument.name.front() == '$') continue;
        if (argument.name.empty() || argument.name == "angle") {
          if (have_angle)
            return fail_at(line, "rotate_extrude needs one angle");
          if (!as_scalar(argument.value, angle))
            return fail_at(line, "rotate_extrude angle must be a number");
          have_angle = true;
          continue;
        }
        if (argument.name == "convexity") continue;
        return fail_at(line, "unknown rotate_extrude argument '" +
                                 argument.name + "'");
      }
      if (!(angle > 0) || angle > 360)
        return fail_at(line, "rotate_extrude angle must be in (0, 360]");
      if (child.empty())
        return fail_at(line, "rotate_extrude needs a child");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kRotateExtrude;
      node.angle = angle;
      node.children = std::move(child);
      return append(out, std::move(node));
    }
    if (name == "chamfer") {
      double distance = 0;
      bool have_distance = false;
      for (const auto& argument : arguments) {
        if (!argument.name.empty() && argument.name.front() == '$') continue;
        if (argument.name.empty() || argument.name == "distance") {
          if (have_distance)
            return fail_at(line, "chamfer needs one distance");
          if (!as_scalar(argument.value, distance))
            return fail_at(line, "chamfer distance must be a number");
          have_distance = true;
          continue;
        }
        return fail_at(line, "unknown chamfer argument '" + argument.name +
                                 "'");
      }
      if (!have_distance)
        return fail_at(line, "chamfer needs a distance");
      if (!positive(distance))
        return fail_at(line, "chamfer distance must be positive");
      if (child.empty()) return fail_at(line, "chamfer needs a child");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kChamfer;
      node.distance = distance;
      node.children = std::move(child);
      return append(out, std::move(node));
    }
    if (name == "fillet") {
      double radius = 0;
      bool have_radius = false;
      for (const auto& argument : arguments) {
        if (!argument.name.empty() && argument.name.front() == '$') continue;
        if (argument.name.empty() || argument.name == "radius") {
          if (have_radius) return fail_at(line, "fillet needs one radius");
          if (!as_scalar(argument.value, radius))
            return fail_at(line, "fillet radius must be a number");
          have_radius = true;
          continue;
        }
        return fail_at(line, "unknown fillet argument '" + argument.name +
                                 "'");
      }
      if (!have_radius) return fail_at(line, "fillet needs a radius");
      if (!positive(radius))
        return fail_at(line, "fillet radius must be positive");
      if (child.empty()) return fail_at(line, "fillet needs a child");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kFillet;
      node.radius = radius;
      node.children = std::move(child);
      return append(out, std::move(node));
    }
    if (name == "shell") {
      double thickness = 0;
      bool have_thickness = false;
      std::string opening = "top";
      bool have_opening = false;
      for (const auto& argument : arguments) {
        if (!argument.name.empty() && argument.name.front() == '$') continue;
        if (argument.name.empty()) {
          if (const auto* text = std::get_if<std::string>(&argument.value)) {
            if (have_opening)
              return fail_at(line, "shell needs one opening");
            opening = *text;
            have_opening = true;
            continue;
          }
          if (have_thickness)
            return fail_at(line, "shell needs one thickness");
          if (!as_scalar(argument.value, thickness))
            return fail_at(line, "shell thickness must be a number");
          have_thickness = true;
          continue;
        }
        if (argument.name == "thickness") {
          if (have_thickness)
            return fail_at(line, "shell needs one thickness");
          if (!as_scalar(argument.value, thickness))
            return fail_at(line, "shell thickness must be a number");
          have_thickness = true;
          continue;
        }
        if (argument.name == "opening") {
          if (have_opening)
            return fail_at(line, "shell needs one opening");
          const auto* text = std::get_if<std::string>(&argument.value);
          if (!text)
            return fail_at(line, "shell opening must be a string");
          opening = *text;
          have_opening = true;
          continue;
        }
        return fail_at(line, "unknown shell argument '" + argument.name + "'");
      }
      if (!have_thickness)
        return fail_at(line, "shell needs a thickness");
      if (!positive(thickness))
        return fail_at(line, "shell thickness must be positive");
      if (opening != "top" && opening != "bottom" && opening != "front" &&
          opening != "back" && opening != "right" && opening != "left")
        return fail_at(line, "shell opening must be top, bottom, front, back, "
                             "right or left");
      if (child.empty()) return fail_at(line, "shell needs a child");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kShell;
      node.thickness = thickness;
      node.opening = opening;
      node.children = std::move(child);
      return append(out, std::move(node));
    }
    if (name == "mirror") {
      ScriptVector normal;
      bool have_normal = false;
      for (const auto& argument : arguments) {
        if (!argument.name.empty() && argument.name.front() == '$') continue;
        if (!argument.name.empty())
          return fail_at(line, "unknown mirror argument '" + argument.name +
                                   "'");
        if (have_normal) return fail_at(line, "mirror needs one normal");
        if (!as_vector(argument.value, normal))
          return fail_at(line, "mirror needs [x, y, z]");
        have_normal = true;
      }
      if (!have_normal) return fail_at(line, "mirror needs [x, y, z]");
      if (!std::isfinite(normal.x) || !std::isfinite(normal.y) ||
          !std::isfinite(normal.z))
        return fail_at(line, "mirror normal must be finite");
      if (normal.x * normal.x + normal.y * normal.y + normal.z * normal.z <= 0)
        return fail_at(line, "mirror normal must be non-zero");
      if (child.empty()) return fail_at(line, "mirror needs a child");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kMirror;
      node.normal = normal;
      node.children = std::move(child);
      return append(out, std::move(node));
    }
    if (name == "rotate") {
      if (arguments.size() != 1)
        return fail_at(line, "rotate needs [x, y, z]");
      ScriptVector angles;
      if (!as_vector(arguments.front().value, angles))
        return fail_at(line, "rotate needs [x, y, z]");
      if (!std::isfinite(angles.x) || !std::isfinite(angles.y) ||
          !std::isfinite(angles.z))
        return fail_at(line, "rotate angles must be finite");
      if (child.empty()) return fail_at(line, "rotate needs a child");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kRotate;
      node.angles = angles;
      node.children = std::move(child);
      return append(out, std::move(node));
    }
    if (name == "translate") {
      if (arguments.size() != 1)
        return fail_at(line, "translate needs [x, y, z]");
      ScriptVector offset;
      if (!as_vector(arguments.front().value, offset))
        return fail_at(line, "translate needs [x, y, z]");
      if (child.empty()) return fail_at(line, "translate needs a child");
      ScriptNode node;
      node.kind = ScriptNode::Kind::kTranslate;
      node.offset = offset;
      node.children = std::move(child);
      return append(out, std::move(node));
    }
    if (name == "color") {
      // Colours are a visualization attribute; the child geometry is kept.
      if (arguments.size() > 1)
        return fail_at(line, "color takes at most one argument");
      if (child.empty()) return fail_at(line, "color needs a child");
      for (auto& node : child) append(out, std::move(node));
      return true;
    }
    if (name == "difference" || name == "union") {
      if (!arguments.empty())
        return fail_at(line, name + " takes no arguments");
      if (child.empty()) return fail_at(line, name + " needs a child");
      if (child.size() == 1) return append(out, std::move(child.front()));
      ScriptNode node;
      node.kind = name == "difference" ? ScriptNode::Kind::kDifference
                                       : ScriptNode::Kind::kUnion;
      node.children = std::move(child);
      return append(out, std::move(node));
    }
    const auto module = modules_.find(name);
    if (module == modules_.end())
      return fail_at(line, "unknown module or function '" + name + "'");
    if (!arguments.empty())
      return fail_at(line, "module parameters are not supported");
    if (!child.empty())
      return fail_at(line, "module calls do not take a child block");
    if (depth + 1 > kScriptMaxDepth)
      return fail_at(line, "module call depth exceeded");
    Environment scope = environment;
    const std::size_t saved = position_;
    position_ = module->second.begin;
    std::vector<ScriptNode> nodes;
    if (!statements(scope, nodes, depth + 1, true)) return false;
    position_ = saved;
    for (auto& node : nodes)
      if (!append(out, std::move(node))) return false;
    return true;
  }

  static bool positive(double value) {
    return std::isfinite(value) && value > 0;
  }

  static bool as_vector(const Value& value, ScriptVector& out) {
    if (const auto* vector = std::get_if<ScriptVector>(&value)) {
      out = *vector;
      return true;
    }
    return false;
  }

  static bool as_points(const Value& value,
                        std::vector<ScriptVector>& out) {
    if (const auto* points = std::get_if<std::vector<ScriptVector>>(&value)) {
      out = *points;
      return true;
    }
    return false;
  }

  static bool as_size(const Value& value, ScriptVector& out) {
    if (const auto* vector = std::get_if<ScriptVector>(&value)) {
      out = *vector;
      return std::isfinite(out.x) && std::isfinite(out.y) &&
             std::isfinite(out.z);
    }
    if (const auto* number = std::get_if<double>(&value)) {
      out = ScriptVector{*number, *number, 0};
      return std::isfinite(*number);
    }
    return false;
  }

  static bool as_scalar(const Value& value, double& out) {
    if (const auto* number = std::get_if<double>(&value)) {
      out = *number;
      return std::isfinite(*number);
    }
    return false;
  }

  static bool named_present(const std::vector<Argument>& arguments,
                            const std::string& name) {
    for (const auto& argument : arguments)
      if (argument.name == name) return true;
    return false;
  }

  double named_scalar(const std::vector<Argument>& arguments,
                      const std::string& name, int line) {
    double value = 0;
    for (const auto& argument : arguments) {
      if (argument.name != name) continue;
      if (!as_scalar(argument.value, value)) {
        fail_at(line, "'" + name + "' must be a number");
        return 0;
      }
      return value;
    }
    fail_at(line, "missing '" + name + "'");
    return 0;
  }

  bool parse_value(Environment& environment, Value& out) {
    if (at(TokenKind::kString)) {
      out = peek().text;
      ++position_;
      return true;
    }
    if (at(TokenKind::kLBracket)) {
      if (peek(1).kind == TokenKind::kLBracket) {
        std::vector<ScriptVector> points;
        if (!parse_point_list(environment, points)) return false;
        out = std::move(points);
        return true;
      }
      ScriptVector vector;
      if (!parse_vector(environment, vector)) return false;
      out = vector;
      return true;
    }
    double number = 0;
    if (!parse_expression(environment, number)) return false;
    out = number;
    return true;
  }

  bool parse_vector(Environment& environment, ScriptVector& out) {
    ++position_;
    std::array<double, 3> components{};
    int count = 0;
    while (true) {
      if (count >= 3)
        return fail("vector needs two or three components");
      if (!parse_expression(environment,
                            components[static_cast<std::size_t>(count)]))
        return false;
      ++count;
      if (!at(TokenKind::kComma)) break;
      ++position_;
    }
    if (count < 2 || !at(TokenKind::kRBracket))
      return fail("vector needs two or three components");
    ++position_;
    out = ScriptVector{components[0], components[1], components[2]};
    return true;
  }

  bool parse_point_list(Environment& environment,
                        std::vector<ScriptVector>& out) {
    ++position_;  // outer '['
    if (at(TokenKind::kRBracket)) return fail("point list needs points");
    while (true) {
      if (!at(TokenKind::kLBracket))
        return fail("point must be [x, y] or [x, y, 0]");
      ScriptVector point;
      if (!parse_vector(environment, point)) return false;
      if (point.z != 0) return fail("point must lie in the XY plane");
      out.push_back(point);
      if (!at(TokenKind::kComma)) break;
      ++position_;
    }
    if (!at(TokenKind::kRBracket)) return fail("point list needs ']'");
    ++position_;
    return true;
  }

  bool parse_expression(Environment& environment, double& out) {
    double value = 0;
    if (!parse_term(environment, value)) return false;
    while (!failed() &&
           (at(TokenKind::kPlus) || at(TokenKind::kMinus))) {
      const bool add = at(TokenKind::kPlus);
      ++position_;
      double right = 0;
      if (!parse_term(environment, right)) return false;
      value = add ? value + right : value - right;
      if (!std::isfinite(value)) return fail("result is not finite");
    }
    out = value;
    return !failed();
  }

  bool parse_term(Environment& environment, double& out) {
    double value = 0;
    if (!parse_unary(environment, value)) return false;
    while (!failed() &&
           (at(TokenKind::kStar) || at(TokenKind::kSlash))) {
      const bool multiply = at(TokenKind::kStar);
      ++position_;
      double right = 0;
      if (!parse_unary(environment, right)) return false;
      if (!multiply && right == 0) return fail("division by zero");
      value = multiply ? value * right : value / right;
      if (!std::isfinite(value)) return fail("result is not finite");
    }
    out = value;
    return !failed();
  }

  bool parse_unary(Environment& environment, double& out) {
    if (at(TokenKind::kPlus)) {
      ++position_;
      return parse_unary(environment, out);
    }
    if (at(TokenKind::kMinus)) {
      ++position_;
      double value = 0;
      if (!parse_unary(environment, value)) return false;
      out = -value;
      return true;
    }
    return parse_primary(environment, out);
  }

  bool parse_primary(Environment& environment, double& out) {
    if (at(TokenKind::kNumber)) {
      out = peek().number;
      ++position_;
      return true;
    }
    if (at(TokenKind::kIdentifier)) {
      const std::string name = peek().text;
      ++position_;
      if (name == "true") {
        out = 1;
        return true;
      }
      if (name == "false") {
        out = 0;
        return true;
      }
      const auto found = environment.find(name);
      if (found == environment.end())
        return fail("unknown variable '" + name + "'");
      if (!as_scalar(found->second, out))
        return fail("'" + name + "' is not a number");
      return true;
    }
    if (at(TokenKind::kLParen)) {
      ++position_;
      if (!parse_expression(environment, out)) return false;
      if (!at(TokenKind::kRParen)) return fail("expected ')'");
      ++position_;
      return true;
    }
    return fail("expected a number, variable or '('");
  }

  std::vector<Token> tokens_;
  std::size_t position_ = 0;
  std::size_t nodes_ = 0;
  std::map<std::string, Module> modules_;
  std::vector<ScriptParameter> parameters_;
  std::string_view source_;
  std::optional<ScriptFailure> failure_;
};

}  // namespace

std::string script_with_parameters(std::string_view script,
                                   const std::vector<PartParameter>& parameters,
                                   const ParameterValues& values) {
  std::ostringstream out;
  out.precision(17);
  for (const auto& parameter : parameters) {
    const auto value = values.find(parameter.name);
    if (value == values.end()) continue;
    out << parameter.name << " = " << value->second << ";\n";
  }
  out << script;
  return out.str();
}

std::variant<ScriptProgram, ScriptFailure> parse_script(std::string_view code) {
  auto tokens = lex(code);
  if (auto* failure = std::get_if<LexFailure>(&tokens))
    return ScriptFailure{failure->line, failure->message};
  return Parser(std::get<std::vector<Token>>(std::move(tokens)), code).run();
}

std::optional<std::string> rewrite_script_parameter(
    std::string_view code, const std::string& name,
    std::string_view expression) {
  if (expression.empty() || expression.find_first_of(";{}\n\r") !=
                                std::string_view::npos)
    return std::nullopt;
  const auto parsed = parse_script(code);
  if (!std::holds_alternative<ScriptProgram>(parsed)) return std::nullopt;
  const auto& program = std::get<ScriptProgram>(parsed);
  for (const auto& parameter : program.parameters) {
    if (parameter.name != name) continue;
    std::string rewritten;
    rewritten.reserve(code.size() + expression.size());
    rewritten.append(code.substr(0, parameter.begin));
    rewritten.append(expression);
    rewritten.append(code.substr(parameter.end));
    if (!std::holds_alternative<ScriptProgram>(parse_script(rewritten)))
      return std::nullopt;
    return rewritten;
  }
  return std::nullopt;
}

}  // namespace sketchcad
