#include "sketchcad/assembly_solver.h"

#include <ceres/ceres.h>

#include <Eigen/SVD>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace sketchcad {
namespace {
constexpr double kAssemblyLengthTolerance = 1e-6;
constexpr double kAssemblyAxisTolerance = 1e-9;
constexpr double kRankThreshold = 1e-6;
constexpr double kGrayZoneFloor = 1e-12;
constexpr double kDependencyThreshold = 1e-6;
constexpr Eigen::Index kMaxSize = 2000;

using ComponentKey = std::tuple<bool, bool, std::uint64_t>;

ComponentKey key_of(const AssemblyComponentRef& ref) {
  return {ref.mesh, ref.model, ref.id};
}

bool valid_axis(PrimitiveAxis axis) {
  return axis == PrimitiveAxis::kX || axis == PrimitiveAxis::kY ||
         axis == PrimitiveAxis::kZ;
}

int axis_index(PrimitiveAxis axis) {
  switch (axis) {
    case PrimitiveAxis::kX: return 0;
    case PrimitiveAxis::kY: return 1;
    case PrimitiveAxis::kZ: return 2;
  }
  return 2;
}

std::array<int, 2> perpendicular_indices(PrimitiveAxis axis) {
  switch (axis) {
    case PrimitiveAxis::kX: return {1, 2};
    case PrimitiveAxis::kY: return {0, 2};
    case PrimitiveAxis::kZ: return {0, 1};
  }
  return {0, 1};
}

bool valid_kind(AssemblyConstraintKind kind) {
  switch (kind) {
    case AssemblyConstraintKind::kFixed:
    case AssemblyConstraintKind::kCoincident:
    case AssemblyConstraintKind::kCoaxial:
    case AssemblyConstraintKind::kParallel:
    case AssemblyConstraintKind::kPerpendicular:
    case AssemblyConstraintKind::kDistance:
    case AssemblyConstraintKind::kAngle:
      return true;
  }
  return false;
}

bool axis_kind(AssemblyConstraintKind kind) {
  return kind == AssemblyConstraintKind::kCoaxial ||
         kind == AssemblyConstraintKind::kParallel ||
         kind == AssemblyConstraintKind::kPerpendicular ||
         kind == AssemblyConstraintKind::kAngle;
}

int residual_count(AssemblyConstraintKind kind) {
  switch (kind) {
    case AssemblyConstraintKind::kFixed: return 0;
    case AssemblyConstraintKind::kCoincident: return 3;
    case AssemblyConstraintKind::kCoaxial: return 4;
    case AssemblyConstraintKind::kParallel: return 2;
    case AssemblyConstraintKind::kPerpendicular: return 1;
    case AssemblyConstraintKind::kDistance: return 1;
    case AssemblyConstraintKind::kAngle: return 1;
  }
  return 0;
}

bool residual_is_length(const AssemblyConstraint& constraint, int index) {
  if (constraint.kind == AssemblyConstraintKind::kCoaxial) return index >= 2;
  if (constraint.kind == AssemblyConstraintKind::kDistance) return true;
  if (constraint.kind == AssemblyConstraintKind::kCoincident) {
    if (constraint.first_reference.kind == AssemblyReferenceKind::kPlane)
      return index >= 2;
    return true;
  }
  return false;
}

bool residual_ok(const AssemblyConstraint& constraint, int index,
                 double value) {
  const double tolerance = residual_is_length(constraint, index)
                               ? kAssemblyLengthTolerance
                               : kAssemblyAxisTolerance;
  return std::isfinite(value) && std::abs(value) <= tolerance;
}

bool finite_frame(const AssemblyFrame& frame) {
  for (const double value : frame.center)
    if (!std::isfinite(value)) return false;
  for (const double value : frame.translation)
    if (!std::isfinite(value)) return false;
  for (const double value : frame.rotation)
    if (!std::isfinite(value)) return false;
  return true;
}

bool validate(const std::vector<AssemblyFrame>& components,
              const std::vector<AssemblyConstraint>& constraints,
              std::vector<int>& fixed,
              std::map<ComponentKey, int>& index) {
  fixed.assign(components.size(), 0);
  for (std::size_t i = 0; i < components.size(); ++i) {
    if (!components[i].component.id || !finite_frame(components[i]))
      return false;
    if (!index.emplace(key_of(components[i].component), int(i)).second)
      return false;
  }
  std::set<std::uint64_t> ids;
  for (const auto& constraint : constraints) {
    if (!constraint.id || !ids.insert(constraint.id).second ||
        !valid_kind(constraint.kind))
      return false;
    const auto first = index.find(key_of(constraint.first));
    if (first == index.end()) return false;
    if (constraint.kind == AssemblyConstraintKind::kFixed) {
      fixed[first->second] = 1;
      continue;
    }
    const auto second = index.find(key_of(constraint.second));
    if (second == index.end() || constraint.first == constraint.second)
      return false;
    if (axis_kind(constraint.kind) &&
        (!valid_axis(constraint.first_axis) ||
         !valid_axis(constraint.second_axis)))
      return false;
    if (!valid_assembly_reference_pair(constraint)) return false;
    if (constraint.kind == AssemblyConstraintKind::kDistance &&
        (!std::isfinite(constraint.value) || constraint.value <= 0))
      return false;
    if (constraint.kind == AssemblyConstraintKind::kAngle &&
        (!std::isfinite(constraint.value) || constraint.value < 0 ||
         constraint.value > 180))
      return false;
  }
  return true;
}

using Parameter = std::array<double, 6>;

Parameter initial_parameter(const AssemblyFrame& frame) {
  constexpr double radians = std::numbers::pi_v<double> / 180.0;
  return {frame.translation[0], frame.translation[1], frame.translation[2],
          frame.rotation[0] * radians, frame.rotation[1] * radians,
          frame.rotation[2] * radians};
}

AssemblyFrame frame_from_parameter(const AssemblyFrame& original,
                                   const Parameter& parameter) {
  constexpr double degrees = 180.0 / std::numbers::pi_v<double>;
  AssemblyFrame frame = original;
  frame.translation = {parameter[0], parameter[1], parameter[2]};
  frame.rotation = {parameter[3] * degrees, parameter[4] * degrees,
                    parameter[5] * degrees};
  return frame;
}

template <typename T>
struct Kinematics {
  std::array<T, 3> center{};
  std::array<std::array<T, 3>, 3> axes{};
};

template <typename T>
Kinematics<T> kinematics(const T* parameter,
                         const std::array<double, 3>& initial_center) {
  using std::cos;
  using std::sin;
  const T rx = parameter[3];
  const T ry = parameter[4];
  const T rz = parameter[5];
  const T cx = cos(rx), sx = sin(rx);
  const T cy = cos(ry), sy = sin(ry);
  const T cz = cos(rz), sz = sin(rz);
  // R = Rz * Ry * Rx, matching place_assembly_shape and the UI order X, then
  // Y, then Z. Columns are the rotated local axes in world coordinates.
  Kinematics<T> result;
  result.center = {T(initial_center[0]) + parameter[0],
                   T(initial_center[1]) + parameter[1],
                   T(initial_center[2]) + parameter[2]};
  result.axes[0] = {cy * cz, cy * sz, -sy};
  result.axes[1] = {sx * sy * cz - cx * sz, sx * sy * sz + cx * cz,
                    sx * cy};
  result.axes[2] = {cx * sy * cz + sx * sz, cx * sy * sz - sx * cz,
                    cx * cy};
  return result;
}

std::array<double, 3> normalized_reference(
    const std::array<double, 3>& direction) {
  const double length = std::sqrt(direction[0] * direction[0] +
                                  direction[1] * direction[1] +
                                  direction[2] * direction[2]);
  if (!(length > 1e-9)) return direction;
  return {direction[0] / length, direction[1] / length,
          direction[2] / length};
}

struct TangentBasis {
  std::array<double, 3> u{};
  std::array<double, 3> v{};
};

TangentBasis tangent_basis(const std::array<double, 3>& direction) {
  const auto n = normalized_reference(direction);
  std::array<double, 3> axis{0, 0, 1};
  if (std::abs(n[0]) <= std::abs(n[1]) && std::abs(n[0]) <= std::abs(n[2]))
    axis = {1, 0, 0};
  else if (std::abs(n[1]) <= std::abs(n[2]))
    axis = {0, 1, 0};
  const std::array<double, 3> u{
      n[1] * axis[2] - n[2] * axis[1],
      n[2] * axis[0] - n[0] * axis[2],
      n[0] * axis[1] - n[1] * axis[0]};
  const auto unit = normalized_reference(u);
  const std::array<double, 3> v{n[1] * unit[2] - n[2] * unit[1],
                                n[2] * unit[0] - n[0] * unit[2],
                                n[0] * unit[1] - n[1] * unit[0]};
  return {unit, v};
}

template <typename T>
std::array<T, 3> rotate_vector(const Kinematics<T>& k,
                               const std::array<double, 3>& local) {
  return {k.axes[0][0] * T(local[0]) + k.axes[1][0] * T(local[1]) +
              k.axes[2][0] * T(local[2]),
          k.axes[0][1] * T(local[0]) + k.axes[1][1] * T(local[1]) +
              k.axes[2][1] * T(local[2]),
          k.axes[0][2] * T(local[0]) + k.axes[1][2] * T(local[1]) +
              k.axes[2][2] * T(local[2])};
}

template <typename T>
std::array<T, 3> world_reference_point(const Kinematics<T>& k,
                                       const std::array<double, 3>& center,
                                       const std::array<double, 3>& local) {
  const std::array<double, 3> relative{local[0] - center[0],
                                       local[1] - center[1],
                                       local[2] - center[2]};
  const auto rotated = rotate_vector(k, relative);
  return {k.center[0] + rotated[0], k.center[1] + rotated[1],
          k.center[2] + rotated[2]};
}

template <typename T>
void reference_residuals(const AssemblyConstraint& constraint,
                         const Kinematics<T>& a, const Kinematics<T>& b,
                         const std::array<double, 3>& center_a,
                         const std::array<double, 3>& center_b, T* r) {
  const AssemblyReference& first = constraint.first_reference;
  const AssemblyReference& second = constraint.second_reference;
  const auto p_a = world_reference_point(a, center_a, first.point);
  const auto p_b = world_reference_point(b, center_b, second.point);
  const auto d_a =
      rotate_vector(a, normalized_reference(first.direction));
  const auto d_b =
      rotate_vector(b, normalized_reference(second.direction));
  if (constraint.kind == AssemblyConstraintKind::kCoincident) {
    if (first.kind == AssemblyReferenceKind::kPoint) {
      for (int index = 0; index < 3; ++index)
        r[index] = p_b[index] - p_a[index];
      return;
    }
    const TangentBasis local_basis = tangent_basis(first.direction);
    const auto u = rotate_vector(a, local_basis.u);
    const auto v = rotate_vector(a, local_basis.v);
    r[0] = d_b[0] * u[0] + d_b[1] * u[1] + d_b[2] * u[2];
    r[1] = d_b[0] * v[0] + d_b[1] * v[1] + d_b[2] * v[2];
    r[2] = (p_b[0] - p_a[0]) * d_a[0] +
           (p_b[1] - p_a[1]) * d_a[1] +
           (p_b[2] - p_a[2]) * d_a[2];
    return;
  }
  if (constraint.kind == AssemblyConstraintKind::kCoaxial) {
    const TangentBasis local_basis = tangent_basis(first.direction);
    const auto u = rotate_vector(a, local_basis.u);
    const auto v = rotate_vector(a, local_basis.v);
    r[0] = d_b[0] * u[0] + d_b[1] * u[1] + d_b[2] * u[2];
    r[1] = d_b[0] * v[0] + d_b[1] * v[1] + d_b[2] * v[2];
    r[2] = (p_b[0] - p_a[0]) * u[0] +
           (p_b[1] - p_a[1]) * u[1] +
           (p_b[2] - p_a[2]) * u[2];
    r[3] = (p_b[0] - p_a[0]) * v[0] +
           (p_b[1] - p_a[1]) * v[1] +
           (p_b[2] - p_a[2]) * v[2];
    return;
  }
}

template <typename T>
void constraint_residuals(const AssemblyConstraint& constraint,
                          const std::array<double, 3>& center_a,
                          const std::array<double, 3>& center_b,
                          const T* parameter_a, const T* parameter_b, T* r) {
  using std::cos;
  using std::sqrt;
  for (int index = 0; index < 4; ++index) r[index] = T(0);
  if (constraint.kind == AssemblyConstraintKind::kFixed) return;
  const Kinematics<T> a = kinematics<T>(parameter_a, center_a);
  const Kinematics<T> b = kinematics<T>(parameter_b, center_b);
  if (constraint.first_reference.kind != AssemblyReferenceKind::kNone) {
    reference_residuals<T>(constraint, a, b, center_a, center_b, r);
    return;
  }
  const std::array<T, 3> delta = {
      b.center[0] - a.center[0], b.center[1] - a.center[1],
      b.center[2] - a.center[2]};
  switch (constraint.kind) {
    case AssemblyConstraintKind::kCoincident:
      r[0] = delta[0];
      r[1] = delta[1];
      r[2] = delta[2];
      break;
    case AssemblyConstraintKind::kCoaxial:
    case AssemblyConstraintKind::kParallel:
    case AssemblyConstraintKind::kPerpendicular:
    case AssemblyConstraintKind::kAngle: {
      const int axis_a = axis_index(constraint.first_axis);
      const int axis_b = axis_index(constraint.second_axis);
      const std::array<T, 3>& u = b.axes[axis_b];
      const auto in_a = [&](const std::array<T, 3>& vector) {
        return std::array<T, 3>{
            a.axes[0][0] * vector[0] + a.axes[0][1] * vector[1] +
                a.axes[0][2] * vector[2],
            a.axes[1][0] * vector[0] + a.axes[1][1] * vector[1] +
                a.axes[1][2] * vector[2],
            a.axes[2][0] * vector[0] + a.axes[2][1] * vector[1] +
                a.axes[2][2] * vector[2]};
      };
      const std::array<T, 3> w = in_a(u);
      const std::array<int, 2> others =
          perpendicular_indices(constraint.first_axis);
      if (constraint.kind == AssemblyConstraintKind::kParallel) {
        r[0] = w[others[0]];
        r[1] = w[others[1]];
      } else if (constraint.kind == AssemblyConstraintKind::kPerpendicular) {
        r[0] = w[axis_a];
      } else if (constraint.kind == AssemblyConstraintKind::kAngle) {
        const double target =
            cos(constraint.value * std::numbers::pi_v<double> / 180.0);
        r[0] = w[axis_a] - T(target);
      } else {
        r[0] = w[others[0]];
        r[1] = w[others[1]];
        const std::array<T, 3> v = in_a(delta);
        r[2] = v[others[0]];
        r[3] = v[others[1]];
      }
      break;
    }
    case AssemblyConstraintKind::kDistance: {
      const T distance = sqrt(delta[0] * delta[0] + delta[1] * delta[1] +
                              delta[2] * delta[2]);
      r[0] = distance - T(constraint.value);
      break;
    }
    case AssemblyConstraintKind::kFixed: break;
  }
}

struct ConstraintCost {
  AssemblyConstraint constraint;
  std::array<double, 3> center_a{};
  std::array<double, 3> center_b{};

  template <typename T>
  bool operator()(const T* parameter_a, const T* parameter_b,
                  T* residuals) const {
    constraint_residuals<T>(constraint, center_a, center_b, parameter_a,
                            parameter_b, residuals);
    return true;
  }
};

struct Evaluation {
  std::vector<std::uint64_t> violated;
  double max_length_residual = 0;
  double max_axis_residual = 0;
  bool finite = true;
};

Evaluation evaluate(const std::vector<AssemblyFrame>& components,
                    const std::vector<AssemblyConstraint>& constraints,
                    const std::map<ComponentKey, int>& index,
                    const std::vector<Parameter>& parameters) {
  Evaluation result;
  for (const auto& constraint : constraints) {
    if (constraint.kind == AssemblyConstraintKind::kFixed) continue;
    const auto first = index.find(key_of(constraint.first));
    const auto second = index.find(key_of(constraint.second));
    if (first == index.end() || second == index.end()) {
      result.finite = false;
      continue;
    }
    std::array<double, 4> residual{};
    constraint_residuals<double>(constraint, components[first->second].center,
                                 components[second->second].center,
                                 parameters[first->second].data(),
                                 parameters[second->second].data(),
                                 residual.data());
    const int count = residual_count(constraint.kind);
    bool failed = false;
    for (int row = 0; row < count; ++row) {
      if (!std::isfinite(residual[row])) {
        result.finite = false;
        failed = true;
        continue;
      }
      const double magnitude = std::abs(residual[row]);
      const bool length = residual_is_length(constraint, row);
      double& maximum =
          length ? result.max_length_residual : result.max_axis_residual;
      maximum = std::max(maximum, magnitude);
      if (!residual_ok(constraint, row, residual[row])) failed = true;
    }
    if (failed) result.violated.push_back(constraint.id);
  }
  return result;
}

std::vector<std::uint64_t> sorted_unique(std::vector<std::uint64_t> ids) {
  std::sort(ids.begin(), ids.end());
  ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  return ids;
}

AssemblyDiagnosis unknown_diagnosis(AssemblyDiagnosis d) {
  d.status = AssemblyDiagnosisStatus::kUnknown;
  d.dof.reset();
  d.rank.reset();
  d.violated.clear();
  d.dependent.clear();
  return d;
}

bool solve_ceres(const std::vector<AssemblyFrame>& components,
                 const std::vector<AssemblyConstraint>& constraints,
                 const std::map<ComponentKey, int>& index,
                 const std::vector<int>& fixed,
                 std::vector<Parameter>& parameters) {
  std::vector<bool> used(components.size(), false);
  for (const auto& constraint : constraints) {
    if (constraint.kind == AssemblyConstraintKind::kFixed) continue;
    const int first = index.at(key_of(constraint.first));
    const int second = index.at(key_of(constraint.second));
    if (fixed[first] && fixed[second]) continue;
    used[first] = true;
    used[second] = true;
  }
  ceres::Problem problem;
  for (std::size_t i = 0; i < components.size(); ++i)
    if (used[i]) problem.AddParameterBlock(parameters[i].data(), 6);
  for (const auto& constraint : constraints) {
    if (constraint.kind == AssemblyConstraintKind::kFixed) continue;
    const int first = index.at(key_of(constraint.first));
    const int second = index.at(key_of(constraint.second));
    if (fixed[first] && fixed[second]) continue;
    ConstraintCost cost;
    cost.constraint = constraint;
    cost.center_a = components[first].center;
    cost.center_b = components[second].center;
    auto* function = new ceres::AutoDiffCostFunction<ConstraintCost, 4, 6, 6>(
        new ConstraintCost(cost));
    problem.AddResidualBlock(function, nullptr, parameters[first].data(),
                             parameters[second].data());
  }
  for (std::size_t i = 0; i < components.size(); ++i)
    if (used[i] && fixed[i])
      problem.SetParameterBlockConstant(parameters[i].data());

  ceres::Solver::Options options;
  options.linear_solver_type = ceres::DENSE_QR;
  options.max_num_iterations = 200;
  options.function_tolerance = 1e-12;
  options.gradient_tolerance = 1e-14;
  options.parameter_tolerance = 1e-12;
  options.minimizer_progress_to_stdout = false;
  options.num_threads = 1;
  ceres::Solver::Summary summary;
  ceres::Solve(options, &problem, &summary);
  for (const auto& parameter : parameters)
    for (const double value : parameter)
      if (!std::isfinite(value)) return false;
  return true;
}

}  // namespace

AssemblySolveResult solve_assembly(
    const std::vector<AssemblyFrame>& components,
    const std::vector<AssemblyConstraint>& constraints) {
  AssemblySolveResult result;
  std::vector<int> fixed;
  std::map<ComponentKey, int> index;
  if (!validate(components, constraints, fixed, index)) {
    result.status = AssemblySolveStatus::kInvalidInput;
    return result;
  }
  if (constraints.empty()) {
    result.status = AssemblySolveStatus::kSolved;
    result.components = components;
    return result;
  }
  std::vector<Parameter> parameters;
  parameters.reserve(components.size());
  for (const auto& component : components)
    parameters.push_back(initial_parameter(component));
  const auto before = evaluate(components, constraints, index, parameters);
  if (!before.finite) {
    result.status = AssemblySolveStatus::kNumericalFailure;
    return result;
  }
  if (before.violated.empty()) {
    result.status = AssemblySolveStatus::kSolved;
    result.components = components;
    result.max_length_residual = before.max_length_residual;
    result.max_axis_residual = before.max_axis_residual;
    return result;
  }
  // The dot-product angle/perpendicular residual has a zero derivative while
  // the two axes are parallel. Break that singular starting pose with a tiny
  // deterministic tilt on one free side; the solver then removes it while
  // satisfying the real constraint.
  constexpr double kNudge = 1e-3;
  for (const auto& constraint : constraints) {
    const bool reference_alignment =
        (constraint.kind == AssemblyConstraintKind::kCoaxial &&
         constraint.first_reference.kind == AssemblyReferenceKind::kAxis) ||
        (constraint.kind == AssemblyConstraintKind::kCoincident &&
         constraint.first_reference.kind == AssemblyReferenceKind::kPlane);
    if (constraint.kind != AssemblyConstraintKind::kPerpendicular &&
        constraint.kind != AssemblyConstraintKind::kAngle &&
        !reference_alignment)
      continue;
    if (std::find(before.violated.begin(), before.violated.end(),
                  constraint.id) == before.violated.end())
      continue;
    const int first = index.at(key_of(constraint.first));
    const int second = index.at(key_of(constraint.second));
    const int chosen =
        !fixed[first] ? first : (!fixed[second] ? second : -1);
    if (chosen < 0) continue;
    parameters[chosen][3] += kNudge;
    parameters[chosen][4] += kNudge;
  }
  if (!solve_ceres(components, constraints, index, fixed, parameters)) {
    result.status = AssemblySolveStatus::kNumericalFailure;
    result.components = components;
    result.violated = before.violated;
    return result;
  }
  const auto after = evaluate(components, constraints, index, parameters);
  if (!after.finite) {
    result.status = AssemblySolveStatus::kNumericalFailure;
    result.components = components;
    result.violated = after.violated;
    return result;
  }
  result.max_length_residual = after.max_length_residual;
  result.max_axis_residual = after.max_axis_residual;
  if (!after.violated.empty()) {
    result.status = AssemblySolveStatus::kUnsatisfied;
    result.components = components;
    result.violated = after.violated;
    return result;
  }
  result.status = AssemblySolveStatus::kSolved;
  result.components.reserve(components.size());
  for (std::size_t i = 0; i < components.size(); ++i)
    result.components.push_back(
        frame_from_parameter(components[i], parameters[i]));
  result.max_length_residual = after.max_length_residual;
  result.max_axis_residual = after.max_axis_residual;
  return result;
}

AssemblyDiagnosis diagnose_assembly(
    const std::vector<AssemblyFrame>& components,
    const std::vector<AssemblyConstraint>& constraints) {
  AssemblyDiagnosis diagnosis;
  std::vector<int> fixed;
  std::map<ComponentKey, int> index;
  if (!validate(components, constraints, fixed, index))
    return unknown_diagnosis(diagnosis);
  const auto solved = solve_assembly(components, constraints);
  if (solved.status == AssemblySolveStatus::kInvalidInput ||
      solved.status == AssemblySolveStatus::kNumericalFailure)
    return unknown_diagnosis(diagnosis);
  const bool consistent_solution =
      solved.status == AssemblySolveStatus::kSolved;
  const auto& active_components =
      consistent_solution ? solved.components : components;
  std::vector<Parameter> parameters;
  parameters.reserve(active_components.size());
  for (const auto& component : active_components)
    parameters.push_back(initial_parameter(component));
  const auto state =
      evaluate(active_components, constraints, index, parameters);
  if (!state.finite) return unknown_diagnosis(diagnosis);
  diagnosis.violated = sorted_unique(state.violated);

  int mobile_count = 0;
  std::vector<int> column_offset(active_components.size(), -1);
  for (std::size_t i = 0; i < active_components.size(); ++i) {
    if (fixed[i]) continue;
    column_offset[i] = mobile_count * 6;
    ++mobile_count;
  }
  const int variable_count = mobile_count * 6;
  const auto check_components = [&](int first, int second) {
    return !fixed[first] || !fixed[second];
  };
  int row_count = 0;
  for (const auto& constraint : constraints) {
    if (constraint.kind == AssemblyConstraintKind::kFixed) continue;
    const int first = index.find(key_of(constraint.first))->second;
    const int second = index.find(key_of(constraint.second))->second;
    if (!check_components(first, second)) continue;
    row_count += residual_count(constraint.kind);
  }
  Eigen::MatrixXd jacobian = Eigen::MatrixXd::Zero(row_count, variable_count);
  std::vector<std::uint64_t> row_constraint;
  row_constraint.reserve(row_count);
  if (row_count > kMaxSize || variable_count > kMaxSize)
    return unknown_diagnosis(diagnosis);

  int row = 0;
  constexpr double kStep = 1e-6;
  for (const auto& constraint : constraints) {
    if (constraint.kind == AssemblyConstraintKind::kFixed) continue;
    const int first = index.find(key_of(constraint.first))->second;
    const int second = index.find(key_of(constraint.second))->second;
    if (!check_components(first, second)) continue;
    const int count = residual_count(constraint.kind);
    for (int k = 0; k < count; ++k)
      row_constraint.push_back(constraint.id);
    for (const int slot : {first, second}) {
      if (fixed[slot]) continue;
      for (int parameter = 0; parameter < 6; ++parameter) {
        std::array<double, 6> high = parameters[slot];
        std::array<double, 6> low = parameters[slot];
        high[parameter] += kStep;
        low[parameter] -= kStep;
        const auto evaluate_pair = [&](const Parameter& changed) {
          std::array<double, 4> remaining{};
          const Parameter& a = slot == first ? changed : parameters[first];
          const Parameter& b = slot == second ? changed : parameters[second];
          constraint_residuals<double>(
              constraint, active_components[first].center,
              active_components[second].center, a.data(), b.data(),
              remaining.data());
          return remaining;
        };
        const auto plus = evaluate_pair(high);
        const auto minus = evaluate_pair(low);
        for (int k = 0; k < count; ++k)
          jacobian(row + k, column_offset[slot] + parameter) =
              (plus[k] - minus[k]) / (2.0 * kStep);
      }
    }
    row += count;
  }
  if (!jacobian.allFinite()) return unknown_diagnosis(diagnosis);
  for (Eigen::Index r = 0; r < jacobian.rows(); ++r) {
    const double normalized = jacobian.row(r).norm();
    if (!std::isfinite(normalized) || normalized == 0)
      return unknown_diagnosis(diagnosis);
    jacobian.row(r) /= normalized;
  }

  int rank = 0;
  Eigen::MatrixXd left_vectors;
  if (jacobian.rows() > 0 && jacobian.cols() > 0) {
    const Eigen::JacobiSVD<Eigen::MatrixXd, Eigen::ComputeFullU> svd(jacobian);
    const Eigen::VectorXd& sigma = svd.singularValues();
    const double largest = sigma.size() > 0 ? sigma(0) : 0;
    for (Eigen::Index i = 0; i < sigma.size(); ++i) {
      const double ratio = sigma(i) / largest;
      if (ratio >= kRankThreshold) ++rank;
      else if (ratio > kGrayZoneFloor) return unknown_diagnosis(diagnosis);
    }
    left_vectors = svd.matrixU();
  }
  std::vector<std::uint64_t> dependent;
  const int null_dimensions = int(jacobian.rows()) - rank;
  if (null_dimensions > 0) {
    for (Eigen::Index r = 0; r < jacobian.rows(); ++r)
      if (left_vectors.row(r).tail(null_dimensions).norm() >=
          kDependencyThreshold)
        dependent.push_back(row_constraint[static_cast<std::size_t>(r)]);
  }
  diagnosis.rank = rank;
  diagnosis.dof = variable_count - rank;
  diagnosis.dependent = sorted_unique(std::move(dependent));
  diagnosis.status = !diagnosis.violated.empty()
                         ? AssemblyDiagnosisStatus::kConflicting
                     : !diagnosis.dependent.empty()
                         ? AssemblyDiagnosisStatus::kRedundant
                         : AssemblyDiagnosisStatus::kConsistent;
  return diagnosis;
}

}  // namespace sketchcad
