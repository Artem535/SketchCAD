#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace sketchcad {

// Parsed OpenSCAD-subset script; see docs/modules/ROOT/pages/script-model.adoc.
// The parser is Qt- and OCCT-free: it only produces a CSG tree.

struct ScriptFailure {
  int line = 0;
  std::string message;
};

struct ScriptVector {
  double x = 0;
  double y = 0;
  double z = 0;
  bool operator==(const ScriptVector&) const = default;
};

struct ScriptNode {
  enum class Kind {
    kBox,
    kCylinder,
    kTranslate,
    kRotate,
    kDifference,
    kUnion
  };
  Kind kind = Kind::kUnion;
  // kBox: full extents, corner at the origin.
  ScriptVector size;
  // kCylinder: base centre at the origin along +Z; `centered` shifts it by
  // -height/2 so the axis midpoint is the origin (OpenSCAD center=true).
  double height = 0;
  double radius = 0;
  bool centered = false;
  // kTranslate.
  ScriptVector offset;
  // kRotate: intrinsic XYZ degrees, applied around the origin.
  ScriptVector angles;
  std::vector<ScriptNode> children;
};

// A scalar top-level assignment (`name = expression;`). Module/block/loop
// locals, vectors and strings are not script parameters.
struct ScriptParameter {
  std::string name;
  double value = 0;
  std::string expression;
  std::size_t begin = 0;  // byte range of the right-hand side in the source
  std::size_t end = 0;
  bool operator==(const ScriptParameter&) const = default;
};

struct ScriptProgram {
  std::vector<ScriptNode> roots;
  std::vector<ScriptParameter> parameters;
};

inline constexpr std::size_t kScriptMaxBytes = 256 * 1024;
inline constexpr std::size_t kScriptMaxTokens = 100000;
inline constexpr std::size_t kScriptMaxModules = 64;
inline constexpr std::size_t kScriptMaxNodes = 10000;
inline constexpr int kScriptMaxDepth = 32;
inline constexpr std::size_t kScriptMaxLoopValues = 256;

std::variant<ScriptProgram, ScriptFailure> parse_script(std::string_view code);

// Replaces only the right-hand side of the named top-level scalar parameter.
// Returns std::nullopt when the parameter is absent, the expression is unsafe
// (semicolon/newline/braces) or the resulting script no longer parses.
std::optional<std::string> rewrite_script_parameter(
    std::string_view code, const std::string& name,
    std::string_view expression);

}  // namespace sketchcad
