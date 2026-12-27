#include "sketch_controller.h"

#include "sketchcad/constraint_glyph.h"

#include <QCoreApplication>

#include "plugins/plugin_registry.h"

Q_COREAPP_STARTUP_FUNCTION(register_plugin_qml_types)

#include "sketchcad/sketch_import.h"
#include "sketchcad/sketch_pattern.h"
#include "sketchcad/sketch_text.h"

#include "sketchcad/spline.h"

#include "sketchcad/dimension_layout.h"
#include "sketchcad/parameters.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <utility>
#include <variant>

using sketchcad::Entity;
using sketchcad::EntityId;
using sketchcad::Position;
using sketchcad::ScreenPoint;
using sketchcad::Sketch;
using sketchcad::SketchArc;
using sketchcad::SketchCircle;
using sketchcad::SketchLine;
using sketchcad::SketchPoint;
using sketchcad::SketchSpline;
using sketchcad::SnapKind;
using sketchcad::Tool;

namespace {
// Screen-space sizes, converted to millimetres at the current zoom.
constexpr double kPickPx = 16;
constexpr double kSnapPx = 12;
constexpr double kPointMarkerPx = 3;
constexpr double kSelectedMarkerPx = 6;
constexpr double kGapMarkerPx = 6.5;
constexpr int kMajorEvery = 5;

constexpr std::array<std::pair<Tool, const char*>, 12> kTools{{
    {Tool::kSelect, "select"},
    {Tool::kLine, "line"},
    {Tool::kPolyline, "polyline"},
    {Tool::kSpline, "spline"},
    {Tool::kRectangle, "rectangle"},
    {Tool::kCircle, "circle"},
    {Tool::kArc, "arc"},
    {Tool::kDimension, "dimension"},
    {Tool::kTrim, "trim"},
    {Tool::kExtend, "extend"},
    {Tool::kChamfer, "chamfer"},
    {Tool::kFillet, "fillet"},
}};

QString status_message(sketchcad::SolveStatus status);

QString num(double v) { return QString::number(v, 'f', 2); }
QString move_to(ScreenPoint p) {
  return QStringLiteral("M %1 %2 ").arg(num(p.x), num(p.y));
}
QString line_to(ScreenPoint p) {
  return QStringLiteral("L %1 %2 ").arg(num(p.x), num(p.y));
}
}  // namespace

SketchController::SketchController(QObject* parent) : QObject(parent) {
  // A 2D-only build must never silently discard an imported 3D operation.
  document_.set_model_validator([](const Sketch&, auto height) { return !height; });
  document_.set_part_validator([](const auto&) { return false; });
  // Every command is solved; the status explains a rejected one.
  document_.set_commit_step([this](Sketch& sketch) {
    last_status_ = sketchcad::solve(sketch).status;
    return last_status_ == sketchcad::SolveStatus::kSolved;
  });
  sync_tolerances();
  refresh_scene();
}

QString SketchController::tool() const {
  for (const auto& [tool, name] : kTools)
    if (tool == session_.tool()) return name;
  return {};
}

void SketchController::set_tool(const QString& name) {
  for (const auto& [tool, tool_name] : kTools) {
    if (name != tool_name) continue;
    if (tool != session_.tool()) {
      session_.set_tool(tool);
      snap_hint_ = false;
      message_.clear();
      refresh_scene();
      emit changed();
    }
    return;
  }
}

bool SketchController::snap_visible() const {
  const auto& s = session_.last_snap();
  return snap_enabled_ && snap_hint_ && s && s->kind != SnapKind::kNone;
}

double SketchController::snap_x() const {
  const auto& s = session_.last_snap();
  return s ? view_.to_screen(s->position).x : 0;
}

double SketchController::snap_y() const {
  const auto& s = session_.last_snap();
  return s ? view_.to_screen(s->position).y : 0;
}

QString SketchController::snap_kind() const {
  if (!snap_visible()) return {};
  switch (session_.last_snap()->kind) {
    case SnapKind::kPoint:
      return QStringLiteral("point");
    case SnapKind::kIntersection:
      return QStringLiteral("intersection");
    case SnapKind::kOnCurve:
      return QStringLiteral("curve");
    default:
      return QStringLiteral("grid");
  }
}

void SketchController::set_snap_enabled(bool enabled) {
  if (enabled == snap_enabled_) return;
  snap_enabled_ = enabled;
  sync_tolerances();
  emit changed();
}

void SketchController::set_grid_on_curves(bool enabled) {
  if (enabled == grid_on_curves_) return;
  grid_on_curves_ = enabled;
  sync_tolerances();
  emit changed();
}

void SketchController::set_finger_draws(bool enabled) {
  if (enabled == finger_draws_) return;
  finger_draws_ = enabled;
  emit changed();
}

int SketchController::entity_count() const {
  return static_cast<int>(document_.sketch().entities().size());
}

void SketchController::set_viewport_size(double width, double height) {
  if (!(width > 0 && height > 0)) return;
  const bool first = !(width_ > 0 && height_ > 0);
  width_ = width;
  height_ = height;
  if (first) {
    fit();
    return;
  }
  refresh_grid();
  emit changed();
}

void SketchController::hover(double x, double y) {
  session_.hover(world(x, y));
  snap_hint_ = session_.tool() != Tool::kSelect;
  // The select tool has no hover preview: its snap marker is published through
  // changed() below. Rebuilding the whole scene (and its spline tessellation)
  // on every pointer move made traced keychains lag.
  if (session_.tool() == Tool::kSelect && !session_.in_progress() &&
      document_.revision() == scene_revision_) {
    emit changed();
    return;
  }
  refresh_scene();
  emit changed();
}

QString SketchController::chamfer_step() const {
  if (session_.tool() != Tool::kChamfer) return {};
  switch (session_.selected().size()) {
    case 0:
      return QStringLiteral("first");
    case 1:
      return QStringLiteral("second");
    default:
      return QStringLiteral("distance");
  }
}

QString SketchController::fillet_step() const {
  if (session_.tool() != Tool::kFillet) return {};
  switch (session_.selected().size()) {
    case 0:
      return QStringLiteral("first");
    case 1:
      return QStringLiteral("second");
    default:
      return QStringLiteral("radius");
  }
}

QVariantMap SketchController::chamfer_handle() const {
  const auto origin = session_.chamfer_corner_position();
  const auto& piece = session_.edit_preview();
  if (!origin || !piece || width_ < 56 || height_ < 56) return {};
  const auto corner = view_.to_screen(*origin);
  const auto a = view_.to_screen(piece->a);
  const auto b = view_.to_screen(piece->b);
  double x = (a.x + b.x) / 2, y = (a.y + b.y) / 2;
  if (piece->is_arc) {
    const double angle = piece->start + piece->sweep / 2;
    const auto middle =
        view_.to_screen({piece->center.x + piece->radius * std::cos(angle),
                         piece->center.y + piece->radius * std::sin(angle)});
    x = middle.x;
    y = middle.y;
  }
  const double length = std::hypot(x - corner.x, y - corner.y);
  if (!(length > 0)) return {};
  const double hx =
      std::clamp(x + 64 * (x - corner.x) / length, 28., width_ - 28);
  const double hy =
      std::clamp(y + 64 * (y - corner.y) / length, 28., height_ - 28);
  return {{"visible", true},
          {"x", hx},
          {"y", hy},
          {"anchor_x", x},
          {"anchor_y", y},
          {"angle",
           std::atan2(y - corner.y, x - corner.x) * 180 / std::numbers::pi},
          {"leader", QStringLiteral("M %1 %2 L %3 %4")
                         .arg(num(x), num(y), num(hx), num(hy))}};
}

bool SketchController::resize_chamfer(double dx, double dy) {
  if (!std::isfinite(dx) || !std::isfinite(dy)) return false;
  if (!session_.resize_chamfer({dx / view_.scale(), -dy / view_.scale()}))
    return false;
  refresh_tool_message();
  refresh_scene();
  emit changed();
  return true;
}

int SketchController::hole_count() const {
  int total = 0;
  for (const auto& face : profile_analysis_.faces)
    total += static_cast<int>(face.holes.size());
  return total;
}

bool SketchController::merge_vertices(double tolerance,
                                     bool collapse_short_edges) {
  if (document_.gesture_active()) {
    message_ = QStringLiteral("invalid_action");
    emit changed();
    return false;
  }
  conflict_entities_.clear();
  if (!std::isfinite(tolerance) || !(tolerance > 0) || tolerance > 1e6) {
    message_ = QStringLiteral("invalid_value");
    refresh_scene();
    emit changed();
    return false;
  }
  Sketch probe = document_.sketch();
  const auto probe_result = sketchcad::merge_nearby_vertices(
      probe, tolerance, collapse_short_edges);
  switch (probe_result.status) {
    case sketchcad::MergeStatus::kInvalidTolerance:
      message_ = QStringLiteral("invalid_value");
      refresh_scene();
      emit changed();
      return false;
    case sketchcad::MergeStatus::kNothingToMerge:
      merge_tolerance_ = tolerance;
      message_ = QStringLiteral("merge_nothing");
      refresh_scene();
      emit changed();
      return false;
    case sketchcad::MergeStatus::kCollapsedEntity:
      message_ = QStringLiteral("merge_collapsed");
      refresh_scene();
      emit changed();
      return false;
    case sketchcad::MergeStatus::kConflict:
      message_ = QStringLiteral("conflict");
      refresh_scene();
      emit changed();
      return false;
    case sketchcad::MergeStatus::kMerged:
      break;
  }
  last_status_ = sketchcad::SolveStatus::kSolved;
  const bool ok = document_.execute("Merge vertices", [&](Sketch& s) {
    return sketchcad::merge_nearby_vertices(s, tolerance, collapse_short_edges)
               .status ==
           sketchcad::MergeStatus::kMerged;
  });
  if (ok) {
    session_.cancel();
    session_.clear_selection();
    merge_tolerance_ = tolerance;
    message_.clear();
  } else {
    message_ = last_status_ != sketchcad::SolveStatus::kSolved
                   ? status_message(last_status_)
                   : QStringLiteral("conflict");
  }
  refresh_scene();
  emit changed();
  return ok;
}

void SketchController::refresh_tool_message() {
  message_ = QString::fromStdString(session_.message());
  if ((message_ == QStringLiteral("chamfer_failed") ||
       message_ == QStringLiteral("fillet_failed")) &&
      last_status_ != sketchcad::SolveStatus::kSolved)
    message_ = status_message(last_status_);
}

void SketchController::press(double x, double y) {
  message_.clear();
  last_status_ = sketchcad::SolveStatus::kSolved;
  session_.press(world(x, y));
  refresh_tool_message();
  snap_hint_ = session_.tool() != Tool::kSelect;
  refresh_scene();
  emit changed();
}

void SketchController::drag(double x, double y) {
  if (session_.tool() != Tool::kSelect || !session_.selection()) return;
  session_.drag(world(x, y));
  snap_hint_ = true;
  refresh_scene();
  emit changed();
}

void SketchController::release(double x, double y) {
  session_.release(world(x, y));
  if (session_.tool() == Tool::kSelect) snap_hint_ = false;
  refresh_scene();
  emit changed();
}

void SketchController::pan(double dx, double dy) {
  view_.pan(dx, dy);
  refresh_grid();
  refresh_scene();
  emit changed();
}

void SketchController::zoom_at(double x, double y, double factor) {
  view_.zoom_at({x, y}, factor);
  sync_tolerances();
  refresh_grid();
  refresh_scene();
  emit changed();
}

void SketchController::fit() {
  if (!(width_ > 0 && height_ > 0)) return;
  std::optional<sketchcad::Bounds> area = sketchcad::bounds(document_.sketch());
  if (!support_loops_.empty()) {
    sketchcad::Bounds support{support_loops_.front().front(),
                              support_loops_.front().front()};
    for (const auto& loop : support_loops_)
      for (const auto& point : loop) {
        support.min.x = std::min(support.min.x, point.x);
        support.min.y = std::min(support.min.y, point.y);
        support.max.x = std::max(support.max.x, point.x);
        support.max.y = std::max(support.max.y, point.y);
      }
    if (!area) {
      area = support;
    } else {
      area->min.x = std::min(area->min.x, support.min.x);
      area->min.y = std::min(area->min.y, support.min.y);
      area->max.x = std::max(area->max.x, support.max.x);
      area->max.y = std::max(area->max.y, support.max.y);
    }
  }
  const double margin =
      !support_loops_.empty()
          ? std::max(64.0, 0.10 * std::min(width_, height_))
          : 32.0;
  view_.fit(area, width_, height_, margin);
  sync_tolerances();
  refresh_grid();
  refresh_scene();
  emit changed();
}

bool SketchController::finish() {
  last_status_ = sketchcad::SolveStatus::kSolved;
  const bool ok = session_.finish();
  refresh_tool_message();
  refresh_scene();
  emit changed();
  return ok;
}

bool SketchController::cancel() {
  if (dragged_dimension_) {
    cancel_dimension_drag();
    return true;
  }
  const bool ok = session_.cancel();
  refresh_tool_message();
  snap_hint_ = false;
  refresh_scene();
  emit changed();
  return ok;
}

void SketchController::clear_selection() {
  session_.clear_selection();
  conflict_entities_.clear();
  message_.clear();
  refresh_scene();
  emit changed();
}

bool SketchController::sketch_pattern(int count_x, double step_x,
                                      int count_y, double step_y) {
  const bool ok = document_.execute("Pattern sketch", [&](Sketch& s) {
    return sketchcad::pattern_linear(s, {count_x, count_y, step_x, step_y})
        .has_value();
  });
  if (ok) {
    session_.cancel();
    session_.clear_selection();
  }
  refresh_scene();
  emit changed();
  return ok;
}

bool SketchController::sketch_circular_pattern(int count,
                                                double step_degrees) {
  const auto selected = session_.selected();
  if (selected.empty()) return false;
  const bool ok = document_.execute("Circular pattern", [&](Sketch& s) {
    return sketchcad::pattern_circular(s, selected, count, {0, 0},
                                       step_degrees)
        .has_value();
  });
  if (ok) {
    session_.cancel();
    session_.clear_selection();
  }
  refresh_scene();
  emit changed();
  return ok;
}

bool SketchController::sketch_mirror(const QString& axis) {
  const auto direction = axis == QStringLiteral("x")
                             ? sketchcad::MirrorAxis::kX
                             : sketchcad::MirrorAxis::kY;
  const bool ok = document_.execute("Mirror sketch", [&](Sketch& s) {
    return sketchcad::mirror_sketch(s, direction).has_value();
  });
  if (ok) {
    session_.cancel();
    session_.clear_selection();
  }
  refresh_scene();
  emit changed();
  return ok;
}

bool SketchController::sketch_text(const QString& text, double height) {
  auto contours = sketchcad::make_text_sketch(text.toStdString(), height);
  if (!contours) return false;
  const bool ok = document_.execute("Sketch text", [&](Sketch& s) {
    return sketchcad::append_sketch(s, *contours);
  });
  if (ok) {
    session_.cancel();
    session_.clear_selection();
  }
  refresh_scene();
  emit changed();
  return ok;
}

bool SketchController::delete_selection() {
  const auto result = session_.delete_selection();
  message_ = result == sketchcad::DeleteResult::kPointInUse
                 ? QStringLiteral("point_in_use")
                 : QString();
  refresh_scene();
  emit changed();
  return result == sketchcad::DeleteResult::kDeleted;
}

bool SketchController::undo() {
  const bool ok = session_.undo();
  message_.clear();
  refresh_scene();
  emit changed();
  return ok;
}

bool SketchController::redo() {
  const bool ok = session_.redo();
  message_.clear();
  refresh_scene();
  emit changed();
  return ok;
}

QRectF SketchController::reference_rect() const {
  if (!has_reference()) return {};
  const double width = reference_width_mm_ * view_.scale();
  const double height = width / reference_aspect_;
  const ScreenPoint center = view_.to_screen(reference_center_);
  return {center.x - width / 2, center.y - height / 2, width, height};
}

bool SketchController::spline_selected() const {
  const auto& selected = session_.selected();
  if (selected.size() != 1) return false;
  const auto entity = document_.sketch().entity(selected.front());
  return entity && std::holds_alternative<SketchSpline>(*entity);
}

void SketchController::begin_insert_spline_point() {
  session_.begin_spline_insert();
  refresh_scene();
  emit changed();
}

void SketchController::set_reference_image(const QString& path) {
  reference_image_ = path.trimmed();
  reference_aspect_ = 1;
  reference_center_ = {0, 0};
  reference_width_mm_ = 100;
  emit reference_image_changed();
  emit changed();
}

void SketchController::clear_reference_image() {
  if (reference_image_.isEmpty()) return;
  reference_image_.clear();
  emit reference_image_changed();
  emit changed();
}

void SketchController::center_reference() {
  reference_center_ = {0, 0};
  emit reference_changed();
  emit changed();
}

void SketchController::set_reference_aspect(double aspect) {
  if (!std::isfinite(aspect) || aspect <= 0) return;
  reference_aspect_ = aspect;
  emit reference_changed();
  emit changed();
}

void SketchController::nudge_reference(double dx, double dy) {
  if (!std::isfinite(dx) || !std::isfinite(dy)) return;
  reference_center_.x += dx;
  reference_center_.y += dy;
  emit reference_changed();
  emit changed();
}

void SketchController::set_reference_opacity(double value) {
  if (!std::isfinite(value)) return;
  reference_opacity_ = std::clamp(value, 0.0, 1.0);
  emit reference_changed();
  emit changed();
}

void SketchController::set_reference_width(double value) {
  if (!std::isfinite(value)) return;
  reference_width_mm_ = std::clamp(value, 1.0, 10000.0);
  emit reference_changed();
  emit changed();
}

void SketchController::set_reference_center(QPointF value) {
  if (!std::isfinite(value.x()) || !std::isfinite(value.y())) return;
  reference_center_ = {value.x(), value.y()};
  emit reference_changed();
  emit changed();
}

QPointF SketchController::screen_of(double x_mm, double y_mm) const {
  const ScreenPoint p = view_.to_screen({x_mm, y_mm});
  return {p.x, p.y};
}

QPointF SketchController::world_of(double x, double y) const {
  const Position p = world(x, y);
  return {p.x, p.y};
}

Position SketchController::world(double x, double y) const {
  return view_.to_world({x, y});
}

void SketchController::sync_tolerances() {
  const double s = view_.scale();
  session_.set_pick_tolerance(kPickPx / s);
  session_.set_snap({snap_enabled_, sketchcad::grid_step_for_scale(s),
                     kSnapPx / s, grid_on_curves_});
}

// Arcs are split into pieces of at most half a turn so SVG never has to
// resolve an ambiguous or degenerate endpoint pair. Positive world sweep is
// counter-clockwise, which is sweep-flag 0 on the Y-down screen.
static QString arc_path(const sketchcad::ViewTransform& view, Position c,
                        double r, double start, double sweep) {
  const int pieces =
      std::max(1, static_cast<int>(std::ceil(std::abs(sweep) /
                                             std::numbers::pi - 1e-9)));
  const double rp = r * view.scale();
  const auto at = [&](double a) {
    return view.to_screen({c.x + r * std::cos(a), c.y + r * std::sin(a)});
  };
  QString path = move_to(at(start));
  for (int i = 1; i <= pieces; ++i) {
    const ScreenPoint p = at(start + sweep * i / pieces);
    path += QStringLiteral("A %1 %1 0 0 %2 %3 %4 ")
                .arg(num(rp), sweep > 0 ? "0" : "1", num(p.x), num(p.y));
  }
  return path;
}

static QString loop_path(const sketchcad::ViewTransform& view,
                         const sketchcad::ProfileLoop& loop) {
  if (loop.edges.empty()) return {};
  if (loop.edges.size() == 1 &&
      loop.edges.front().kind == sketchcad::ProfileEdgeKind::kCircle) {
    const auto& e = loop.edges.front();
    const double sweep =
        e.sweep_angle != 0 ? e.sweep_angle : 2 * std::numbers::pi;
    return arc_path(view, e.center, e.radius, 0, sweep) + QStringLiteral("Z ");
  }
  QString path = move_to(view.to_screen(loop.edges.front().start));
  for (const auto& e : loop.edges) {
    if (e.kind == sketchcad::ProfileEdgeKind::kLine) {
      path += line_to(view.to_screen(e.end));
    } else if (e.kind == sketchcad::ProfileEdgeKind::kArc) {
      const int pieces = std::max(
          1, static_cast<int>(
                 std::ceil(std::abs(e.sweep_angle) / std::numbers::pi - 1e-9)));
      const double rp = e.radius * view.scale();
      for (int i = 1; i <= pieces; ++i) {
        const double angle = e.start_angle + e.sweep_angle * i / pieces;
        const ScreenPoint p =
            i == pieces
                ? view.to_screen(e.end)
                : view.to_screen({e.center.x + e.radius * std::cos(angle),
                                  e.center.y + e.radius * std::sin(angle)});
        path += QStringLiteral("A %1 %1 0 0 %2 %3 %4 ")
                    .arg(num(rp), e.sweep_angle > 0 ? "0" : "1", num(p.x),
                         num(p.y));
      }
    }
  }
  path += QStringLiteral("Z ");
  return path;
}

QString SketchController::curve_path(const Sketch& sketch,
                                     const Entity& entity) const {
  const auto position = [&](sketchcad::EntityId id) {
    return std::get<SketchPoint>(*sketch.entity(id)).position;
  };
  if (const auto* l = std::get_if<SketchLine>(&entity))
    return move_to(view_.to_screen(position(l->start))) +
           line_to(view_.to_screen(position(l->end)));
  if (const auto* c = std::get_if<SketchCircle>(&entity))
    return arc_path(view_, position(c->center), c->radius, 0,
                    2 * std::numbers::pi);
  if (const auto* a = std::get_if<SketchArc>(&entity))
    return arc_path(view_, position(a->center), a->radius, a->start_angle,
                    a->sweep_angle);
  if (const auto* spline = std::get_if<SketchSpline>(&entity)) {
    const auto chords = tessellate_spline(sketch, *spline);
    if (chords.empty()) return {};
    QString path = move_to(view_.to_screen(chords.front()));
    for (std::size_t i = 1; i < chords.size(); ++i)
      path += line_to(view_.to_screen(chords[i]));
    return path;
  }
  return {};
}

QString SketchController::marker_path(Position p, double radius_px) const {
  const ScreenPoint s = view_.to_screen(p);
  const QString r = num(radius_px);
  return QStringLiteral("M %1 %2 A %3 %3 0 0 0 %4 %2 A %3 %3 0 0 0 %1 %2 Z ")
      .arg(num(s.x + radius_px), num(s.y), r, num(s.x - radius_px));
}

void SketchController::refresh_scene() {
  const Sketch& sketch = document_.sketch();
  refresh_support_path();
  geometry_path_.clear();
  construction_path_.clear();
  points_path_.clear();
  for (const auto& [id, entity] : sketch.entities()) {
    if (const auto* p = std::get_if<SketchPoint>(&entity)) {
      (p->construction ? construction_path_ : points_path_) +=
          marker_path(p->position, kPointMarkerPx);
    } else if (std::visit([](const auto& e) { return e.construction; }, entity))
      construction_path_ += curve_path(sketch, entity);
    else
      geometry_path_ += curve_path(sketch, entity);
  }
  selected_path_.clear();
  for (EntityId id : session_.selected())
    selected_path_ += entity_path(sketch, id, kSelectedMarkerPx);
  refresh_analysis();
  profile_fill_path_.clear();
  for (const auto& face : profile_analysis_.faces) {
    profile_fill_path_ += loop_path(view_, face.outer);
    for (const auto& hole : face.holes)
      profile_fill_path_ += loop_path(view_, hole);
  }
  open_endpoints_path_.clear();
  if (!session_.in_progress()) {
    for (const auto& ep : profile_analysis_.open_endpoints)
      open_endpoints_path_ += marker_path(ep.position, kGapMarkerPx);
    for (const auto& pos : profile_analysis_.invalid_intersections) {
      const ScreenPoint s = view_.to_screen(pos);
      open_endpoints_path_ +=
          marker_path(pos, kGapMarkerPx) +
          QStringLiteral("M %1 %2 L %3 %4 M %1 %4 L %3 %2 ")
              .arg(num(s.x - 4), num(s.y - 4), num(s.x + 4), num(s.y + 4));
    }
  }
  scene_revision_ = document_.revision();
  if (selected_constraint_ && !sketch.constraint(selected_constraint_))
    selected_constraint_ = 0;
  constraint_path_.clear();
  if (const auto c = sketch.constraint(selected_constraint_))
    for (EntityId id : {c->first, c->second})
      constraint_path_ += entity_path(sketch, id, kSelectedMarkerPx);
  refresh_dimensions();
  fixed_path_.clear();
  for (const auto& [id, c] : sketch.constraints())
    if (c.kind == sketchcad::ConstraintKind::kFix)
      fixed_path_ += entity_path(sketch, c.first, kSelectedMarkerPx);
  conflict_path_.clear();
  for (EntityId id : conflict_entities_)
    conflict_path_ += entity_path(sketch, id, kSelectedMarkerPx);
  // Trim/extend: the piece the next tap removes or adds (U04 part 2).
  edit_preview_path_.clear();
  if (const auto& piece = session_.edit_preview()) {
    if (piece->is_arc) {
      edit_preview_path_ = arc_path(view_, piece->center, piece->radius,
                                    piece->start, piece->sweep);
    } else {
      const ScreenPoint a = view_.to_screen(piece->a);
      const ScreenPoint b = view_.to_screen(piece->b);
      edit_preview_path_ = QStringLiteral("M %1 %2 L %3 %4 ")
                               .arg(num(a.x), num(a.y), num(b.x), num(b.y));
    }
  }
  preview_path_.clear();
  const Sketch& preview = session_.preview();
  for (const auto& [id, entity] : preview.entities())
    if (session_.tool() != Tool::kFillet &&
        !std::holds_alternative<SketchPoint>(entity))
      preview_path_ += curve_path(preview, entity);
}

void SketchController::refresh_support_path() {
  support_path_.clear();
  for (const auto& loop : support_loops_) {
    if (loop.size() < 3) continue;
    const sketchcad::ScreenPoint first = view_.to_screen(loop.front());
    support_path_ +=
        QStringLiteral("M %1 %2 ").arg(num(first.x), num(first.y));
    for (std::size_t index = 1; index < loop.size(); ++index) {
      const sketchcad::ScreenPoint point = view_.to_screen(loop[index]);
      support_path_ +=
          QStringLiteral("L %1 %2 ").arg(num(point.x), num(point.y));
    }
    support_path_ += QStringLiteral("Z ");
  }
}

void SketchController::set_support_reference(
    const std::vector<std::vector<sketchcad::Position>>& loops,
    const QString& label) {
  if (loops == support_loops_ && label == support_label_) return;
  support_loops_ = loops;
  support_label_ = label;
  refresh_support_path();
  emit changed();
}

void SketchController::set_support_reference(
    const std::vector<sketchcad::Position>& points, const QString& label) {
  set_support_reference(std::vector<std::vector<sketchcad::Position>>{points},
                        label);
}

void SketchController::clear_support_reference() {
  if (support_loops_.empty() && support_label_.isEmpty()) return;
  support_loops_.clear();
  support_label_.clear();
  support_path_.clear();
  emit changed();
}

void SketchController::refresh_grid() {
  grid_minor_path_.clear();
  grid_major_path_.clear();
  axes_path_.clear();
  if (!(width_ > 0 && height_ > 0)) return;
  const double step = sketchcad::grid_step_for_scale(view_.scale());
  const Position lo = world(0, height_), hi = world(width_, 0);
  const auto add = [&](double index, bool vertical) {
    const double v = index * step;
    const ScreenPoint a = vertical ? view_.to_screen({v, lo.y})
                                   : view_.to_screen({lo.x, v});
    const ScreenPoint b = vertical ? view_.to_screen({v, hi.y})
                                   : view_.to_screen({hi.x, v});
    const QString segment = move_to(a) + line_to(b);
    if (index == 0) axes_path_ += segment;
    else if (std::fmod(index, kMajorEvery) == 0) grid_major_path_ += segment;
    else grid_minor_path_ += segment;
  };
  for (double i = std::ceil(lo.x / step); i * step <= hi.x; ++i) add(i, true);
  for (double i = std::ceil(lo.y / step); i * step <= hi.y; ++i) add(i, false);
}

namespace {
constexpr std::array<std::pair<sketchcad::ConstraintKind, const char*>, 4>
    kDimensions{{
        {sketchcad::ConstraintKind::kLength, "length"},
        {sketchcad::ConstraintKind::kDistance, "distance"},
        {sketchcad::ConstraintKind::kAngle, "angle"},
        {sketchcad::ConstraintKind::kRadius, "radius"},
    }};
constexpr double kDegree = std::numbers::pi / 180;

QString status_message(sketchcad::SolveStatus status) {
  switch (status) {
    case sketchcad::SolveStatus::kUnsatisfied:
      return QStringLiteral("conflict");
    case sketchcad::SolveStatus::kInvalidInput:
      return QStringLiteral("invalid_geometry");
    case sketchcad::SolveStatus::kNumericalFailure:
      return QStringLiteral("numerical_failure");
    case sketchcad::SolveStatus::kDegenerate:
      return QStringLiteral("degenerate");
    case sketchcad::SolveStatus::kSolved:
      break;
  }
  return {};
}
}  // namespace

QVariantList SketchController::dimensions() const {
  QVariantList list;
  for (const auto& [id, c] : document_.sketch().constraints()) {
    for (const auto& [kind, name] : kDimensions) {
      if (kind != c.kind) continue;
      const bool angle = kind == sketchcad::ConstraintKind::kAngle;
      list.append(QVariantMap{
          {"id", QVariant::fromValue<qulonglong>(id)},
          {"kind", QString(name)},
          {"value", angle ? c.value / kDegree : c.value},
          {"placed", c.placement.has_value()},
          {"reference", c.reference},
          {"expression", QString::fromStdString(c.expression)},
      });
    }
  }
  return list;
}

qulonglong SketchController::add_dimension(const QString& name,
                                           qulonglong first,
                                           qulonglong second) {
  std::optional<sketchcad::ConstraintKind> kind;
  for (const auto& [k, n] : kDimensions)
    if (name == n) kind = k;
  const auto value =
      kind ? sketchcad::measure(document_.sketch(), *kind, first, second)
           : std::nullopt;
  std::optional<sketchcad::EntityId> id;
  bool ok = false;
  // Validate on a copy so a rejected reference is not reported as a solve
  // error.
  Sketch probe = document_.sketch();
  if (!value || !probe.add_dimension(*kind, first, second, *value)) {
    message_ = QStringLiteral("invalid_dimension");
  } else {
    ok = document_.execute("Dimension", [&](Sketch& s) {
      id = s.add_dimension(*kind, first, second, *value);
      return id.has_value();
    });
    message_ = ok ? QString() : status_message(last_status_);
    highlight_rejected(ok, probe);
  }
  refresh_scene();
  emit changed();
  return ok ? *id : 0;
}

bool SketchController::set_dimension_expression(qulonglong id,
                                                const QString& expression) {
  const auto c = document_.sketch().constraint(id);
  bool ok = false;
  if (!c || !sketchcad::is_dimension(c->kind) || c->reference) {
    message_ = QStringLiteral("invalid_dimension");
  } else if (!formula_available()) {
    message_ = QStringLiteral("expression_needs_part");
  } else {
    const auto text = expression.trimmed().toStdString();
    Sketch probe = document_.sketch();
    if (text.empty()) {
      ok = document_.execute("Dimension formula", [&](Sketch& s) {
        return s.set_dimension(id, c->value);
      });
      message_ = ok ? QString() : status_message(last_status_);
      highlight_rejected(ok, probe);
    } else {
      const auto part = document_.part_definition();
      const auto evaluated = sketchcad::evaluate_parameters(part->parameters);
      const auto* values =
          std::get_if<sketchcad::ParameterValues>(&evaluated);
      std::variant<double, sketchcad::ParameterFailure> resolved =
          sketchcad::ParameterFailure{sketchcad::ParameterError::kUnknownName,
                                      {}, {}};
      if (values) resolved = sketchcad::evaluate_expression(text, *values);
      if (!values || !std::holds_alternative<double>(resolved)) {
        message_ = QStringLiteral("invalid_expression");
      } else {
        const double value = std::get<double>(resolved);
        const double stored =
            c->kind == sketchcad::ConstraintKind::kAngle ? value * kDegree
                                                         : value;
        if (!probe.set_dimension(id, stored, text)) {
          message_ = QStringLiteral("invalid_value");
        } else {
          ok = document_.execute("Dimension formula", [&](Sketch& s) {
            return s.set_dimension(id, stored, text);
          });
          message_ = ok ? QString() : status_message(last_status_);
          highlight_rejected(ok, probe);
        }
      }
    }
  }
  refresh_scene();
  emit changed();
  return ok;
}

bool SketchController::set_dimension(qulonglong id, double value) {
  const auto c = document_.sketch().constraint(id);
  bool ok = false;
  if (!c || !sketchcad::is_dimension(c->kind)) {
    message_ = QStringLiteral("invalid_dimension");
  } else {
    if (c->kind == sketchcad::ConstraintKind::kAngle) value *= kDegree;
    Sketch probe = document_.sketch();
    if (!probe.set_dimension(id, value)) {
      message_ = QStringLiteral("invalid_value");
    } else {
      ok = document_.execute(
          "Dimension", [&](Sketch& s) { return s.set_dimension(id, value); });
      message_ = ok ? QString() : status_message(last_status_);
      highlight_rejected(ok, probe);
    }
  }
  refresh_scene();
  emit changed();
  return ok;
}

namespace {
struct Action {
  const char* key;
  sketchcad::ConstraintKind kind;
};
constexpr std::array<Action, 13> kActions{{
    {"coincident", sketchcad::ConstraintKind::kCoincident},
    {"on_curve", sketchcad::ConstraintKind::kOnCurve},
    {"horizontal", sketchcad::ConstraintKind::kHorizontal},
    {"vertical", sketchcad::ConstraintKind::kVertical},
    {"parallel", sketchcad::ConstraintKind::kParallel},
    {"perpendicular", sketchcad::ConstraintKind::kPerpendicular},
    {"tangent", sketchcad::ConstraintKind::kTangent},
    {"equal", sketchcad::ConstraintKind::kEqual},
    {"fix", sketchcad::ConstraintKind::kFix},
    {"length", sketchcad::ConstraintKind::kLength},
    {"distance", sketchcad::ConstraintKind::kDistance},
    {"angle", sketchcad::ConstraintKind::kAngle},
    {"radius", sketchcad::ConstraintKind::kRadius},
}};
QString key_of(sketchcad::ConstraintKind kind) {
  if (kind == sketchcad::ConstraintKind::kTangentStart ||
      kind == sketchcad::ConstraintKind::kTangentEnd)
    return QStringLiteral("tangent");
  for (const auto& a : kActions)
    if (a.kind == kind) return a.key;
  return {};
}
// Value text: up to three decimals without trailing zeros.
QString format_value(double v) {
  QString text = QString::number(v, 'f', 3);
  while (text.endsWith('0')) text.chop(1);
  if (text.endsWith('.')) text.chop(1);
  return text;
}
}  // namespace

// Adds `action` on the current selection to `sketch`; the new ID or nullopt.
std::optional<EntityId> SketchController::add_action(Sketch& sketch,
                                                     const QString& key) const {
  const auto& sel = session_.selected();
  if (sel.empty()) return std::nullopt;
  EntityId first = sel[0], second = sel.size() > 1 ? sel[1] : 0;
  for (const auto& a : kActions) {
    if (key != a.key) continue;
    // Either selection order; the point goes first.
    if (a.kind == sketchcad::ConstraintKind::kOnCurve && second &&
        std::holds_alternative<SketchPoint>(
            sketch.entity(second).value_or(SketchPoint{})))
      std::swap(first, second);
    if (!sketchcad::is_dimension(a.kind))
      return sketch.add_constraint(a.kind, first, second);
    const auto value = sketchcad::measure(sketch, a.kind, first, second);
    if (!value) return std::nullopt;
    return sketch.add_dimension(a.kind, first, second, *value);
  }
  return std::nullopt;
}

void SketchController::refresh_analysis() {
  const auto& sketch = document_.sketch();
  // While a point or curve is being dragged, keep the last diagnosis/profile
  // for large traced sketches: re-solving and re-tracing every profile on each
  // pointer move dominated the frame time on the 71-point keychain (75 entities).
  // Small drawings keep the live endpoint markers; release() refreshes once.
  constexpr std::size_t kLiveProfileLimit = 24;
  if (document_.gesture_active() &&
      sketch.entities().size() > kLiveProfileLimit) {
    profile_was_gesture_ = true;
    return;
  }
  if (document_.revision() != analysed_revision_ || !analysed_) {
    diagnosis_ = sketchcad::diagnose(sketch);
    analysed_revision_ = document_.revision();
    analysed_ = true;
    applicable_selection_.reset();
  }
  if (profile_revision_ != document_.revision() || !profile_analysed_ ||
      profile_was_gesture_ ||
      (document_.gesture_active() &&
       sketch.entities().size() <= kLiveProfileLimit)) {
    profile_analysis_ = sketchcad::analyze_profiles(sketch);
    profile_revision_ = document_.revision();
    profile_analysed_ = true;
    // Keep this set through the gesture so cancel/release recomputes once even
    // when the revision is restored to its pre-drag value.
    profile_was_gesture_ = document_.gesture_active();
  }
  if (applicable_selection_ != session_.selected()) {
    applicable_.clear();
    for (const auto& a : kActions) {
      // Actions that could only collapse geometry are not offered;
      // conflicting ones are, so the conflict can be shown.
      Sketch probe = sketch;
      if (add_action(probe, a.key) &&
          sketchcad::solve(probe).status != sketchcad::SolveStatus::kDegenerate)
        applicable_.append(a.key);
    }
    if (first_curve()) applicable_.append(QStringLiteral("construction"));
    applicable_selection_ = session_.selected();
  }
}

void SketchController::highlight_rejected(bool ok, const Sketch& candidate) {
  conflict_entities_.clear();
  if (ok || last_status_ != sketchcad::SolveStatus::kUnsatisfied) return;
  const auto d = sketchcad::diagnose(candidate);
  std::vector<EntityId> ids = d.dependent;
  ids.insert(ids.end(), d.violated.begin(), d.violated.end());
  for (EntityId id : ids)
    if (const auto c = candidate.constraint(id))
      for (EntityId e : {c->first, c->second})
        if (e) conflict_entities_.push_back(e);
}

QString SketchController::entity_path(const Sketch& sketch, EntityId id,
                                      double marker_px) const {
  const auto entity = sketch.entity(id);
  if (!entity) return {};
  if (const auto* p = std::get_if<SketchPoint>(&*entity))
    return marker_path(p->position, marker_px);
  return curve_path(sketch, *entity);
}

QStringList SketchController::applicable() const { return applicable_; }

EntityId SketchController::first_curve() const {
  for (EntityId id : session_.selected())
    if (const auto e = document_.sketch().entity(id);
        e && !std::holds_alternative<SketchPoint>(*e))
      return id;
  return 0;
}

QVariantList SketchController::constraints() const {
  QVariantList list;
  const auto& d = diagnosis_;
  const auto has = [](const std::vector<EntityId>& ids, EntityId id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
  };
  for (const auto& [id, c] : document_.sketch().constraints()) {
    QVariantMap entry{
        {"id", QVariant::fromValue<qulonglong>(id)},
        {"kind", key_of(c.kind)},
        {"entities", QVariantList{QVariant::fromValue<qulonglong>(c.first),
                                  QVariant::fromValue<qulonglong>(c.second)}},
        {"dependent", has(d.dependent, id)},
        {"violated", has(d.violated, id)},
        {"reference", c.reference},
    };
    // A reference shows its current measurement (U10).
    const double value =
        c.reference ? sketchcad::measure(document_.sketch(), c.kind, c.first,
                                         c.second)
                          .value_or(c.value)
                    : c.value;
    if (sketchcad::is_dimension(c.kind))
      entry["value"] = c.kind == sketchcad::ConstraintKind::kAngle
                           ? value / kDegree
                           : value;
    list.append(entry);
  }
  return list;
}

void SketchController::set_selected_constraint(qulonglong id) {
  selected_constraint_ = document_.sketch().constraint(id) ? id : 0;
  refresh_scene();
  emit changed();
}

QString SketchController::diagnosis() const {
  switch (diagnosis_.status) {
    case sketchcad::DiagnosisStatus::kConsistent:
      return QStringLiteral("consistent");
    case sketchcad::DiagnosisStatus::kRedundant:
      return QStringLiteral("redundant");
    case sketchcad::DiagnosisStatus::kConflicting:
      return QStringLiteral("conflicting");
    case sketchcad::DiagnosisStatus::kUnknown:
      break;
  }
  return QStringLiteral("unknown");
}

int SketchController::dof() const { return diagnosis_.dof.value_or(-1); }

QString SketchController::diagnosis_reason() const {
  switch (diagnosis_.reason) {
    case sketchcad::UnknownReason::kInvalidGeometry:
      return QStringLiteral("invalid_geometry");
    case sketchcad::UnknownReason::kNumericalFailure:
      return QStringLiteral("numerical_failure");
    case sketchcad::UnknownReason::kIllConditioned:
      return QStringLiteral("ill_conditioned");
    case sketchcad::UnknownReason::kTooLarge:
      return QStringLiteral("too_large");
    case sketchcad::UnknownReason::kNone:
      break;
  }
  return {};
}

QVariantList SketchController::dimension_labels() const {
  QVariantList list;
  const auto has = [](const std::vector<EntityId>& ids, EntityId id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
  };
  for (const auto& g : sketchcad::layout_dimensions(document_.sketch(), view_)) {
    QString text;
    switch (g.kind) {
      case sketchcad::ConstraintKind::kAngle:
        text = format_value(g.value / kDegree) + QStringLiteral("°");
        break;
      case sketchcad::ConstraintKind::kRadius:
        text = QStringLiteral("R") + format_value(g.value);
        break;
      default:
        text = format_value(g.value);
        break;
    }
    // ESKD marks reference dimensions with an asterisk (U10).
    if (g.reference) text += QStringLiteral("*");
    list.append(QVariantMap{
        {"id", QVariant::fromValue<qulonglong>(g.id)},
        {"x", g.text_position.x},
        {"y", g.text_position.y},
        {"angle", g.text_angle / kDegree},
        {"text", text},
        {"reference", g.reference},
        {"bad", !g.reference && (has(diagnosis_.dependent, g.id) ||
                                 has(diagnosis_.violated, g.id))}});
  }
  return list;
}

QVariantList SketchController::constraint_glyphs() const {
  QVariantList list;
  if (!constraint_glyphs_enabled_) return list;
  const auto& sketch = document_.sketch();
  const auto has = [](const std::vector<EntityId>& ids, EntityId id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
  };
  for (const auto& glyph :
       sketchcad::layout_constraint_glyphs(sketch, view_)) {
    list.append(QVariantMap{
        {"id", QVariant::fromValue<qulonglong>(glyph.constraint)},
        {"kind", key_of(glyph.kind)},
        {"x", glyph.position.x},
        {"y", glyph.position.y},
        {"dependent", has(diagnosis_.dependent, glyph.constraint)},
        {"violated", has(diagnosis_.violated, glyph.constraint)},
        {"selected", glyph.constraint == selected_constraint_},
    });
  }
  return list;
}

void SketchController::set_constraint_glyphs_enabled(bool enabled) {
  if (enabled == constraint_glyphs_enabled_) return;
  constraint_glyphs_enabled_ = enabled;
  emit changed();
}

qulonglong SketchController::apply(const QString& key) {
  qulonglong result = 0;
  if (!applicable_.contains(key)) {
    message_ = QStringLiteral("invalid_action");
  } else if (key == QStringLiteral("construction")) {
    const EntityId curve = first_curve();
    message_.clear();
    if (session_.toggle_construction()) result = curve;
  } else {
    Sketch probe = document_.sketch();
    add_action(probe, key);
    std::optional<EntityId> id;
    const bool ok = document_.execute(key.toStdString(), [&](Sketch& s) {
      id = add_action(s, key);
      return id.has_value();
    });
    message_ = ok ? QString() : status_message(last_status_);
    highlight_rejected(ok, probe);
    if (ok) result = *id;
  }
  refresh_scene();
  emit changed();
  return result;
}

bool SketchController::remove_constraint(qulonglong id) {
  const bool ok =
      document_.sketch().constraint(id) &&
      document_.execute("Remove constraint",
                        [&](Sketch& s) { return s.erase(id); });
  message_.clear();
  if (ok) conflict_entities_.clear();
  refresh_scene();
  emit changed();
  return ok;
}

void SketchController::highlight_dependent() {
  conflict_entities_.clear();
  std::vector<EntityId> ids = diagnosis_.dependent;
  ids.insert(ids.end(), diagnosis_.violated.begin(), diagnosis_.violated.end());
  const Sketch& s = document_.sketch();
  for (EntityId id : ids)
    if (const auto c = s.constraint(id))
      for (EntityId e : {c->first, c->second})
        if (e) conflict_entities_.push_back(e);
  refresh_scene();
  emit changed();
}

QVariantList SketchController::selection_properties() const {
  const Sketch& sketch = document_.sketch();
  QVariantList rows;
  const auto row = [&](const QString& label, const QString& value,
                       const QString& unit = {}) {
    rows.push_back(QVariantMap{{"label", label}, {"value", value},
                               {"unit", unit}});
  };
  const QString mm = QStringLiteral("мм"), deg = QStringLiteral("°");
  const auto& selected = session_.selected();
  if (selected.empty()) {
    row(QStringLiteral("Объектов"), QString::number(entity_count()));
    row(QStringLiteral("Ограничений"),
        QString::number(sketch.constraints().size()));
    row(QStringLiteral("DOF"), dof() < 0 ? QStringLiteral("—")
                                         : QString::number(dof()));
    return rows;
  }
  if (selected.size() != 1) return rows;
  const auto entity = sketch.entity(selected.front());
  if (!entity) return rows;
  const auto at = [&](EntityId id) {
    return std::get<SketchPoint>(*sketch.entity(id)).position;
  };
  if (const auto* p = std::get_if<SketchPoint>(&*entity)) {
    row(QStringLiteral("X"), format_value(p->position.x), mm);
    row(QStringLiteral("Y"), format_value(p->position.y), mm);
  } else if (const auto* l = std::get_if<sketchcad::SketchLine>(&*entity)) {
    const Position a = at(l->start), b = at(l->end);
    double angle = std::atan2(b.y - a.y, b.x - a.x) / kDegree;
    angle = std::fmod(angle + 360, 180);
    if (std::abs(angle - 180) < 5e-4) angle = 0;
    row(QStringLiteral("Длина"), format_value(std::hypot(b.x - a.x, b.y - a.y)),
        mm);
    row(QStringLiteral("Угол"), format_value(angle), deg);
  } else if (const auto* c = std::get_if<sketchcad::SketchCircle>(&*entity)) {
    row(QStringLiteral("Радиус"), format_value(c->radius), mm);
    row(QStringLiteral("Диаметр"), format_value(2 * c->radius), mm);
  } else if (const auto* r = std::get_if<sketchcad::SketchArc>(&*entity)) {
    row(QStringLiteral("Радиус"), format_value(r->radius), mm);
    row(QStringLiteral("Угол дуги"), format_value(r->sweep_angle / kDegree),
        deg);
  } else if (const auto* spline =
                 std::get_if<sketchcad::SketchSpline>(&*entity)) {
    row(QStringLiteral("Точек"), QString::number(spline->points.size()));
  }
  return rows;
}

QString SketchController::selection_title() const {
  const auto& selected = session_.selected();
  if (selected.empty()) return QStringLiteral("Эскиз");
  if (selected.size() > 1)
    return QStringLiteral("%1 объекта").arg(selected.size());
  const auto entity = document_.sketch().entity(selected.front());
  if (!entity) return {};
  if (std::holds_alternative<SketchPoint>(*entity))
    return QStringLiteral("Точка");
  if (std::holds_alternative<sketchcad::SketchLine>(*entity))
    return QStringLiteral("Линия");
  if (std::holds_alternative<sketchcad::SketchCircle>(*entity))
    return QStringLiteral("Окружность");
  if (std::holds_alternative<sketchcad::SketchArc>(*entity))
    return QStringLiteral("Дуга");
  return QStringLiteral("Сплайн");
}

// ESKD dimension graphics (dimension-style.adoc) as two SVG layers.
void SketchController::refresh_dimensions() {
  dimension_paths(document_.sketch(), dimension_path_, dimension_arrows_path_);
  dimension_paths(session_.preview(), preview_dimension_path_,
                  preview_dimension_arrows_path_);
}

void SketchController::dimension_paths(const Sketch& sketch, QString& lines,
                                       QString& arrows) const {
  lines.clear();
  arrows.clear();
  for (const auto& g : sketchcad::layout_dimensions(sketch, view_)) {
    for (const auto& [a, b] : g.segments)
      lines += move_to(a) + line_to(b);
    for (const auto& arc : g.arcs) {
      // Pieces of at most half a turn; positive screen sweep is SVG
      // sweep-flag 1 (Y down).
      const int pieces = static_cast<int>(
          std::ceil(std::abs(arc.sweep) / std::numbers::pi - 1e-9));
      const auto at = [&](double angle) {
        return ScreenPoint{arc.center.x + arc.radius * std::cos(angle),
                           arc.center.y + arc.radius * std::sin(angle)};
      };
      lines += move_to(at(arc.start));
      for (int i = 1; i <= std::max(pieces, 1); ++i) {
        const ScreenPoint p =
            at(arc.start + arc.sweep * i / std::max(pieces, 1));
        lines += QStringLiteral("A %1 %1 0 0 %2 %3 %4 ")
                   .arg(num(arc.radius))
                   .arg(arc.sweep > 0 ? 1 : 0)
                   .arg(num(p.x), num(p.y));
      }
    }
    for (const auto& a : g.arrows)
      arrows +=
          move_to(a[0]) + line_to(a[1]) + line_to(a[2]) + QStringLiteral("Z ");
  }
}

void SketchController::set_auto_dimensions(bool enabled) {
  if (enabled == session_.auto_dimensions()) return;
  session_.set_auto_dimensions(enabled);
  emit changed();
}

void SketchController::set_auto_constraints(bool enabled) {
  if (enabled == session_.auto_constraints()) return;
  session_.set_auto_constraints(enabled);
  emit changed();
}

QString SketchController::input_field() const {
  switch (session_.input_field()) {
    case sketchcad::InputField::kLength: return QStringLiteral("length");
    case sketchcad::InputField::kWidth: return QStringLiteral("width");
    case sketchcad::InputField::kHeight: return QStringLiteral("height");
    case sketchcad::InputField::kRadius: return QStringLiteral("radius");
    case sketchcad::InputField::kDistance:
      return QStringLiteral("distance");
    case sketchcad::InputField::kNone: break;
  }
  return {};
}

double SketchController::input_value() const { return session_.input_value(); }

bool SketchController::enter_value(double value) {
  const bool ok = session_.enter_value(value);
  if (ok)
    refresh_tool_message();
  else
    message_ = QStringLiteral("invalid_value");
  refresh_scene();
  emit changed();
  return ok;
}

QVariantList SketchController::preview_dimension_labels() const {
  QVariantList list;
  for (const auto& g : sketchcad::layout_dimensions(session_.preview(), view_)) {
    const QString text = (g.kind == sketchcad::ConstraintKind::kRadius
                              ? QStringLiteral("R") + format_value(g.value)
                              : format_value(g.value)) +
                         (g.reference ? QStringLiteral("*") : QString());
    list.append(QVariantMap{{"x", g.text_position.x},
                            {"y", g.text_position.y},
                            {"angle", g.text_angle / kDegree},
                            {"text", text}});
  }
  return list;
}

bool SketchController::begin_dimension_drag(qulonglong id) {
  if (dragged_dimension_ || document_.gesture_active()) return false;
  // Probe: only dimensions that can be placed start a gesture.
  Sketch probe = document_.sketch();
  const auto c = probe.constraint(id);
  if (!c || !probe.set_dimension_placement(
                id, c->placement.value_or(sketchcad::DimensionPlacement{1})))
    return false;
  if (!document_.begin_gesture("Move dimension")) return false;
  dragged_dimension_ = id;
  return true;
}

// Pointer position to placement (dimension-placement.adoc).
void SketchController::drag_dimension(double x, double y) {
  if (!dragged_dimension_) return;
  const Sketch& sketch = document_.sketch();
  const auto c = sketch.constraint(dragged_dimension_);
  if (!c) return;
  const Position p = world(x, y);
  sketchcad::DimensionPlacement placement;
  switch (c->kind) {
    case sketchcad::ConstraintKind::kLength:
    case sketchcad::ConstraintKind::kDistance:
    case sketchcad::ConstraintKind::kRadius: {
      const auto at = sketchcad::dimension_placement_at(sketch, *c, p);
      if (!at) return;
      placement = *at;
      break;
    }
    case sketchcad::ConstraintKind::kAngle: {
      // The arc centre of this dimension, from the current layout.
      for (const auto& g : sketchcad::layout_dimensions(sketch, view_))
        if (g.id == dragged_dimension_ && !g.arcs.empty()) {
          const Position v = view_.to_world(g.arcs.front().center);
          placement.offset = std::max(std::hypot(p.x - v.x, p.y - v.y), 1.0);
        }
      if (placement.offset <= 0) return;
      break;
    }
    default:
      return;
  }
  const EntityId id = dragged_dimension_;
  document_.gesture_step(
      [&](Sketch& s) { return s.set_dimension_placement(id, placement); });
  refresh_scene();
  emit changed();
}

void SketchController::end_dimension_drag() {
  if (!dragged_dimension_) return;
  dragged_dimension_ = 0;
  document_.end_gesture();
  refresh_scene();
  emit changed();
}

void SketchController::cancel_dimension_drag() {
  if (!dragged_dimension_) return;
  dragged_dimension_ = 0;
  document_.cancel_gesture();
  refresh_scene();
  emit changed();
}

void SketchController::prepare_file_operation() {
  cancel_dimension_drag();
  session_.reset();
  snap_hint_ = false;
  selected_constraint_ = 0;
  conflict_entities_.clear();
  message_.clear();
  analysed_ = false;
  profile_analysed_ = false;
  refresh_scene();
  emit changed();
  emit file_operation_prepared();
}
bool SketchController::load_plan_sketch(const Sketch& plan) {
  if (document_.part_definition()) return false;
  if (!document_.replace(plan, 0, false)) return false;
  reset_after_open();
  return true;
}

void SketchController::reset_after_open() {
  prepare_file_operation();
  fit();
}
