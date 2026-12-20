#include "part_controller.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <vector>

#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>

#include <QFile>
#include <QUrl>
#include <QFileInfo>
#include <utility>

#include "sketchcad/dimension_parameters.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/sketch_import.h"
#include "sketchcad/sketch_offset.h"
#include "image_regions.h"
#include "sketchcad/sketch_text.h"
#include "sketchcad/sketch_fill.h"
#include "sketchcad/sketch_frame.h"
#include "sketchcad/gear_generator.h"
#include "sketchcad/sketch_pattern.h"
#include "sketchcad/shape_export.h"

#include "cad_view.h"
#include "drawing_image.h"
#include "font_outline.h"
#include "sketch_controller.h"

namespace {
QString parameter_message(const sketchcad::ParameterFailure& failure) {
  using E = sketchcad::ParameterError;
  const QString name = QString::fromStdString(failure.name);
  const QString reference = QString::fromStdString(failure.reference);
  QString reason;
  switch (failure.reason) {
    case E::kInvalidName:
      reason = QObject::tr("имя должно начинаться с латинской буквы или _ и содержать только буквы, цифры и _");
      break;
    case E::kDuplicateName:
      reason = QObject::tr("параметр с таким именем уже есть");
      break;
    case E::kEmptyExpression:
      reason = QObject::tr("пустое выражение");
      break;
    case E::kLimit:
      reason = QObject::tr("превышен лимит параметров или длины выражения");
      break;
    case E::kSyntax:
      reason = QObject::tr("ошибка в выражении");
      break;
    case E::kUnknownName:
      reason = QObject::tr("неизвестное имя «%1»").arg(reference);
      break;
    case E::kCycle:
      reason = QObject::tr("циклическая ссылка на «%1»").arg(reference);
      break;
    case E::kDivisionByZero:
      reason = QObject::tr("деление на ноль");
      break;
    case E::kNotFinite:
      reason = QObject::tr("результат не является конечным числом");
      break;
    case E::kOutOfRange:
      reason = QObject::tr("значение вне допустимого диапазона");
      break;
    case E::kNone:
      break;
  }
  if (name.isEmpty())
    return QObject::tr("Выражение размера: %1.").arg(reason);
  return QObject::tr("Параметр «%1»: %2.").arg(name, reason);
}

QString dimension_failure_message(
    const sketchcad::DimensionParameterFailure& failure) {
  if (failure.parameter.reason != sketchcad::ParameterError::kNone)
    return parameter_message(failure.parameter);
  if (failure.invalid_value)
    return QObject::tr("Формула даёт недопустимое значение размера.");
  if (failure.solve_failed)
    return QObject::tr(
        "После изменения параметров размеры эскиза не удаётся выполнить. "
        "Проверьте размеры и связи.");
  return QObject::tr("Не удалось применить формулы размеров.");
}

std::optional<double> resolved_value(
    const sketchcad::Length& value,
    const std::vector<sketchcad::PartParameter>& parameters) {
  const auto evaluated = sketchcad::evaluate_parameters(parameters);
  const auto* values = std::get_if<sketchcad::ParameterValues>(&evaluated);
  if (!values) return std::nullopt;
  const auto resolved = value.resolve(*values);
  if (const auto* number = std::get_if<double>(&resolved)) return *number;
  return std::nullopt;
}

QString failure(sketchcad::ExtrusionError error) {
  using E = sketchcad::ExtrusionError;
  switch (error) {
    case E::kInvalidHeight: return QObject::tr("Высота должна быть больше 0,00001 и не больше 1000000 мм.");
    case E::kUnsatisfiedConstraints: return QObject::tr("Размеры или связи эскиза не выполнены.");
    case E::kInvalidProfile: return QObject::tr("Нужен замкнутый контур без пересечений.");
    case E::kInvalidTaper: return QObject::tr("Сужение должно быть больше 0 и не больше 100.");
    case E::kMultipleProfiles: return QObject::tr("Пока поддерживается один внешний контур с отверстиями.");
    case E::kKernelFailure: return QObject::tr("Не удалось построить тело OCCT.");
    case E::kInvalidSolid: return QObject::tr("Тело не прошло проверку геометрии.");
  }
  return {};
}
}

PartController::PartController(SketchController& controller, QObject* parent)
    : QObject(parent), controller_(controller), document_(controller.document_) {
  document_.set_model_validator([this](const auto& source, auto height) {
    return validate(source, height);
  });
  document_.set_part_validator([this](const auto& part) { return validate_part(part); });
  connect(&controller_, &SketchController::changed, this, &PartController::refresh);
  connect(&controller_, &SketchController::file_operation_prepared,
          this, &PartController::reset);
  refresh();
}

PartController::~PartController() {
  document_.set_model_validator([](const auto&, auto height) { return !height; });
  document_.set_part_validator([](const auto&) { return false; });
}

bool PartController::validate(const sketchcad::Sketch& source,
                              std::optional<double> height) {
  if (!height) return true;
  const auto result = sketchcad::extrude(source, *height);
  if (const auto* error = std::get_if<sketchcad::ExtrusionError>(&result)) {
    error_ = failure(*error) + tr(" Для перестройки контура можно удалить выдавливание.");
    emit changed();
    return false;
  }
  if (!previewing_) error_.clear();
  return true;
}

void PartController::update_sketch_support_reference() {
  if (!document_.part_definition()) {
    controller_.clear_support_reference();
    return;
  }
  const auto active = document_.active_sketch();
  const auto& features = document_.part_definition()->features;
  const sketchcad::PartSketch* sketch = nullptr;
  for (const auto& feature : features)
    if (feature.id == active)
      if (const auto* value = std::get_if<sketchcad::PartSketch>(
              &feature.operation))
        sketch = value;
  if (!sketch || (!sketch->support.is_body() &&
                  !sketch->support.is_fixed() &&
                  !sketch->support.is_face())) {
    controller_.clear_support_reference();
    return;
  }
  const auto format_mm = [](double value) {
    QString text = QString::number(value, 'f', 1);
    if (text.endsWith(QStringLiteral(".0"))) text.chop(2);
    return text;
  };
  const auto fallback_bounds = [&]() -> std::optional<std::array<double, 6>> {
    if (committed_) return committed_->bounds;
    return std::nullopt;
  };
  const auto body_bounds = [&](sketchcad::FeatureId body)
      -> std::optional<std::array<double, 6>> {
    for (std::size_t index = 0;
         index < bodies_.size() && index < body_feature_ids_.size(); ++index)
      if (body_feature_ids_[index] == body) return bodies_[index].bounds;
    return fallback_bounds();
  };
  const auto add_corner = [](const std::array<double, 6>& b, int x, int y,
                             int z) {
    return std::array<double, 3>{
        x ? b[3] : b[0], y ? b[4] : b[1], z ? b[5] : b[2]};
  };
  std::optional<sketchcad::SketchFrame> frame;
  const TopoDS_Shape* shape = nullptr;
  QString face;
  std::vector<sketchcad::Position> fallback;
  if (sketch->support.is_body()) {
    const auto bounds = body_bounds(sketch->support.support);
    if (!bounds) {
      controller_.clear_support_reference();
      return;
    }
    const double span_x = (*bounds)[3] - (*bounds)[0];
    const double span_y = (*bounds)[4] - (*bounds)[1];
    const double span_z = (*bounds)[5] - (*bounds)[2];
    double width = 0;
    double height = 0;
    switch (sketch->support.face) {
      case sketchcad::BodyFace::kTop:
        width = span_x;
        height = span_y;
        face = tr("верхняя грань");
        break;
      case sketchcad::BodyFace::kBottom:
        width = span_x;
        height = span_y;
        face = tr("нижняя грань");
        break;
      case sketchcad::BodyFace::kFront:
        width = span_x;
        height = span_z;
        face = tr("передняя грань");
        break;
      case sketchcad::BodyFace::kBack:
        width = span_x;
        height = span_z;
        face = tr("задняя грань");
        break;
      case sketchcad::BodyFace::kRight:
        width = span_y;
        height = span_z;
        face = tr("правая грань");
        break;
      case sketchcad::BodyFace::kLeft:
        width = span_y;
        height = span_z;
        face = tr("левая грань");
        break;
    }
    if (!(width > 0) || !(height > 0)) {
      controller_.clear_support_reference();
      return;
    }
    frame = sketchcad::body_frame(*bounds, sketch->support.face);
    fallback = {{-width / 2.0, -height / 2.0},
                {width / 2.0, -height / 2.0},
                {width / 2.0, height / 2.0},
                {-width / 2.0, height / 2.0}};
    for (std::size_t index = 0;
         index < bodies_.size() && index < body_feature_ids_.size(); ++index)
      if (body_feature_ids_[index] == sketch->support.support)
        shape = &bodies_[index].shape;
  } else {
    if (sketch->support.is_face()) {
      for (std::size_t index = 0;
           index < bodies_.size() && index < body_feature_ids_.size(); ++index)
        if (body_feature_ids_[index] == sketch->support.support) {
          shape = &bodies_[index].shape;
          break;
        }
      if (!shape) {
        controller_.clear_support_reference();
        return;
      }
      const auto plane = sketchcad::resolve_planar_face(
          *shape, sketch->support.face_reference, sketch->support.offset);
      if (!plane) {
        controller_.clear_support_reference();
        return;
      }
      frame = sketchcad::fixed_plane_frame(*plane);
    } else {
      frame = sketchcad::fixed_plane_frame(sketch->support.fixed);
    }
    face = tr("выбранная грань");
    const auto bounds = fallback_bounds();
    if (frame && bounds) {
      double min_u = std::numeric_limits<double>::infinity();
      double max_u = -std::numeric_limits<double>::infinity();
      double min_v = std::numeric_limits<double>::infinity();
      double max_v = -std::numeric_limits<double>::infinity();
      for (int x = 0; x < 2; ++x)
        for (int y = 0; y < 2; ++y)
          for (int z = 0; z < 2; ++z) {
            const auto corner = add_corner(*bounds, x, y, z);
            const double dx = corner[0] - frame->origin[0];
            const double dy = corner[1] - frame->origin[1];
            const double dz = corner[2] - frame->origin[2];
            const double u =
                dx * frame->u[0] + dy * frame->u[1] + dz * frame->u[2];
            const double v =
                dx * frame->v[0] + dy * frame->v[1] + dz * frame->v[2];
            min_u = std::min(min_u, u);
            max_u = std::max(max_u, u);
            min_v = std::min(min_v, v);
            max_v = std::max(max_v, v);
          }
      if (max_u > min_u && max_v > min_v)
        fallback = {{min_u, min_v},
                    {max_u, min_v},
                    {max_u, max_v},
                    {min_u, max_v}};
    }
  }
  if (committed_ && !shape) shape = &committed_->shape;
  if (frame && shape && !shape->IsNull()) {
    const auto loops = sketchcad::face_reference_contours(*shape, *frame);
    if (!loops.empty()) {
      double min_u = std::numeric_limits<double>::infinity();
      double max_u = -std::numeric_limits<double>::infinity();
      double min_v = std::numeric_limits<double>::infinity();
      double max_v = -std::numeric_limits<double>::infinity();
      for (const auto& loop : loops)
        for (const auto& point : loop) {
          min_u = std::min(min_u, point.x);
          max_u = std::max(max_u, point.x);
          min_v = std::min(min_v, point.y);
          max_v = std::max(max_v, point.y);
        }
      // Count contours nested inside another contour: those are the hole wires
      // of the selected face.
      int holes = 0;
      for (std::size_t index = 0; index < loops.size(); ++index) {
        if (loops[index].empty()) continue;
        const auto& point = loops[index].front();
        bool inside = false;
        for (std::size_t other = 0; other < loops.size() && !inside; ++other) {
          if (other == index || loops[other].size() < 3) continue;
          bool hit = false;
          const auto& polygon = loops[other];
          for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size();
               j = i++) {
            const auto& a = polygon[i];
            const auto& b = polygon[j];
            if (((a.y > point.y) != (b.y > point.y)) &&
                (point.x < (b.x - a.x) * (point.y - a.y) /
                                   (b.y - a.y) +
                               a.x))
              hit = !hit;
          }
          inside = hit;
        }
        if (inside) ++holes;
      }
      QString label = tr("Опора: %1 · %2 × %3 мм")
                          .arg(face, format_mm(max_u - min_u),
                               format_mm(max_v - min_v));
      if (holes > 0) label += tr(" · отверстий: %1").arg(holes);
      controller_.set_support_reference(loops, label);
      return;
    }
  }
  if (fallback.empty()) {
    controller_.clear_support_reference();
    return;
  }
  double width = 0;
  double height = 0;
  for (const auto& point : fallback) {
    width = std::max(width, point.x - fallback.front().x);
    height = std::max(height, point.y - fallback.front().y);
  }
  const QString label = tr("Опора: %1 · %2 × %3 мм")
                            .arg(face, format_mm(width), format_mm(height));
  controller_.set_support_reference(fallback, label);
}

void PartController::refresh() {
  if (document_.gesture_active()) return;
  if (assembly_mode_ && !document_.part_definition())
    clear_assembly_state();
  if (revision_seen_ == document_.revision()) return;
  // Edge references belong to the body that existed when they were picked.
  // Any document revision may have replaced it, so the selection cannot be
  // carried across changes (Undo/Redo, removal, open, another operation).
  clear_selection_state();
  if (previewing_ && preview_revision_ != document_.revision()) {
    previewing_ = false;
    preview_cut_ = false;
    preview_bounded_cut_ = false;
    preview_ai_ = false;
    preview_fillet_ = false;
  preview_chamfer_ = false;
    candidate_.reset();
  }
  revision_seen_ = document_.revision();
  committed_.reset();
  bodies_.clear();
  error_.clear();
  sync_extrusion_direction();
  if (document_.part_definition()) {
    if (const auto height = document_.extrusion_height()) input_height_ = *height;
    const auto part = *document_.part_definition();
    if (part.features.empty() && !part.assembly.models.empty()) {
      committed_.reset();
      bodies_.clear();
      body_feature_ids_.clear();
      error_.clear();
      if (assembly_mode_) update_assembly_geometry();
      publish();
      update_sketch_support_reference();
      emit changed();
      return;
    }
    committed_ = build(part);
    apply_layer_visibility();
    if (assembly_mode_) update_assembly_geometry();
    publish();
    update_sketch_support_reference();
    emit changed();
    return;
  }
  if (const auto height = document_.extrusion_height()) {
    input_height_ = *height;
    auto result = sketchcad::extrude(document_.sketch(), *height);
    if (auto* solid = std::get_if<sketchcad::Extrusion>(&result)) {
      committed_ = std::move(*solid);
      bodies_ = {*committed_};
    }
    else error_ = failure(std::get<sketchcad::ExtrusionError>(result));
  }
  update_sketch_support_reference();
  publish();
  emit changed();
}

bool PartController::begin_fillet(double radius, const QString& body) {
  if (!has_extrusion()) return false;
  clear_selection_state();
  controller_.prepare_file_operation();
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  if (!body.isEmpty()) {
    bool valid = false;
    const auto requested = body.toULongLong(&valid);
    if (!valid) return false;
    for (const auto& feature : part.features)
      if (feature.id == requested &&
          !std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  } else {
    for (const auto& feature : part.features)
      if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  }
  const auto id = document_.allocate_feature_id();
  if (!tip || !id) return false;
  part.features.push_back({*id, sketchcad::PartFilletAllEdges{tip, radius}});
  candidate_definition_ = std::move(part);
  preview_revision_ = document_.revision();
  preview_cut_ = false;
  preview_bounded_cut_ = false;
  preview_ai_ = false;
  preview_fillet_ = true;
  preview_chamfer_ = false;
  previewing_ = true;
  return preview_fillet(radius);
}

std::optional<sketchcad::EdgeReference> PartController::parse_edge_reference(
    const QVariantList& values) {
  if (values.size() != 6) return std::nullopt;
  sketchcad::EdgeReference reference;
  for (int i = 0; i < 6; ++i) {
    bool ok = false;
    reference[i] = values[i].toDouble(&ok);
    if (!ok || !std::isfinite(reference[i])) return std::nullopt;
  }
  return reference;
}

QVariantList PartController::selected_edges() const {
  QVariantList rows;
  for (const auto& edge : selected_edges_)
    rows.push_back(QVariantList{edge[0], edge[1], edge[2], edge[3], edge[4], edge[5]});
  return rows;
}

bool PartController::toggle_edge(const QVariantList& reference) {
  const auto parsed = parse_edge_reference(reference);
  if (!parsed) return false;
  const auto found = std::find(selected_edges_.begin(), selected_edges_.end(), *parsed);
  if (found == selected_edges_.end()) selected_edges_.push_back(*parsed);
  else selected_edges_.erase(found);
  error_.clear();
  publish_selection();
  emit changed();
  return true;
}

void PartController::clear_edges() {
  if (selected_edges_.empty()) return;
  selected_edges_.clear();
  error_.clear();
  publish_selection();
  emit changed();
}

void PartController::clear_selection_state() {
  selected_edges_.clear();
}

void PartController::select_body(const QString& id) {
  bool valid = false;
  const auto value = id.toULongLong(&valid);
  if (!valid) {
    selected_body_.reset();
    return;
  }
  const auto part = definition();
  for (const auto& feature : part.features)
    if (feature.id == value &&
        !std::holds_alternative<sketchcad::PartSketch>(feature.operation)) {
      selected_body_ = value;
      return;
    }
  selected_body_.reset();
}

bool PartController::begin_selected_fillet() {
  if (selected_edges_.empty()) {
    error_ = tr("Сначала выберите хотя бы одно ребро в окне детали.");
    emit changed();
    return false;
  }
  // prepare_file_operation() resets part preview state, and reset() clears the
  // selection because it also serves Open. Keep the picked references so the
  // selected-edge preview survives that preparation and cancel can retry.
  const auto references = selected_edges_;
  const bool started = begin_fillet_edges(selected_edges());
  if (previewing_) {
    selected_edges_ = references;
    publish_selection();
    emit changed();
  }
  return started;
}

bool PartController::begin_selected_chamfer() {
  if (selected_edges_.empty()) {
    error_ = tr("Сначала выберите хотя бы одно ребро в окне детали.");
    emit changed();
    return false;
  }
  const auto references = selected_edges_;
  const bool started = begin_chamfer_edges(selected_edges());
  if (previewing_) {
    selected_edges_ = references;
    publish_selection();
    emit changed();
  }
  return started;
}

bool PartController::begin_fillet_edges(const QVariantList& edges) {
  if (!has_extrusion() || edges.isEmpty()) return false;
  // Malformed input is rejected before any state changes; well-formed
  // references that fail to rebuild leave an editable preview, as begin_fillet.
  std::vector<sketchcad::EdgeReference> references;
  for (const auto& item : edges) {
    const auto reference = parse_edge_reference(item.toList());
    if (!reference) return false;
    references.push_back(*reference);
  }
  controller_.prepare_file_operation();
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  for (const auto& feature : part.features)
    if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation)) tip = feature.id;
  const auto id = document_.allocate_feature_id();
  if (!tip || !id) return false;
  part.features.push_back({*id, sketchcad::PartFilletEdges{tip, 1, std::move(references)}});
  candidate_definition_ = std::move(part);
  preview_revision_ = document_.revision();
  preview_cut_ = false;
  preview_bounded_cut_ = false;
  preview_ai_ = false;
  preview_fillet_ = true;
  preview_chamfer_ = false;
  previewing_ = true;
  return preview_fillet(1);
}

bool PartController::preview_fillet(double radius) {
  if (!previewing_ || !preview_fillet_ || !candidate_definition_ ||
      document_.revision() != preview_revision_ || document_.gesture_active()) return false;
  auto& operation = candidate_definition_->features.back().operation;
  if (auto* all = std::get_if<sketchcad::PartFilletAllEdges>(&operation))
    all->radius = radius;
  else if (auto* selected = std::get_if<sketchcad::PartFilletEdges>(&operation))
    selected->radius = radius;
  else return false;
  error_.clear();
  candidate_ = build(*candidate_definition_);
  publish();
  emit changed();
  return candidate_.has_value();
}

bool PartController::begin_chamfer(double distance, const QString& body) {
  if (!has_extrusion()) return false;
  clear_selection_state();
  controller_.prepare_file_operation();
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  if (!body.isEmpty()) {
    bool valid = false;
    const auto requested = body.toULongLong(&valid);
    if (!valid) return false;
    for (const auto& feature : part.features)
      if (feature.id == requested &&
          !std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  } else {
    for (const auto& feature : part.features)
      if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  }
  const auto id = document_.allocate_feature_id();
  if (!tip || !id) return false;
  part.features.push_back({*id, sketchcad::PartChamferAllEdges{tip, distance}});
  candidate_definition_ = std::move(part);
  preview_revision_ = document_.revision();
  preview_cut_ = false;
  preview_bounded_cut_ = false;
  preview_ai_ = false;
  preview_fillet_ = false;
  preview_chamfer_ = true;
  previewing_ = true;
  return preview_chamfer(distance);
}

bool PartController::begin_chamfer_edges(const QVariantList& edges) {
  if (!has_extrusion() || edges.isEmpty()) return false;
  std::vector<sketchcad::EdgeReference> references;
  for (const auto& item : edges) {
    const auto reference = parse_edge_reference(item.toList());
    if (!reference) return false;
    references.push_back(*reference);
  }
  controller_.prepare_file_operation();
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  for (const auto& feature : part.features)
    if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
      tip = feature.id;
  const auto id = document_.allocate_feature_id();
  if (!tip || !id) return false;
  part.features.push_back(
      {*id, sketchcad::PartChamferEdges{tip, 1, std::move(references)}});
  candidate_definition_ = std::move(part);
  preview_revision_ = document_.revision();
  preview_cut_ = false;
  preview_bounded_cut_ = false;
  preview_ai_ = false;
  preview_fillet_ = false;
  preview_chamfer_ = true;
  previewing_ = true;
  return preview_chamfer(1);
}

bool PartController::preview_chamfer(double distance) {
  if (!previewing_ || !preview_chamfer_ || !candidate_definition_ ||
      document_.revision() != preview_revision_ ||
      document_.gesture_active())
    return false;
  auto& operation = candidate_definition_->features.back().operation;
  if (auto* all = std::get_if<sketchcad::PartChamferAllEdges>(&operation))
    all->distance = distance;
  else if (auto* selected =
               std::get_if<sketchcad::PartChamferEdges>(&operation))
    selected->distance = distance;
  else
    return false;
  error_.clear();
  candidate_ = build(*candidate_definition_);
  publish();
  emit changed();
  return candidate_.has_value();
}

bool PartController::has_body() const {
  const auto part = document_.part_definition();
  if (!part) return false;
  return std::any_of(part->features.begin(), part->features.end(),
                     [](const sketchcad::PartFeature& feature) {
                       return !std::holds_alternative<sketchcad::PartSketch>(
                           feature.operation);
                     });
}

bool PartController::has_extrusion() const {
  return document_.extrusion_height().has_value() || has_body();
}

bool PartController::can_add_gear() const {
  return !previewing_ && !has_extrusion() && !document_.part_definition() &&
         document_.sketch().entities().empty() &&
         document_.sketch().constraints().empty();
}

bool PartController::begin_preview() {
  clear_selection_state();
  controller_.prepare_file_operation();
  preview_revision_ = document_.revision();
  preview_cut_ = false;
  preview_bounded_cut_ = false;
  preview_fillet_ = false;
  preview_chamfer_ = false;
  previewing_ = true;
  sync_extrusion_direction();
  input_height_ = document_.extrusion_height().value_or(10);
  if (const auto part = document_.part_definition()) {
    candidate_definition_ = *part;
    const bool has_extrusion = std::any_of(
        candidate_definition_->features.begin(),
        candidate_definition_->features.end(),
        [](const sketchcad::PartFeature& feature) {
          return std::holds_alternative<sketchcad::PartExtrusion>(
              feature.operation);
        });
    if (!has_extrusion) {
      if (const auto id = document_.allocate_feature_id()) {
        candidate_definition_->features.push_back(
            {*id, sketchcad::PartExtrusion{
                      candidate_definition_->features.front().id,
                      input_height_, extrusion_reversed_}});
      } else {
        previewing_ = false;
        publish();
        emit changed();
        return false;
      }
    }
    error_.clear();
    candidate_ = build(*candidate_definition_);
    publish();
    emit changed();
    if (!candidate_) {
      previewing_ = false;
      publish();
      emit changed();
      return false;
    }
    return true;
  }
  if (!preview_height(input_height_)) {
    previewing_ = false;
    publish();
    emit changed();
    return false;
  }
  return true;
}

bool PartController::preview_height(const QVariant& height) {
  if (!previewing_ || document_.revision() != preview_revision_ ||
      document_.gesture_active()) return false;
  if (preview_cut_ || preview_fillet_ || preview_chamfer_) return false;
  const auto length = parse_length(height);
  if (!length) {
    error_ = tr("Высота должна быть числом или формулой.");
    emit changed();
    return false;
  }
  const bool part_candidate =
      document_.part_definition().has_value() || extrusion_reversed_;
  if (part_candidate) {
    if (!candidate_definition_) {
      candidate_definition_ = document_.part_definition().value_or(definition());
    }
    if (!sketchcad::part_height(*candidate_definition_)) {
      const auto id = document_.allocate_feature_id();
      if (!id) return false;
      candidate_definition_->features.push_back({*id, sketchcad::PartExtrusion{
          candidate_definition_->features.front().id, *length,
          extrusion_reversed_}});
    }
    for (auto& feature : candidate_definition_->features)
      if (auto* e = std::get_if<sketchcad::PartExtrusion>(&feature.operation)) {
        e->height = *length;
        e->reversed = extrusion_reversed_;
      }
    error_.clear();
    candidate_ = build(*candidate_definition_);
    if (candidate_) {
      const auto resolved = sketchcad::part_height(*candidate_definition_);
      if (resolved) input_height_ = *resolved;
    }
    publish();
    emit changed();
    return candidate_.has_value();
  }
  candidate_definition_.reset();
  if (length->is_expression()) {
    error_ = tr("Выражения доступны в режиме «Деталь» после добавления параметров.");
    emit changed();
    return false;
  }
  const double value = length->millimetres();
  input_height_ = value;
  auto result = sketchcad::extrude(document_.sketch(), value);
  candidate_.reset();
  error_.clear();
  if (auto* solid = std::get_if<sketchcad::Extrusion>(&result)) candidate_ = std::move(*solid);
  else error_ = failure(std::get<sketchcad::ExtrusionError>(result));
  publish();
  emit changed();
  return candidate_.has_value();
}

bool PartController::set_extrusion_direction(bool inward) {
  if (!previewing_ || preview_cut_ || preview_fillet_ ||
      preview_chamfer_ || preview_ai_ ||
      document_.revision() != preview_revision_)
    return false;
  if (extrusion_reversed_ == inward) return true;
  extrusion_reversed_ = inward;
  return preview_height(input_height_);
}

void PartController::sync_extrusion_direction() {
  extrusion_reversed_ = false;
  const auto part = document_.part_definition();
  if (!part) return;
  for (const auto& feature : part->features) {
    if (const auto* extrusion =
            std::get_if<sketchcad::PartExtrusion>(&feature.operation)) {
      extrusion_reversed_ = extrusion->reversed;
      return;
    }
  }
}

bool PartController::can_confirm() const {
  return previewing_ && candidate_ && !document_.gesture_active() &&
         preview_revision_ == document_.revision();
}

bool PartController::confirm() {
  if (!can_confirm()) return false;
  const std::string label = preview_ai_ ? preview_label_
      : preview_fillet_ ? "Fillet"
      : preview_chamfer_ ? "Chamfer"
      : preview_bounded_cut_ ? "Bounded cut"
      : preview_cut_ ? "Through cut" : "Extrusion";
  const bool ok = candidate_definition_
      ? document_.set_part(*candidate_definition_, label)
      : document_.set_extrusion_height(input_height_);
  if (!ok) return false;
  clear_selection_state();
  previewing_ = false;
  preview_cut_ = false;
  preview_bounded_cut_ = false;
  preview_ai_ = false;
  preview_fillet_ = false;
  preview_chamfer_ = false;
  candidate_.reset();
  candidate_definition_.reset();
  revision_seen_.reset();
  notify_document();
  return true;
}

void PartController::cancel() {
  previewing_ = false;
  preview_cut_ = false;
  preview_bounded_cut_ = false;
  preview_ai_ = false;
  preview_fillet_ = false;
  preview_chamfer_ = false;
  candidate_definition_.reset();
  candidate_.reset();
  error_.clear();
  sync_extrusion_direction();
  input_height_ = document_.extrusion_height().value_or(10);
  publish();
  emit changed();
}

bool PartController::remove() {
  clear_selection_state();
  if (!document_.set_extrusion_height(std::nullopt)) {
    error_ = tr("Сначала удалите зависимые построения с конца списка.");
    emit changed();
    return false;
  }
  cancel();
  notify_document();
  return true;
}

void PartController::reset() {
  clear_selection_state();
  clear_assembly_state();
  cancel();
  revision_seen_.reset();
  refresh();
}

void PartController::notify_document() {
  controller_.refresh_scene();
  emit controller_.changed();
}

double PartController::volume() const {
  const auto& body = previewing_ ? candidate_ : committed_;
  return body ? body->volume : 0;
}

namespace {
bool same_plane(const sketchcad::SketchFrame& frame,
                const sketchcad::FixedPlane& plane) {
  const auto near = [](const auto& a, const auto& b) {
    return std::abs(a[0] - b[0]) < 1e-4 && std::abs(a[1] - b[1]) < 1e-4 &&
           std::abs(a[2] - b[2]) < 1e-4;
  };
  return near(frame.origin, plane.origin) && near(frame.normal, plane.normal) &&
         near(frame.u, plane.x_axis);
}

std::optional<QColor> parse_layer_color(const std::string& text) {
  const QString value = QString::fromStdString(text);
  if ((value.size() != 7 && value.size() != 9) || value.front() != '#')
    return std::nullopt;
  bool ok = true;
  const auto byte = [&](int offset) {
    bool local = false;
    const int parsed = value.mid(offset, 2).toInt(&local, 16);
    ok = ok && local;
    return parsed;
  };
  const int red = byte(1);
  const int green = byte(3);
  const int blue = byte(5);
  const int alpha = value.size() == 9 ? byte(7) : 255;
  if (!ok) return std::nullopt;
  return QColor(red, green, blue, alpha);
}

QString qml_layer_color(const std::string& rgba) {
  const auto color = parse_layer_color(rgba);
  if (!color) return QString::fromStdString(rgba);
  return color->name(QColor::HexArgb);
}

std::string layer_color_rgba(const QColor& color) {
  return QStringLiteral("#%1%2%3%4")
      .arg(color.red(), 2, 16, QLatin1Char('0'))
      .arg(color.green(), 2, 16, QLatin1Char('0'))
      .arg(color.blue(), 2, 16, QLatin1Char('0'))
      .arg(color.alpha(), 2, 16, QLatin1Char('0'))
      .toUpper()
      .toStdString();
}

std::optional<QColor> parse_svg_fill(const std::string& fill) {
  if (fill.empty()) return std::nullopt;
  if (const auto hex = parse_layer_color(fill); hex) return *hex;
  const QColor named(QString::fromStdString(fill));
  if (named.isValid()) return named;
  return std::nullopt;
}

std::optional<sketchcad::Sketch> sketch_from_trace_contours(
    const sketchcad::TraceContours& contours) {
  if (contours.outer.size() < 3) return std::nullopt;
  sketchcad::Sketch sketch;
  if (!sketch.create_spline(contours.outer, true)) return std::nullopt;
  for (const auto& hole : contours.holes) {
    if (hole.size() < 3) continue;
    if (!sketch.create_spline(hole, true)) return std::nullopt;
  }
  return sketch;
}

bool layer_effective_visible(
    const std::vector<sketchcad::PartLayer>& layers, const std::string& name,
    std::set<std::string> seen = {}) {
  if (!seen.insert(name).second) return true;
  for (const auto& layer : layers)
    if (layer.name == name) {
      if (!layer.visible) return false;
      if (layer.parent.empty()) return true;
      return layer_effective_visible(layers, layer.parent, std::move(seen));
    }
  return true;
}
}  // namespace

QVariantList PartController::layers() const {
  QVariantList rows;
  const auto part = document_.part_definition();
  if (!part) return rows;
  for (const auto& layer : part->layers) {
    int depth = 0;
    std::string parent = layer.parent;
    std::set<std::string> seen;
    while (!parent.empty() && seen.insert(parent).second) {
      ++depth;
      std::string next;
      for (const auto& candidate : part->layers)
        if (candidate.name == parent) {
          next = candidate.parent;
          break;
        }
      parent = next;
    }
    rows.push_back(QVariantMap{{"name", QString::fromStdString(layer.name)},
                                {"color", qml_layer_color(layer.color)},
                                {"visible", layer.visible},
                                {"parent", QString::fromStdString(layer.parent)},
                                {"depth", depth},
                                {"effectiveVisible",
                                 layer_effective_visible(part->layers,
                                                         layer.name)}});
  }
  return rows;
}

void PartController::apply_layer_visibility() {
  const auto part = document_.part_definition();
  if (!part || bodies_.empty()) return;
  std::map<std::string, bool> visible_layers;
  for (const auto& layer : part->layers)
    visible_layers[layer.name] = layer.visible;
  std::vector<sketchcad::Extrusion> visible_bodies;
  for (std::size_t index = 0; index < bodies_.size(); ++index) {
    std::string layer_name = "main";
    if (index < body_feature_ids_.size())
      for (const auto& feature : part->features)
        if (feature.id == body_feature_ids_[index]) {
          layer_name = feature.layer;
          break;
        }
    if (layer_effective_visible(part->layers, layer_name))
      visible_bodies.push_back(bodies_[index]);
  }
  if (visible_bodies.size() == bodies_.size()) return;
  if (visible_bodies.empty()) {
    committed_.reset();
    return;
  }
  BRep_Builder builder;
  TopoDS_Compound compound;
  builder.MakeCompound(compound);
  double volume = 0;
  std::array<double, 6> bounds = visible_bodies.front().bounds;
  for (const auto& body : visible_bodies) {
    builder.Add(compound, body.shape);
    volume += body.volume;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      bounds[axis] = std::min(bounds[axis], body.bounds[axis]);
      bounds[axis + 3] = std::max(bounds[axis + 3], body.bounds[axis + 3]);
    }
  }
  if (committed_) {
    committed_->shape = compound;
    committed_->volume = volume;
    committed_->bounds = bounds;
  }
}

bool PartController::add_layer(const QString& name, const QString& color,
                               const QString& parent) {
  clear_selection_state();
  if (!document_.part_definition() || name.trimmed().isEmpty()) return false;
  auto part = definition();
  for (const auto& layer : part.layers)
    if (layer.name == name.toStdString()) return false;
  if (!parent.isEmpty()) {
    bool parent_found = false;
    for (const auto& layer : part.layers)
      if (layer.name == parent.toStdString()) parent_found = true;
    if (!parent_found) return false;
  }
  sketchcad::PartLayer layer;
  layer.name = name.toStdString();
  layer.color = color.toStdString();
  layer.parent = parent.toStdString();
  part.layers.push_back(layer);
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Add layer")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_layer_color(const QString& name,
                                     const QColor& color) {
  if (!document_.part_definition() || name.trimmed().isEmpty() ||
      !color.isValid()) {
    error_ = tr("Укажите существующий слой и корректный цвет.");
    emit changed();
    return false;
  }
  auto part = definition();
  bool found = false;
  for (auto& layer : part.layers) {
    if (layer.name != name.toStdString()) continue;
    layer.color = layer_color_rgba(color);
    found = true;
    break;
  }
  if (!found) {
    error_ = tr("Слой не найден.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Set layer color")) return false;
  revision_seen_.reset();
  notify_document();
  error_.clear();
  emit changed();
  return true;
}

bool PartController::set_layer_parent(const QString& name,
                                      const QString& parent) {
  clear_selection_state();
  if (!document_.part_definition()) return false;
  if (name == parent) return false;
  auto part = definition();
  bool found = false;
  bool parent_found = parent.isEmpty();
  for (const auto& layer : part.layers)
    if (layer.name == name) found = true;
    else if (layer.name == parent.toStdString()) parent_found = true;
  if (!found || !parent_found) return false;
  for (auto& layer : part.layers)
    if (layer.name == name.toStdString()) layer.parent = parent.toStdString();
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Reparent layer")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_layer_visible(const QString& name, bool visible) {
  clear_selection_state();
  if (!document_.part_definition()) return false;
  auto part = definition();
  bool found = false;
  for (auto& layer : part.layers)
    if (layer.name == name.toStdString()) {
      layer.visible = visible;
      found = true;
    }
  if (!found) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), visible ? "Show layer" : "Hide layer"))
    return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_feature_layer(const QString& id,
                                       const QString& layer) {
  clear_selection_state();
  if (!document_.part_definition() || layer.trimmed().isEmpty()) return false;
  bool valid = false;
  const auto requested = id.toULongLong(&valid);
  if (!valid) return false;
  auto part = definition();
  bool found = false;
  for (auto& feature : part.features)
    if (feature.id == requested) {
      feature.layer = layer.toStdString();
      found = true;
    }
  if (!found) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Assign layer")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

int PartController::bodyCount() const {
  return static_cast<int>(bodies_.size());
}

double PartController::clearance() const {
  const auto part = document_.part_definition();
  return part ? part->clearance : 0;
}

void PartController::attach_view(QObject* view) {
  view_ = qobject_cast<CadView*>(view);
  publish();
}

void PartController::publish() {
  if (!view_) return;
  publish_selection();
  if (assembly_mode_) {
    if (assembly_shape_ && !assembly_colored_components_.empty())
      view_->show_colored_shape(*assembly_shape_,
                                assembly_colored_components_);
    else
      view_->show_shape(assembly_shape_ ? *assembly_shape_ : TopoDS_Shape{});
    return;
  }
  const auto& body = previewing_ && candidate_ ? candidate_ : committed_;
  view_->show_shape(body ? body->shape : TopoDS_Shape{});
}

void PartController::publish_selection() {
  if (view_) view_->set_selected_edges(selected_edges_);
}

std::optional<sketchcad::Extrusion> PartController::build(
    const sketchcad::PartDefinition& definition) {
  auto result = sketchcad::rebuild_part(definition);
  if (auto* built = std::get_if<sketchcad::PartBuild>(&result)) {
    bodies_ = built->bodies;
    body_feature_ids_ = built->body_ids;
    return built->body;
  }
  const auto& error = std::get<sketchcad::PartFailure>(result);
  if (error.reason == sketchcad::PartError::kInvalidScript &&
      error.script_error) {
    error_ = tr("Скрипт: %1").arg(QString::fromStdString(
                  error.script_error->message));
  } else if (error.reason == sketchcad::PartError::kInvalidParameter &&
      error.parameter) {
    error_ = parameter_message(*error.parameter);
  } else if (error.reason == sketchcad::PartError::kInvalidDepth)
    error_ = tr("Глубина должна быть больше 0 и меньше толщины тела по выбранной опоре.");
  else if (error.extrusion_error)
    error_ = failure(*error.extrusion_error);
  else
    error_ = tr("Не удалось перестроить операцию %1. Проверьте профиль и пересечение с телом.")
                 .arg(QString::number(error.feature));
  return std::nullopt;
}

bool PartController::validate_part(const sketchcad::PartDefinition& definition) {
  if (!sketchcad::valid_part_definition(definition)) {
    build(definition);
    if (error_.isEmpty())
      error_ = tr("Параметры или выражения детали недопустимы.");
    emit changed();
    return false;
  }
  // A lone sketch (or a sketch-only chain while the user is still drawing)
  // has no body to rebuild until the next preview; the same rule the part
  // workspace always used.
  if (definition.features.size() == 1) return true;
  bool sketch_only = true;
  for (const auto& feature : definition.features)
    sketch_only = sketch_only &&
                  (std::holds_alternative<sketchcad::PartSketch>(feature.operation) ||
                   std::holds_alternative<sketchcad::PartSketchPattern>(feature.operation) ||
                   std::holds_alternative<sketchcad::PartSketchMirror>(feature.operation) ||
                   std::holds_alternative<sketchcad::PartSketchText>(feature.operation));
  if (sketch_only) return true;
  const bool ok = build(definition).has_value();
  if (!ok) emit changed();
  return ok;
}

QString PartController::render_drawing_sheet(int width, int height) const {
  if (!committed_) {
    drawing_auto_dimensions_.clear();
    drawing_auto_revision_ = -1;
    return {};
  }
  std::vector<sketchcad::DrawingAutoDimension> auto_dimensions;
  const auto url =
      sketchcad::render_part_drawing_data_url(definition(), width, height,
                                              &auto_dimensions);
  if (!url) return {};
  drawing_auto_dimensions_.clear();
  for (const auto& dimension : auto_dimensions) {
    const QString view = QString::fromStdString(dimension.view);
    QString detail = QStringLiteral("view=%1").arg(view);
    if (dimension.count > 1)
      detail = QStringLiteral("count=%1; ").arg(dimension.count) + detail;
    drawing_auto_dimensions_.push_back(
        QVariantMap{{"kind", QString::fromStdString(dimension.kind)},
                    {"label", QString::fromStdString(dimension.label)},
                    {"value", dimension.value},
                    {"unit", QStringLiteral("mm")},
                    {"feature", QStringLiteral("geometry")},
                    {"detail", detail}});
  }
  drawing_auto_revision_ = static_cast<qint64>(document_.revision());
  return QString::fromStdString(*url);
}

QVariantList PartController::drawing_dimensions() const {
  QVariantList rows;
  if (!committed_) return rows;
  const auto dimensions =
      sketchcad::collect_dimensions(definition(), {}, committed_->bounds);
  for (const auto& dimension : dimensions) {
    rows.push_back(QVariantMap{
        {"kind", QString::fromStdString(dimension.kind)},
        {"label", QString::fromStdString(dimension.label)},
        {"value", dimension.value},
        {"unit", QString::fromStdString(dimension.unit)},
        {"feature", QString::fromStdString(dimension.feature)},
        {"detail", QString::fromStdString(dimension.detail)}});
  }
  if (drawing_auto_revision_ != static_cast<qint64>(document_.revision())) {
    // The sheet was not rendered in this revision (for example a test asks
    // for the list directly): extract the same dimensions without an image.
    drawing_auto_dimensions_.clear();
    for (const auto& dimension :
         sketchcad::collect_part_auto_dimensions(definition())) {
      const QString view = QString::fromStdString(dimension.view);
      QString detail = QStringLiteral("view=%1").arg(view);
      if (dimension.count > 1)
        detail = QStringLiteral("count=%1; ").arg(dimension.count) + detail;
      drawing_auto_dimensions_.push_back(
          QVariantMap{{"kind", QString::fromStdString(dimension.kind)},
                      {"label", QString::fromStdString(dimension.label)},
                      {"value", dimension.value},
                      {"unit", QStringLiteral("mm")},
                      {"feature", QStringLiteral("geometry")},
                      {"detail", detail}});
    }
    drawing_auto_revision_ = static_cast<qint64>(document_.revision());
  }
  for (const auto& row : drawing_auto_dimensions_) rows.push_back(row);
  return rows;
}

sketchcad::PartDefinition PartController::current_definition() const {
  return definition();
}

sketchcad::PartDefinition PartController::definition() const {
  if (document_.part_definition()) return *document_.part_definition();
  return {{{1, sketchcad::PartSketch{document_.base_sketch(),
                                     sketchcad::SketchSupport::plane(
                                         sketchcad::SketchPlane::kXy)}},
           {2, sketchcad::PartExtrusion{1, document_.extrusion_height().value_or(10)}}}};
}

bool PartController::add_fixed_plane_sketch(const QVariantList& plane) {
  return add_offset_plane_sketch(plane, 0.0);
}

bool PartController::add_offset_plane_sketch(const QVariantList& plane, double offset) {
  if (plane.size() != 9) return false;
  std::array<double, 9> values{};
  for (int index = 0; index < 9; ++index) {
    bool ok = false;
    values[static_cast<std::size_t>(index)] = plane[index].toDouble(&ok);
    if (!ok || !std::isfinite(values[static_cast<std::size_t>(index)]))
      return false;
  }
  if (!std::isfinite(offset) || std::abs(offset) > 10000.0) {
    error_ = tr("Смещение плоскости должно быть конечным числом в пределах ±10000 мм.");
    emit changed();
    return false;
  }
  sketchcad::FixedPlane fixed;
  fixed.origin = {values[0], values[1], values[2]};
  fixed.normal = {values[3], values[4], values[5]};
  fixed.x_axis = {values[6], values[7], values[8]};
  if (!sketchcad::fixed_plane_frame(fixed)) {
    error_ = tr("Плоскость грани некорректна.");
    emit changed();
    return false;
  }
  fixed.origin[0] += fixed.normal[0] * offset;
  fixed.origin[1] += fixed.normal[1] * offset;
  fixed.origin[2] += fixed.normal[2] * offset;
  if (!document_.part_definition() && !document_.extrusion_height()) {
    error_ = tr("Сначала постройте тело, затем выберите грань.");
    emit changed();
    return false;
  }
  if (document_.part_definition()) {
    const auto& plane_frame_value = fixed;
    for (const auto& feature : document_.part_definition()->features) {
      const auto* sketch = std::get_if<sketchcad::PartSketch>(&feature.operation);
      if (!sketch) continue;
      std::optional<sketchcad::SketchFrame> frame;
      if (sketch->support.is_fixed()) {
        frame = sketchcad::fixed_plane_frame(sketch->support.fixed);
      } else if (sketch->support.is_body()) {
        for (std::size_t index = 0; index < bodies_.size(); ++index)
          if (index < body_feature_ids_.size() &&
              body_feature_ids_[index] == sketch->support.support) {
            frame = sketchcad::body_frame(bodies_[index].bounds,
                                          sketch->support.face);
            break;
          }
      } else if (sketch->support.is_face()) {
        for (std::size_t index = 0;
             index < bodies_.size() && index < body_feature_ids_.size();
             ++index)
          if (body_feature_ids_[index] == sketch->support.support) {
            const auto on_body = sketchcad::resolve_planar_face(
                bodies_[index].shape, sketch->support.face_reference,
                sketch->support.offset);
            if (on_body) frame = sketchcad::fixed_plane_frame(*on_body);
            break;
          }
      }
      if (frame && same_plane(*frame, plane_frame_value)) {
        if (!document_.select_sketch(feature.id)) return false;
        revision_seen_.reset();
        notify_document();
        controller_.fit();
        return true;
      }
    }
  }
  clear_selection_state();
  controller_.prepare_file_operation();
  auto part = definition();
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartSketch{sketchcad::Sketch{},
                                  sketchcad::SketchSupport::fixed_plane(
                                      fixed)}});
  if (!document_.set_part(std::move(part), "Sketch on fixed plane"))
    return false;
  if (!document_.select_sketch(*id)) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  return true;
}

bool PartController::add_mid_plane_sketch(const QVariantList& first,
                                          const QVariantList& second) {
  auto parse = [](const QVariantList& plane, std::array<double, 9>& values) {
    if (plane.size() != 9) return false;
    for (int index = 0; index < 9; ++index) {
      bool ok = false;
      values[static_cast<std::size_t>(index)] = plane[index].toDouble(&ok);
      if (!ok || !std::isfinite(values[static_cast<std::size_t>(index)]))
        return false;
    }
    return true;
  };
  std::array<double, 9> a{};
  std::array<double, 9> b{};
  if (!parse(first, a) || !parse(second, b)) return false;
  sketchcad::FixedPlane one{a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8]};
  sketchcad::FixedPlane two{b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8]};
  if (!sketchcad::fixed_plane_frame(one) ||
      !sketchcad::fixed_plane_frame(two)) {
    error_ = tr("Плоскость грани некорректна.");
    emit changed();
    return false;
  }
  auto dot = [](const std::array<double, 3>& left,
                const std::array<double, 3>& right) {
    return left[0] * right[0] + left[1] * right[1] + left[2] * right[2];
  };
  const double alignment = dot(one.normal, two.normal);
  if (std::abs(alignment) < 1.0 - 1e-6) {
    error_ = tr("Грани должны быть параллельны.");
    emit changed();
    return false;
  }
  const double sign = alignment >= 0 ? 1.0 : -1.0;
  const double first_offset = dot(one.normal, one.origin);
  const double second_offset = sign * dot(two.normal, two.origin);
  if (std::abs(first_offset - second_offset) < 1e-6) {
    error_ = tr("Грани лежат в одной плоскости.");
    emit changed();
    return false;
  }
  sketchcad::FixedPlane middle;
  middle.origin = {(one.origin[0] + two.origin[0]) / 2.0,
                   (one.origin[1] + two.origin[1]) / 2.0,
                   (one.origin[2] + two.origin[2]) / 2.0};
  middle.normal = one.normal;
  middle.x_axis = one.x_axis;
  if (!sketchcad::fixed_plane_frame(middle)) {
    error_ = tr("Средняя плоскость некорректна.");
    emit changed();
    return false;
  }
  return add_fixed_plane_sketch(QVariantList{
      middle.origin[0], middle.origin[1], middle.origin[2],
      middle.normal[0], middle.normal[1], middle.normal[2],
      middle.x_axis[0], middle.x_axis[1], middle.x_axis[2]});
}

bool PartController::add_face_plane_sketch(const QVariantList& plane,
                                          double offset, const QString& body) {
  if (previewing_) return false;
  std::array<double, 9> values{};
  bool parsed = plane.size() == 9;
  for (int index = 0; parsed && index < 9; ++index) {
    bool ok = false;
    values[static_cast<std::size_t>(index)] = plane[index].toDouble(&ok);
    if (!ok || !std::isfinite(values[static_cast<std::size_t>(index)]))
      parsed = false;
  }
  if (!parsed || !std::isfinite(offset) || std::abs(offset) > 10000.0)
    return add_offset_plane_sketch(plane, offset);
  sketchcad::FixedPlane picked;
  picked.origin = {values[0], values[1], values[2]};
  picked.normal = {values[3], values[4], values[5]};
  picked.x_axis = {values[6], values[7], values[8]};
  if (!sketchcad::fixed_plane_frame(picked))
    return add_offset_plane_sketch(plane, offset);
  auto part = definition();
  sketchcad::FeatureId target_id = 0;
  const sketchcad::Extrusion* target = nullptr;
  if (!body.isEmpty()) {
    bool valid = false;
    const auto requested = body.toULongLong(&valid);
    if (valid) {
      for (std::size_t index = 0;
           index < bodies_.size() && index < body_feature_ids_.size(); ++index)
        if (body_feature_ids_[index] == requested) {
          target_id = requested;
          target = &bodies_[index];
          break;
        }
      if (!target && bodies_.size() == 1) {
        for (const auto& feature : part.features)
          if (feature.id == requested &&
              !std::holds_alternative<sketchcad::PartSketch>(
                  feature.operation)) {
            target_id = requested;
            target = &bodies_.front();
            break;
          }
      }
    }
  } else if (!body_feature_ids_.empty() && !bodies_.empty()) {
    target_id = body_feature_ids_.back();
    target = &bodies_.back();
  } else if (bodies_.size() == 1) {
    for (const auto& feature : part.features)
      if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        target_id = feature.id;
    if (target_id) target = &bodies_.front();
  }
  if (target) {
    const auto reference =
        sketchcad::describe_planar_face(target->shape, picked);
    if (reference) {
      sketchcad::FixedPlane shifted = picked;
      shifted.origin[0] += shifted.normal[0] * offset;
      shifted.origin[1] += shifted.normal[1] * offset;
      shifted.origin[2] += shifted.normal[2] * offset;
      if (sketchcad::fixed_plane_frame(shifted)) {
        for (const auto& feature : part.features) {
          const auto* sketch =
              std::get_if<sketchcad::PartSketch>(&feature.operation);
          if (!sketch) continue;
          std::optional<sketchcad::SketchFrame> frame;
          if (sketch->support.is_fixed()) {
            frame = sketchcad::fixed_plane_frame(sketch->support.fixed);
          } else if (sketch->support.is_body()) {
            for (std::size_t index = 0;
                 index < bodies_.size() && index < body_feature_ids_.size();
                 ++index)
              if (body_feature_ids_[index] == sketch->support.support) {
                frame = sketchcad::body_frame(bodies_[index].bounds,
                                              sketch->support.face);
                break;
              }
          } else if (sketch->support.is_face()) {
            for (std::size_t index = 0;
                 index < bodies_.size() && index < body_feature_ids_.size();
                 ++index)
              if (body_feature_ids_[index] == sketch->support.support) {
                const auto plane_on_body = sketchcad::resolve_planar_face(
                    bodies_[index].shape, sketch->support.face_reference,
                    sketch->support.offset);
                if (plane_on_body)
                  frame = sketchcad::fixed_plane_frame(*plane_on_body);
                break;
              }
          }
          if (frame && same_plane(*frame, shifted)) {
            if (!document_.select_sketch(feature.id)) return false;
            revision_seen_.reset();
            notify_document();
            controller_.fit();
            error_.clear();
            return true;
          }
        }
        clear_selection_state();
        controller_.prepare_file_operation();
        const auto id = document_.allocate_feature_id();
        if (!id) return false;
        part.features.push_back(
            {*id, sketchcad::PartSketch{
                      sketchcad::Sketch{},
                      sketchcad::SketchSupport::face_plane(
                          target_id, *reference, offset)}});
        if (!sketchcad::valid_part_definition(part)) {
          error_ = tr("Эскиз на выбранной грани недопустим.");
          emit changed();
          return false;
        }
        if (!document_.set_part(std::move(part), "Sketch on face")) {
          error_ = tr("Не удалось создать эскиз на грани.");
          emit changed();
          return false;
        }
        if (!document_.select_sketch(*id)) return false;
        revision_seen_.reset();
        notify_document();
        controller_.fit();
        error_.clear();
        return true;
      }
    }
  }
  return add_offset_plane_sketch(plane, offset);
}

bool PartController::add_shell(double thickness, int opening,
                               const QString& body) {
  if (previewing_) return false;
  if (!std::isfinite(thickness) || thickness <= 0) {
    error_ = tr("Толщина стенки должна быть положительным числом.");
    emit changed();
    return false;
  }
  if (opening < 0 || opening > 5) return false;
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  if (!body.isEmpty()) {
    bool valid = false;
    const auto requested = body.toULongLong(&valid);
    if (!valid) return false;
    for (const auto& feature : part.features)
      if (feature.id == requested &&
          !std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  } else {
    for (const auto& feature : part.features)
      if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  }
  const auto id = document_.allocate_feature_id();
  if (!tip || !id) return false;
  part.features.push_back(
      {*id, sketchcad::PartShell{tip, thickness,
                                 static_cast<sketchcad::BodyFace>(opening)}});
  clear_selection_state();
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Shell")) {
    error_ = tr("Оболочка не построена для выбранного тела.");
    emit changed();
    return false;
  }
  revision_seen_.reset();
  notify_document();
  error_.clear();
  emit changed();
  return true;
}

bool PartController::add_through_hole(const QVariantList& plane,
                                      double diameter, double offset_x,
                                      double offset_y, const QString& body) {
  if (previewing_) return false;
  if (plane.size() != 9) return false;
  std::array<double, 9> values{};
  for (int index = 0; index < 9; ++index) {
    bool ok = false;
    values[static_cast<std::size_t>(index)] = plane[index].toDouble(&ok);
    if (!ok || !std::isfinite(values[static_cast<std::size_t>(index)]))
      return false;
  }
  if (!std::isfinite(diameter) || diameter <= 0 ||
      !std::isfinite(offset_x) || !std::isfinite(offset_y) ||
      std::abs(offset_x) > 10000.0 || std::abs(offset_y) > 10000.0) {
    error_ = tr("Диаметр и смещения отверстия должны быть корректными.");
    emit changed();
    return false;
  }
  sketchcad::FixedPlane fixed;
  fixed.origin = {values[0], values[1], values[2]};
  fixed.normal = {values[3], values[4], values[5]};
  fixed.x_axis = {values[6], values[7], values[8]};
  if (!sketchcad::fixed_plane_frame(fixed)) {
    error_ = tr("Плоскость грани некорректна.");
    emit changed();
    return false;
  }
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  if (!body.isEmpty()) {
    bool valid = false;
    const auto requested = body.toULongLong(&valid);
    if (!valid) return false;
    for (const auto& feature : part.features)
      if (feature.id == requested &&
          !std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  } else {
    for (const auto& feature : part.features)
      if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  }
  if (!tip) {
    error_ = tr("Сначала постройте тело.");
    emit changed();
    return false;
  }
  const auto sketch_id = document_.allocate_feature_id();
  if (!sketch_id) return false;
  const auto cut_id = document_.allocate_feature_id();
  if (!cut_id) return false;
  sketchcad::Sketch circle_sketch;
  const auto center =
      circle_sketch.create_point(sketchcad::Position{offset_x, offset_y});
  if (!center || !circle_sketch.create_circle(*center, diameter / 2.0)) {
    error_ = tr("Не удалось построить окружность отверстия.");
    emit changed();
    return false;
  }
  part.features.push_back(
      {*sketch_id, sketchcad::PartSketch{
                       std::move(circle_sketch),
                       sketchcad::SketchSupport::fixed_plane(fixed)}});
  part.features.push_back(
      {*cut_id, sketchcad::PartThroughCut{*sketch_id, tip}});
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Отверстие недопустимо для выбранного тела.");
    emit changed();
    return false;
  }
  const auto built = sketchcad::rebuild_part(part);
  if (!std::holds_alternative<sketchcad::PartBuild>(built)) {
    error_ = tr("Отверстие не пересекает выбранное тело.");
    emit changed();
    return false;
  }
  if (!(std::get<sketchcad::PartBuild>(built).body.volume < volume() - 1e-6)) {
    error_ = tr("Отверстие не пересекает выбранное тело.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Through hole")) {
    error_ = tr("Не удалось построить отверстие.");
    emit changed();
    return false;
  }
  revision_seen_.reset();
  notify_document();
  error_.clear();
  emit changed();
  return true;
}

bool PartController::add_body_mirror(int axis, const QString& body) {
  if (previewing_ || axis < 0 || axis > 2) return false;
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  if (!body.isEmpty()) {
    bool valid = false;
    const auto requested = body.toULongLong(&valid);
    if (!valid) return false;
    for (const auto& feature : part.features)
      if (feature.id == requested &&
          !std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  } else {
    for (const auto& feature : part.features)
      if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  }
  if (!tip) {
    error_ = tr("Сначала постройте тело.");
    emit changed();
    return false;
  }
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartBodyMirror{
                tip, static_cast<sketchcad::PrimitiveAxis>(axis)}});
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Зеркало тела недоступно для выбранной последовательности.");
    emit changed();
    return false;
  }
  clear_selection_state();
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Mirror body")) {
    error_ = tr("Не удалось отразить тело.");
    emit changed();
    return false;
  }
  revision_seen_.reset();
  notify_document();
  error_.clear();
  emit changed();
  return true;
}

bool PartController::add_body_pattern(int count_x, int count_y, double step_x,
                                      double step_y, const QString& body) {
  if (previewing_) return false;
  const int copies = count_x * count_y;
  if (count_x < 1 || count_y < 1 || count_x > 32 || count_y > 32 ||
      copies < 2 || copies > 64 || !std::isfinite(step_x) ||
      !std::isfinite(step_y) || std::abs(step_x) > 1000 ||
      std::abs(step_y) > 1000 || (count_x > 1 && step_x == 0) ||
      (count_y > 1 && step_y == 0)) {
    error_ = tr("Параметры массива недопустимы.");
    emit changed();
    return false;
  }
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  if (!body.isEmpty()) {
    bool valid = false;
    const auto requested = body.toULongLong(&valid);
    if (!valid) return false;
    for (const auto& feature : part.features)
      if (feature.id == requested &&
          !std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  } else {
    for (const auto& feature : part.features)
      if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  }
  if (!tip) {
    error_ = tr("Сначала постройте тело.");
    emit changed();
    return false;
  }
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartBodyPattern{tip, count_x, count_y, step_x, step_y}});
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Массив тела недоступен для выбранной последовательности.");
    emit changed();
    return false;
  }
  clear_selection_state();
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Pattern body")) {
    error_ = tr("Не удалось построить массив тела.");
    emit changed();
    return false;
  }
  revision_seen_.reset();
  notify_document();
  error_.clear();
  emit changed();
  return true;
}

bool PartController::add_top_sketch() {
  return add_body_sketch(QStringLiteral("top"));
}

bool PartController::add_gear(int teeth, double module, double face_width,
                              double bore_diameter, double hub_diameter,
                              double hub_protrusion) {
  if (previewing_) return false;
  if (!can_add_gear()) {
    error_ = tr("Шестерню можно создать только в новой детали до построения тела.");
    emit changed();
    return false;
  }
  const sketchcad::GearParameters parameters{teeth, module, face_width,
                                             bore_diameter, hub_diameter,
                                             hub_protrusion};
  switch (sketchcad::validate_gear_parameters(parameters)) {
    case sketchcad::GearError::kNone:
      break;
    case sketchcad::GearError::kTeeth:
      error_ = tr("Число зубьев должно быть целым от 8 до 120.");
      emit changed();
      return false;
    case sketchcad::GearError::kModule:
      error_ = tr("Модуль должен быть положительным числом.");
      emit changed();
      return false;
    case sketchcad::GearError::kFaceWidth:
      error_ = tr("Ширина венца должна быть положительной.");
      emit changed();
      return false;
    case sketchcad::GearError::kBore:
      error_ = tr("Отверстие должно быть в диапазоне от 0 до диаметра впадин.");
      emit changed();
      return false;
    case sketchcad::GearError::kHubDiameter:
      error_ = tr("Диаметр ступицы должен быть больше отверстия и меньше диаметра впадин.");
      emit changed();
      return false;
    case sketchcad::GearError::kHubProtrusion:
      error_ = tr("Выступ ступицы должен быть неотрицательным.");
      emit changed();
      return false;
    case sketchcad::GearError::kProfile:
      error_ = tr("Не удалось построить профиль шестерни.");
      emit changed();
      return false;
  }
  const auto part = sketchcad::make_gear_part(parameters);
  if (!part) {
    error_ = tr("Не удалось построить профиль шестерни.");
    emit changed();
    return false;
  }
  const auto built = sketchcad::rebuild_part(*part);
  if (!std::holds_alternative<sketchcad::PartBuild>(built)) {
    error_ = tr("Не удалось построить тело шестерни.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(*part, "Gear")) {
    error_ = tr("Не удалось сохранить шестерню в документе.");
    emit changed();
    return false;
  }
  clear_selection_state();
  revision_seen_.reset();
  notify_document();
  error_.clear();
  emit changed();
  return true;
}

bool PartController::add_base_sketch(const QString& plane) {
  clear_selection_state();
  if (has_extrusion() || document_.part_definition()) {
    error_ = QStringLiteral("profile_unsupported_support");
    emit changed();
    return false;
  }
  std::optional<sketchcad::SketchPlane> selected;
  if (plane == QStringLiteral("xy")) selected = sketchcad::SketchPlane::kXy;
  if (plane == QStringLiteral("xz")) selected = sketchcad::SketchPlane::kXz;
  if (plane == QStringLiteral("yz")) selected = sketchcad::SketchPlane::kYz;
  if (!selected) {
    error_ = QStringLiteral("profile_unsupported_support");
    emit changed();
    return false;
  }
  if (*selected == sketchcad::SketchPlane::kXy) {
    // The implicit first sketch already is the global XY sketch.
    if (document_.extrusion_height()) return false;
    error_.clear();
    controller_.fit();
    emit changed();
    return true;
  }
  if (!document_.sketch().entities().empty() || !document_.sketch().constraints().empty()) {
    error_ = tr("Сначала очистите эскиз: смена плоскости недоступна для существующей геометрии.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  auto part = definition();
  const auto base = part.features.front().id;
  // Replace the implicit base sketch with an explicit datum-plane sketch; the
  // base feature keeps its ID so dependent references stay stable.
  part.features.front().operation =
      sketchcad::PartSketch{sketchcad::Sketch{}, sketchcad::SketchSupport::plane(*selected)};
  if (part.features.size() > 1) part.features.pop_back();
  error_.clear();
  if (!document_.set_part(std::move(part), "Sketch on model plane")) return false;
  if (!document_.select_sketch(base)) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  return true;
}

bool PartController::add_body_sketch(const QString& face,
                                     const QString& body) {
  clear_selection_state();
  if (!has_extrusion()) return false;
  std::optional<sketchcad::BodyFace> selected;
  if (face == QStringLiteral("top")) selected = sketchcad::BodyFace::kTop;
  if (face == QStringLiteral("bottom")) selected = sketchcad::BodyFace::kBottom;
  if (face == QStringLiteral("front")) selected = sketchcad::BodyFace::kFront;
  if (face == QStringLiteral("back")) selected = sketchcad::BodyFace::kBack;
  if (face == QStringLiteral("right")) selected = sketchcad::BodyFace::kRight;
  if (face == QStringLiteral("left")) selected = sketchcad::BodyFace::kLeft;
  if (!selected) {
    error_ = QStringLiteral("profile_unsupported_support");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  if (!body.isEmpty()) {
    bool valid = false;
    const auto requested = body.toULongLong(&valid);
    if (!valid) return false;
    for (const auto& feature : part.features)
      if (feature.id == requested &&
          !std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
    if (!tip) return false;
  } else {
    for (const auto& feature : part.features)
      if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        tip = feature.id;
  }
  if (!tip) return false;
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back({*id, sketchcad::PartSketch{
      sketchcad::Sketch{}, sketchcad::SketchSupport::body(tip, *selected)}});
  error_.clear();
  if (!document_.set_part(std::move(part), "Sketch on body plane")) return false;
  if (!document_.select_sketch(*id)) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  return true;
}

bool PartController::set_clearance(double millimetres) {
  clear_selection_state();
  if (!std::isfinite(millimetres) || millimetres < 0 || millimetres > 100)
    return false;
  if (!document_.part_definition()) return false;
  auto part = definition();
  part.clearance = millimetres;
  if (!sketchcad::valid_part_definition(part)) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Set cut clearance")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::add_parametric_text(const QString& text, double height,
                                         double depth, bool raised,
                                         const QString& face) {
  clear_selection_state();
  if (!document_.part_definition() || text.trimmed().isEmpty() ||
      !(height > 0) || !(depth > 0))
    return false;
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  for (const auto& feature : part.features)
    if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation) &&
        !std::holds_alternative<sketchcad::PartSketchPattern>(feature.operation) &&
        !std::holds_alternative<sketchcad::PartSketchMirror>(feature.operation) &&
        !std::holds_alternative<sketchcad::PartSketchText>(feature.operation))
      tip = feature.id;
  if (!tip) return false;
  const auto text_id = document_.allocate_feature_id();
  if (!text_id) return false;
  const auto cut_id = document_.allocate_feature_id();
  if (!cut_id) return false;
  sketchcad::BodyFace face_value = sketchcad::BodyFace::kTop;
  if (face == QStringLiteral("bottom")) face_value = sketchcad::BodyFace::kBottom;
  else if (face == QStringLiteral("front")) face_value = sketchcad::BodyFace::kFront;
  else if (face == QStringLiteral("back")) face_value = sketchcad::BodyFace::kBack;
  else if (face == QStringLiteral("right")) face_value = sketchcad::BodyFace::kRight;
  else if (face == QStringLiteral("left")) face_value = sketchcad::BodyFace::kLeft;
  part.features.push_back(
      {*text_id, sketchcad::PartSketchText{tip, text.toStdString(), height,
                                           face_value}});
  if (raised)
    part.features.push_back(
        {*cut_id, sketchcad::PartEmboss{*text_id, tip,
                                        sketchcad::Length(depth)}});
  else
    part.features.push_back(
        {*cut_id, sketchcad::PartBoundedCut{*text_id, tip,
                                            sketchcad::Length(depth)}});
  if (!sketchcad::valid_part_definition(part) ||
      std::holds_alternative<sketchcad::PartFailure>(
          sketchcad::rebuild_part(part))) {
    error_ = tr("Текст не строится: проверьте высоту/глубину.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Parametric text deboss"))
    return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_text_parameters(const QString& id, const QString& text,
                                         double height) {
  clear_selection_state();
  if (!document_.part_definition() || text.trimmed().isEmpty() ||
      !(height > 0))
    return false;
  bool valid = false;
  const auto requested = id.toULongLong(&valid);
  if (!valid) return false;
  auto part = definition();
  bool found = false;
  for (auto& feature : part.features) {
    if (feature.id != requested) continue;
    auto* value = std::get_if<sketchcad::PartSketchText>(&feature.operation);
    if (!value) break;
    value->text = text.toStdString();
    value->height = height;
    found = true;
    break;
  }
  if (!found || !sketchcad::valid_part_definition(part)) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Edit text parameters")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::add_parametric_mirror(bool mirror_x) {
  clear_selection_state();
  const auto seeds = controller_.selected_entities();
  if (seeds.empty()) {
    error_ = tr("Выделите контур в эскизе для зеркала.");
    emit changed();
    return false;
  }
  auto part = document_.part_definition().value_or(
      sketchcad::PartDefinition{});
  sketchcad::FeatureId source = 0;
  if (part.features.empty()) {
    const auto id = document_.allocate_feature_id();
    if (!id) return false;
    part.features.push_back(
        {*id, sketchcad::PartSketch{controller_.document().sketch(),
                                    sketchcad::SketchSupport::plane(
                                        sketchcad::SketchPlane::kXy)}});
    source = *id;
  } else {
    source = document_.active_sketch();
    bool found = false;
    for (const auto& feature : part.features)
      if (feature.id == source &&
          std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        found = true;
    if (!found) return false;
  }
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartSketchMirror{source, seeds, mirror_x}});
  if (!sketchcad::valid_part_definition(part)) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Parametric sketch mirror"))
    return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_mirror_axis(const QString& id, bool mirror_x) {
  clear_selection_state();
  if (!document_.part_definition()) return false;
  bool valid = false;
  const auto requested = id.toULongLong(&valid);
  if (!valid) return false;
  auto part = definition();
  bool found = false;
  for (auto& feature : part.features) {
    if (feature.id != requested) continue;
    auto* mirror = std::get_if<sketchcad::PartSketchMirror>(&feature.operation);
    if (!mirror) break;
    mirror->mirror_x = mirror_x;
    found = true;
    break;
  }
  if (!found || !sketchcad::valid_part_definition(part)) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Edit sketch mirror")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_fillet_radius(const QString& id, double radius) {
  clear_selection_state();
  if (!document_.part_definition() || !std::isfinite(radius) || radius <= 0)
    return false;
  bool valid = false;
  const auto requested = id.toULongLong(&valid);
  if (!valid) return false;
  auto part = definition();
  bool found = false;
  for (auto& feature : part.features) {
    if (feature.id != requested) continue;
    if (auto* fillet =
            std::get_if<sketchcad::PartFilletAllEdges>(&feature.operation))
      fillet->radius = radius;
    else if (auto* selected =
                 std::get_if<sketchcad::PartFilletEdges>(&feature.operation))
      selected->radius = radius;
    else
      break;
    found = true;
    break;
  }
  if (!found || !sketchcad::valid_part_definition(part)) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Edit fillet")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_chamfer_distance(const QString& id, double distance) {
  clear_selection_state();
  if (!document_.part_definition() || !std::isfinite(distance) || distance <= 0)
    return false;
  bool valid = false;
  const auto requested = id.toULongLong(&valid);
  if (!valid) return false;
  auto part = definition();
  bool found = false;
  for (auto& feature : part.features) {
    if (feature.id != requested) continue;
    if (auto* chamfer =
            std::get_if<sketchcad::PartChamferAllEdges>(&feature.operation))
      chamfer->distance = distance;
    else if (auto* selected =
                 std::get_if<sketchcad::PartChamferEdges>(&feature.operation))
      selected->distance = distance;
    else
      break;
    found = true;
    break;
  }
  if (!found || !sketchcad::valid_part_definition(part)) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Edit chamfer")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_shell_parameters(const QString& id, double thickness,
                                          int opening) {
  clear_selection_state();
  if (!document_.part_definition() || !std::isfinite(thickness) ||
      thickness <= 0 || opening < 0 || opening > 5)
    return false;
  bool valid = false;
  const auto requested = id.toULongLong(&valid);
  if (!valid) return false;
  auto part = definition();
  bool found = false;
  for (auto& feature : part.features) {
    if (feature.id != requested) continue;
    auto* shell = std::get_if<sketchcad::PartShell>(&feature.operation);
    if (!shell) break;
    shell->thickness = thickness;
    shell->opening = static_cast<sketchcad::BodyFace>(opening);
    found = true;
    break;
  }
  if (!found || !sketchcad::valid_part_definition(part)) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Edit shell")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::add_honeycomb_fill_sketch(double cell, double wall,
                                               double margin, bool flat_top) {
  clear_selection_state();
  if (!document_.part_definition()) {
    error_ = tr("Сначала постройте тело, затем сделайте эскиз на его грани.");
    emit changed();
    return false;
  }
  const auto active = document_.active_sketch();
  auto part = definition();
  const sketchcad::PartSketch* source = nullptr;
  for (const auto& feature : part.features)
    if (feature.id == active)
      if (const auto* sketch = std::get_if<sketchcad::PartSketch>(
              &feature.operation))
        source = sketch;
  if (!source ||
      (!source->support.is_body() && !source->support.is_fixed() &&
       !source->support.is_face())) {
    error_ = tr("Заполнение доступно в эскизе на грани тела или выбранной плоскости.");
    emit changed();
    return false;
  }
  const auto seeds = controller_.selected_entities();
  const sketchcad::HoneycombFillParams params{cell, wall, margin, flat_top};
  const auto filled = sketchcad::honeycomb_fill(source->sketch, seeds, params);
  if (!filled) {
    error_ = tr("Нужна замкнутая область; проверьте размер соты, стенку и отступ.");
    emit changed();
    return false;
  }
  const auto support = source->support;
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartSketch{std::move(*filled), support}});
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Заполнение нельзя разместить на этой опоре.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Honeycomb fill sketch"))
    return false;
  if (!document_.select_sketch(*id)) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  error_.clear();
  emit changed();
  return true;
}

bool PartController::add_font_sketch(const QString& font_path,
                                     const QString& text, double height) {
  clear_selection_state();
  if (!document_.part_definition()) {
    error_ = tr("Сначала постройте тело, затем сделайте эскиз на его грани.");
    emit changed();
    return false;
  }
  const auto active = document_.active_sketch();
  auto part = definition();
  const sketchcad::PartSketch* source = nullptr;
  for (const auto& feature : part.features)
    if (feature.id == active)
      if (const auto* sketch =
              std::get_if<sketchcad::PartSketch>(&feature.operation))
        source = sketch;
  if (!source) {
    error_ = tr("Импорт шрифта доступен в эскизе на грани тела или плоскости.");
    emit changed();
    return false;
  }
  const auto outline = sketchcad::font_text_sketch(font_path, text, height);
  if (!outline) {
    error_ = tr("Не удалось прочитать шрифт или построить текст. Проверьте TTF/OTF, текст и высоту.");
    emit changed();
    return false;
  }
  const auto support = source->support;
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartSketch{std::move(*outline), support}});
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Импорт шрифта нельзя разместить на этой опоре.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Custom font sketch")) return false;
  if (!document_.select_sketch(*id)) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  error_.clear();
  emit changed();
  return true;
}

bool PartController::add_diamond_fill_sketch(double step_x, double step_y,
                                             double width, double height,
                                             double margin) {
  clear_selection_state();
  if (!document_.part_definition()) {
    error_ = tr("Сначала постройте тело, затем сделайте эскиз на его грани.");
    emit changed();
    return false;
  }
  const auto active = document_.active_sketch();
  auto part = definition();
  const sketchcad::PartSketch* source = nullptr;
  for (const auto& feature : part.features)
    if (feature.id == active)
      if (const auto* sketch = std::get_if<sketchcad::PartSketch>(
              &feature.operation))
        source = sketch;
  if (!source ||
      (!source->support.is_body() && !source->support.is_fixed() &&
       !source->support.is_face())) {
    error_ = tr("Заполнение доступно в эскизе на грани тела или выбранной плоскости.");
    emit changed();
    return false;
  }
  const auto seeds = controller_.selected_entities();
  const sketchcad::DiamondFillParams params{step_x, step_y, width, height,
                                            margin};
  const auto filled = sketchcad::diamond_fill(source->sketch, seeds, params);
  if (!filled) {
    error_ = tr("Нужна замкнутая область; проверьте шаг, размеры ромба и отступ.");
    emit changed();
    return false;
  }
  const auto support = source->support;
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartSketch{std::move(*filled), support}});
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Заполнение нельзя разместить на этой опоре.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Diamond fill sketch"))
    return false;
  if (!document_.select_sketch(*id)) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  error_.clear();
  emit changed();
  return true;
}

bool PartController::add_parametric_linear_pattern(int count_x, double step_x,
                                                   int count_y, double step_y) {
  clear_selection_state();
  const auto seeds = controller_.selected_entities();
  if (seeds.empty() || count_x < 1 || count_y < 1) {
    error_ = tr("Выделите контур в эскизе и задайте массив.");
    emit changed();
    return false;
  }
  auto part = document_.part_definition().value_or(
      sketchcad::PartDefinition{});
  sketchcad::FeatureId source = 0;
  if (part.features.empty()) {
    const auto id = document_.allocate_feature_id();
    if (!id) return false;
    part.features.push_back(
        {*id, sketchcad::PartSketch{controller_.document().sketch(),
                                    sketchcad::SketchSupport::plane(
                                        sketchcad::SketchPlane::kXy)}});
    source = *id;
  } else {
    source = document_.active_sketch();
    bool found = false;
    for (const auto& feature : part.features)
      if (feature.id == source &&
          std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        found = true;
    if (!found) return false;
  }
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartSketchPattern{source, seeds, false, count_x,
                                         count_y, step_x, step_y, 0, {0, 0}}});
  if (!sketchcad::valid_part_definition(part)) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Parametric sketch array"))
    return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::add_parametric_pattern(int count, double step_degrees) {
  clear_selection_state();
  const auto seeds = controller_.selected_entities();
  if (seeds.empty() || count < 2 || !std::isfinite(step_degrees) ||
      step_degrees == 0) {
    error_ = tr("Выделите контур в эскизе и задайте количество/шаг.");
    emit changed();
    return false;
  }
  auto part = document_.part_definition().value_or(
      sketchcad::PartDefinition{});
  sketchcad::FeatureId source = 0;
  if (part.features.empty()) {
    const auto id = document_.allocate_feature_id();
    if (!id) return false;
    part.features.push_back(
        {*id, sketchcad::PartSketch{controller_.document().sketch(),
                                    sketchcad::SketchSupport::plane(
                                        sketchcad::SketchPlane::kXy)}});
    source = *id;
  } else {
    source = document_.active_sketch();
    bool found = false;
    for (const auto& feature : part.features)
      if (feature.id == source &&
          std::holds_alternative<sketchcad::PartSketch>(feature.operation))
        found = true;
    if (!found) {
      error_ = tr("Активный эскиз не найден.");
      emit changed();
      return false;
    }
  }
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartSketchPattern{source, seeds, true, count, 1, 0, 0,
                                         step_degrees, {0, 0}}});
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Параметрический массив невалиден.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Parametric sketch pattern"))
    return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_pattern_parameters(const QString& id, int count,
                                            double step_degrees) {
  clear_selection_state();
  if (!document_.part_definition() || count < 2 ||
      !std::isfinite(step_degrees) || step_degrees == 0)
    return false;
  bool valid = false;
  const auto requested = id.toULongLong(&valid);
  if (!valid) return false;
  auto part = definition();
  bool found = false;
  for (auto& feature : part.features) {
    if (feature.id != requested) continue;
    auto* pattern = std::get_if<sketchcad::PartSketchPattern>(&feature.operation);
    if (!pattern) break;
    pattern->count = count;
    pattern->step_degrees = step_degrees;
    found = true;
    break;
  }
  if (!found || !sketchcad::valid_part_definition(part)) return false;
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Edit sketch pattern")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::boolean_bodies(const QString& body_a,
                                    const QString& body_b, bool cut) {
  clear_selection_state();
  if (!document_.part_definition()) return false;
  auto part = definition();
  bool first_valid = false;
  bool second_valid = false;
  const auto a = body_a.toULongLong(&first_valid);
  const auto b = body_b.toULongLong(&second_valid);
  if (!first_valid || !second_valid || a == b) return false;
  bool has_a = false;
  bool has_b = false;
  for (const auto& feature : part.features) {
    has_a = has_a || feature.id == a;
    has_b = has_b || feature.id == b;
  }
  if (!has_a || !has_b) return false;
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartBoolean{
                a, b, cut ? sketchcad::BooleanOperation::kCut
                          : sketchcad::BooleanOperation::kUnion}});
  if (!sketchcad::valid_part_definition(part) ||
      std::holds_alternative<sketchcad::PartFailure>(
          sketchcad::rebuild_part(part))) {
    error_ = tr("Булева операция не построилась: проверьте два тела.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), cut ? "Cut bodies" : "Union bodies"))
    return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::add_text(const QString& text, double height,
                              double depth, bool raised) {
  clear_selection_state();
  if (!document_.part_definition() || !(height > 0) || !(depth > 0))
    return false;
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  for (const auto& feature : part.features)
    if (!std::holds_alternative<sketchcad::PartSketch>(feature.operation))
      tip = feature.id;
  if (!tip) return false;
  auto contours = sketchcad::make_text_sketch(text.toStdString(), height);
  if (!contours) {
    error_ = tr("Не удалось построить текст.");
    emit changed();
    return false;
  }
  const auto sketch_id = document_.allocate_feature_id();
  if (!sketch_id) return false;
  const auto cut_id = document_.allocate_feature_id();
  if (!cut_id) return false;
  part.features.push_back(
      {*sketch_id, sketchcad::PartSketch{std::move(*contours),
                                         sketchcad::SketchSupport::body(
                                             tip, sketchcad::BodyFace::kTop)}});
  if (raised)
    part.features.push_back(
        {*cut_id, sketchcad::PartEmboss{*sketch_id, tip,
                                        sketchcad::Length(depth)}});
  else
    part.features.push_back(
        {*cut_id, sketchcad::PartBoundedCut{*sketch_id, tip,
                                            sketchcad::Length(depth)}});
  if (!sketchcad::valid_part_definition(part) ||
      std::holds_alternative<sketchcad::PartFailure>(
          sketchcad::rebuild_part(part))) {
    error_ = tr("Текст не вырезается: уменьшите высоту или глубину.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Text deboss")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::import_contour(const QString& id, const QString& path) {
  clear_selection_state();
  if (!document_.part_definition()) return false;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    error_ = tr("Не удалось открыть файл.");
    emit changed();
    return false;
  }
  const std::string text = file.readAll().toStdString();
  const auto suffix = QFileInfo(path).suffix().toLower();
  sketchcad::ImportResult imported =
      suffix == QStringLiteral("svg")
          ? sketchcad::import_svg(text)
          : sketchcad::import_dxf(text);
  if (const auto* message = std::get_if<std::string>(&imported)) {
    error_ = QString::fromStdString(*message);
    emit changed();
    return false;
  }
  auto part = definition();
  const std::string requested =
      id.isEmpty() ? active_sketch().toStdString() : id.toStdString();
  bool found = false;
  for (auto& feature : part.features) {
    if (std::to_string(feature.id) != requested) continue;
    auto* sketch = std::get_if<sketchcad::PartSketch>(&feature.operation);
    if (!sketch) break;
    if (!sketchcad::append_sketch(sketch->sketch,
                                  std::get<sketchcad::Sketch>(imported))) {
      error_ = tr("Импорт не помещается в эскиз.");
      emit changed();
      return false;
    }
    found = true;
    break;
  }
  if (!found) {
    error_ = tr("Выберите эскиз для импорта.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Import contour")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::import_artwork_regions(const QString& id,
                                            const QString& path) {
  clear_selection_state();
  if (!document_.part_definition()) {
    error_ = tr("Сначала постройте тело, затем выберите эскиз на его грани.");
    emit changed();
    return false;
  }
  QString local = path;
  const QUrl url(path);
  if (url.isLocalFile()) local = url.toLocalFile();
  if (QFileInfo(local).suffix().toLower() != QStringLiteral("svg")) {
    error_ = tr("Для импорта по цветам нужен SVG-файл.");
    emit changed();
    return false;
  }
  QFile file(local);
  if (!file.open(QIODevice::ReadOnly)) {
    error_ = tr("Не удалось открыть SVG-файл.");
    emit changed();
    return false;
  }
  const auto imported =
      sketchcad::import_svg_regions(file.readAll().toStdString());
  auto* regions =
      std::get_if<std::vector<sketchcad::ImportedRegion>>(&imported);
  if (!regions || regions->empty()) {
    error_ = tr("SVG не содержит цветовых областей для импорта.");
    emit changed();
    return false;
  }
  auto part = definition();
  const std::string requested =
      id.isEmpty() ? active_sketch().toStdString() : id.toStdString();
  const sketchcad::PartSketch* source = nullptr;
  for (const auto& feature : part.features) {
    if (std::to_string(feature.id) != requested) continue;
    source = std::get_if<sketchcad::PartSketch>(&feature.operation);
    break;
  }
  if (!source) {
    error_ = tr("Выберите эскиз на грани тела или плоскости.");
    emit changed();
    return false;
  }
  const auto support = source->support;
  std::vector<sketchcad::FeatureId> added;
  auto layer_for_color = [&](const std::string& fill) -> std::string {
    const auto color = parse_svg_fill(fill);
    if (!color) return {};
    const std::string canonical = layer_color_rgba(*color);
    for (const auto& layer : part.layers) {
      const auto existing = parse_layer_color(layer.color);
      if (existing && layer_color_rgba(*existing) == canonical)
        return layer.name;
    }
    const QString base =
        QStringLiteral("SVG %1")
            .arg(color->name(QColor::HexRgb).toUpper());
    QString candidate = base;
    int suffix = 2;
    while (true) {
      const std::string name = candidate.toStdString();
      const bool used = std::any_of(
          part.layers.begin(), part.layers.end(),
          [&](const sketchcad::PartLayer& layer) { return layer.name == name; });
      if (!used) break;
      candidate = base + QStringLiteral(" %1").arg(suffix++);
    }
    sketchcad::PartLayer layer;
    layer.name = candidate.toStdString();
    layer.color = canonical;
    layer.visible = true;
    part.layers.push_back(layer);
    return layer.name;
  };
  for (auto& region : *regions) {
    if (region.sketch.entities().empty()) continue;
    const std::string layer = layer_for_color(region.color);
    const auto feature_id = document_.allocate_feature_id();
    if (!feature_id) return false;
    part.features.push_back(
        {*feature_id,
         sketchcad::PartSketch{std::move(region.sketch), support},
         layer.empty() ? std::string("main") : layer});
    added.push_back(*feature_id);
  }
  if (added.empty()) {
    error_ = tr("SVG не содержит пригодных областей.");
    emit changed();
    return false;
  }
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Импортированные области нельзя разместить на этой опоре.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Import SVG regions"))
    return false;
  if (!document_.select_sketch(added.back())) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  error_.clear();
  emit changed();
  return true;
}


bool PartController::add_image_trace_sketches(const QString& id,
                                              const QString& image_path,
                                              double width_mm,
                                              bool all_components,
                                              bool invert,
                                              bool exclude_border) {
  clear_selection_state();
  if (!document_.part_definition()) {
    error_ = tr("Сначала постройте тело, затем выберите эскиз на его грани.");
    emit changed();
    return false;
  }
  if (!std::isfinite(width_mm) || width_mm <= 0 || width_mm > 1e6) {
    error_ = tr("Ширина трассировки должна быть положительной.");
    emit changed();
    return false;
  }
  QString local = image_path;
  const QUrl url(image_path);
  if (url.isLocalFile()) local = url.toLocalFile();
  ImageRegionTraceOptions options;
  options.width_mm = width_mm;
  options.all_components = all_components;
  options.invert = invert;
  options.exclude_border = exclude_border;
  const auto regions = trace_image_regions(local, options);
  if (regions.empty()) {
    error_ = tr("Не удалось прочитать изображение или найти области.");
    emit changed();
    return false;
  }
  auto part = definition();
  const std::string requested =
      id.isEmpty() ? active_sketch().toStdString() : id.toStdString();
  const sketchcad::PartSketch* source = nullptr;
  for (const auto& feature : part.features) {
    if (std::to_string(feature.id) != requested) continue;
    source = std::get_if<sketchcad::PartSketch>(&feature.operation);
    break;
  }
  if (!source) {
    error_ = tr("Выберите эскиз на грани тела или плоскости.");
    emit changed();
    return false;
  }
  const auto support = source->support;
  std::vector<sketchcad::FeatureId> added;
  for (const auto& contours : regions) {
    auto sketch = sketch_from_trace_contours(contours);
    if (!sketch) continue;
    const auto feature_id = document_.allocate_feature_id();
    if (!feature_id) return false;
    part.features.push_back(
        {*feature_id, sketchcad::PartSketch{std::move(*sketch), support}});
    added.push_back(*feature_id);
  }
  if (added.empty()) {
    error_ = tr("Трассировка не дала пригодных контуров.");
    emit changed();
    return false;
  }
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Трассированные контуры нельзя разместить на этой опоре.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Trace image regions"))
    return false;
  if (!document_.select_sketch(added.front())) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  error_.clear();
  emit changed();
  return true;
}


bool PartController::offset_sketch(const QString& id, double distance,
                                   bool round_joins) {
  clear_selection_state();
  if (!document_.part_definition()) {
    error_ = tr("Сначала постройте тело, затем выберите эскиз на его грани.");
    emit changed();
    return false;
  }
  if (!std::isfinite(distance) || std::abs(distance) < 1e-6 ||
      std::abs(distance) > 1e6) {
    error_ = tr("Смещение должно быть ненулевым и конечным.");
    emit changed();
    return false;
  }
  auto part = definition();
  const std::string requested =
      id.isEmpty() ? active_sketch().toStdString() : id.toStdString();
  const sketchcad::PartSketch* source = nullptr;
  std::string source_layer = "main";
  for (const auto& feature : part.features) {
    if (std::to_string(feature.id) != requested) continue;
    source = std::get_if<sketchcad::PartSketch>(&feature.operation);
    source_layer = feature.layer;
    break;
  }
  if (!source) {
    error_ = tr("Выберите обычный эскиз на грани тела или плоскости.");
    emit changed();
    return false;
  }
  const auto support = source->support;
  auto result = sketchcad::offset_sketch(
      source->sketch, distance,
      round_joins ? sketchcad::OffsetJoin::kRound : sketchcad::OffsetJoin::kSharp);
  if (const auto* message = std::get_if<std::string>(&result)) {
    error_ = tr("Не удалось сместить контур: ") +
             QString::fromStdString(*message);
    emit changed();
    return false;
  }
  auto offset = std::get<sketchcad::Sketch>(std::move(result));
  const auto feature_id = document_.allocate_feature_id();
  if (!feature_id) return false;
  part.features.push_back(
      {*feature_id, sketchcad::PartSketch{std::move(offset), support},
       source_layer});
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Смещённый контур нельзя разместить на этой опоре.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Offset sketch")) return false;
  if (!document_.select_sketch(*feature_id)) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  error_.clear();
  emit changed();
  return true;
}


bool PartController::pattern_sketch(const QString& id, int count_x,
                                    double step_x, int count_y,
                                    double step_y) {
  clear_selection_state();
  bool valid = false;
  const auto feature = id.toULongLong(&valid);
  if (!valid || !document_.part_definition()) return false;
  auto part = definition();
  sketchcad::PartSketch* sketch = nullptr;
  for (auto& item : part.features) {
    if (item.id != feature) continue;
    sketch = std::get_if<sketchcad::PartSketch>(&item.operation);
    break;
  }
  if (!sketch) {
    error_ = tr("Массив применяется только к эскизу.");
    emit changed();
    return false;
  }
  if (!sketchcad::pattern_linear(
          sketch->sketch, {count_x, count_y, step_x, step_y})) {
    error_ = tr("Некорректный массив: проверьте количество и шаг.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Sketch pattern")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::add_helix(double radius, double pitch, double height,
                               double width, double thickness,
                               bool right_handed, const QString& profile) {
  clear_selection_state();
  auto part = document_.part_definition().value_or(
      sketchcad::PartDefinition{});
  sketchcad::FeatureId profile_id = 0;
  if (profile == QStringLiteral("current")) {
    if (part.features.empty() && !document_.sketch().entities().empty()) {
      const auto sketch_id = document_.allocate_feature_id();
      if (!sketch_id) return false;
      part.features.push_back(
          {*sketch_id, sketchcad::PartSketch{
                           document_.sketch(),
                           sketchcad::SketchSupport::plane(
                               sketchcad::SketchPlane::kXy)}});
      profile_id = *sketch_id;
    } else {
      const auto active = document_.active_sketch();
      if (!active) {
        error_ = tr("Нет текущего эскиза для профиля.");
        emit changed();
        return false;
      }
      for (const auto& feature : part.features)
        if (feature.id == active &&
            std::holds_alternative<sketchcad::PartSketch>(feature.operation))
          profile_id = active;
      if (!profile_id) {
        error_ = tr("Текущий эскиз не найден.");
        emit changed();
        return false;
      }
    }
  } else if (!profile.isEmpty()) {
    bool valid = false;
    const auto requested = profile.toULongLong(&valid);
    if (!valid) return false;
    bool found = false;
    for (const auto& feature : part.features) {
      if (feature.id != requested) continue;
      found = std::holds_alternative<sketchcad::PartSketch>(feature.operation);
      break;
    }
    if (!found) {
      error_ = tr("Профиль спирали должен быть эскизом.");
      emit changed();
      return false;
    }
    profile_id = requested;
  }
  const auto id = document_.allocate_feature_id();
  if (!id) return false;
  part.features.push_back(
      {*id, sketchcad::PartHelixSweep{radius, pitch, height, width,
                                      thickness, right_handed, profile_id}});
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Некорректные параметры спирали.");
    emit changed();
    return false;
  }
  if (std::holds_alternative<sketchcad::PartFailure>(
          sketchcad::rebuild_part(part))) {
    error_ = tr("Спираль не строится: проверьте радиус, шаг и профиль.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Helix sweep")) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  return true;
}

bool PartController::edit_sketch(const QString& id) {
  clear_selection_state();
  bool valid = false;
  const auto number = id.toULongLong(&valid);
  if (!valid) return false;
  controller_.prepare_file_operation();
  if (!document_.select_sketch(number)) return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  return true;
}

bool PartController::begin_ai_preview(
    const sketchcad::PartDefinition& definition, std::string label) {
  if (!sketchcad::valid_part_definition(definition)) return false;
  // Live updates reuse the same preview: only the first entry prepares the
  // file operation and records the document revision.
  if (!previewing_ || !preview_ai_) {
    controller_.prepare_file_operation();
    preview_revision_ = document_.revision();
    preview_cut_ = false;
    preview_bounded_cut_ = false;
    preview_fillet_ = false;
  preview_chamfer_ = false;
  }
  candidate_definition_ = definition;
  preview_ai_ = true;
  preview_label_ = std::move(label);
  previewing_ = true;
  error_.clear();
  candidate_ = build(*candidate_definition_);
  publish();
  emit changed();
  return candidate_.has_value();
}

bool PartController::begin_cut(const QString& id) {
  return begin_cut_impl(id, std::nullopt);
}

bool PartController::begin_cut_depth(const QString& id, const QVariant& depth) {
  const auto length = parse_length(depth);
  if (!length) {
    error_ = tr("Глубина должна быть числом или формулой.");
    emit changed();
    return false;
  }
  if (!length->is_expression()) {
    const double value = length->millimetres();
    if (!std::isfinite(value) || value <= 1e-5 || value > 1e6) {
      error_ = tr("Глубина должна быть больше 0,00001 и не больше 1000000 мм.");
      emit changed();
      return false;
    }
  }
  return begin_cut_impl(id, depth);
}

bool PartController::preview_cut_depth(const QVariant& depth) {
  if (!previewing_ || !preview_cut_ || !preview_bounded_cut_ ||
      !candidate_definition_ || document_.revision() != preview_revision_ ||
      document_.gesture_active()) return false;
  const auto length = parse_length(depth);
  if (!length) {
    error_ = tr("Глубина должна быть числом или формулой.");
    candidate_.reset();
    publish();
    emit changed();
    return false;
  }
  if (!length->is_expression()) {
    const double value = length->millimetres();
    if (!std::isfinite(value) || value <= 1e-5 || value > 1e6) {
      error_ = tr("Глубина должна быть больше 0,00001 и не больше 1000000 мм.");
      candidate_.reset();
      publish();
      emit changed();
      return false;
    }
  }
  auto& operation = candidate_definition_->features.back().operation;
  auto* cut = std::get_if<sketchcad::PartBoundedCut>(&operation);
  if (!cut) return false;
  cut->depth = *length;
  error_.clear();
  candidate_ = build(*candidate_definition_);
  if (candidate_) {
    if (const auto resolved =
            resolved_value(cut->depth, candidate_definition_->parameters))
      input_cut_depth_ = *resolved;
  }
  publish();
  emit changed();
  return candidate_.has_value();
}

bool PartController::begin_cut_impl(const QString& id,
                                    std::optional<QVariant> depth) {
  clear_selection_state();
  if (!document_.part_definition()) return false;
  bool valid = false;
  const auto source = id.toULongLong(&valid);
  if (!valid) return false;
  const auto requested_body = selected_body_;
  controller_.prepare_file_operation();
  auto part = definition();
  sketchcad::FeatureId tip = 0;
  sketchcad::FeatureId sketch_body = 0;
  bool found = false;
  for (const auto& feature : part.features) {
    if (const auto* sketch = std::get_if<sketchcad::PartSketch>(&feature.operation)) {
      if (feature.id == source &&
          (sketch->support.is_body() || sketch->support.is_fixed() ||
           sketch->support.is_face())) {
        found = true;
        if (sketch->support.is_body() || sketch->support.is_face())
          sketch_body = sketch->support.support;
      }
    } else if (const auto* pattern =
                   std::get_if<sketchcad::PartSketchPattern>(&feature.operation)) {
      if (feature.id == source) {
        for (const auto& other : part.features) {
          if (other.id != pattern->source) continue;
          if (const auto* source_sketch =
                  std::get_if<sketchcad::PartSketch>(&other.operation)) {
            if (source_sketch->support.is_body() ||
                source_sketch->support.is_fixed() ||
                source_sketch->support.is_face()) {
              found = true;
              if (source_sketch->support.is_body() ||
                  source_sketch->support.is_face())
                sketch_body = source_sketch->support.support;
            }
          }
          break;
        }
      }
    } else if (const auto* mirror =
                   std::get_if<sketchcad::PartSketchMirror>(&feature.operation)) {
      if (feature.id == source) {
        for (const auto& other : part.features) {
          if (other.id != mirror->source) continue;
          if (const auto* source_sketch =
                  std::get_if<sketchcad::PartSketch>(&other.operation)) {
            if (source_sketch->support.is_body() ||
                source_sketch->support.is_fixed() ||
                source_sketch->support.is_face()) {
              found = true;
              if (source_sketch->support.is_body() ||
                  source_sketch->support.is_face())
                sketch_body = source_sketch->support.support;
            }
          }
          break;
        }
      }
    } else tip = feature.id;
  }
  if (!found) return false;
  // A body-supported sketch cuts its own body; a fixed plane cuts the
  // explicitly selected body, or the last body when none is selected.
  const auto cut_body = sketch_body
                            ? sketch_body
                            : (requested_body ? *requested_body : tip);
  if (!cut_body) return false;
  const auto feature = document_.allocate_feature_id();
  if (!feature) return false;
  if (depth) {
    const auto length = parse_length(*depth);
    if (!length) {
      error_ = tr("Глубина должна быть числом или формулой.");
      emit changed();
      return false;
    }
    part.features.push_back(
        {*feature, sketchcad::PartBoundedCut{source, cut_body, *length}});
    if (const auto resolved = resolved_value(*length, part.parameters))
      input_cut_depth_ = *resolved;
  } else {
    part.features.push_back(
        {*feature, sketchcad::PartThroughCut{source, cut_body}});
  }
  error_.clear();
  candidate_ = build(part);
  candidate_definition_ = std::move(part);
  preview_cut_ = true;
  preview_bounded_cut_ = depth.has_value();
  preview_ai_ = false;
  previewing_ = true;
  preview_revision_ = document_.revision();
  publish();
  emit changed();
  return candidate_.has_value();
}

bool PartController::remove_feature(const QString& id) {
  clear_selection_state();
  if (!document_.part_definition()) return false;
  bool valid = false;
  const auto feature = id.toULongLong(&valid);
  if (!valid) return false;
  auto part = definition();
  if (!sketchcad::erase_feature(part, feature)) {
    error_ = tr("Построение не найдено.");
    emit changed();
    return false;
  }
  if (part.features.empty() || !sketchcad::valid_part_definition(part)) {
    error_ = tr("Нельзя удалить последнюю цепочку детали.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part), "Remove feature")) return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::move_feature(const QString& id, int direction) {
  if (previewing_ || (direction != -1 && direction != 1)) return false;
  if (!document_.part_definition()) return false;
  bool valid = false;
  const auto requested = id.toULongLong(&valid);
  if (!valid) return false;
  auto part = definition();
  auto it = std::find_if(
      part.features.begin(), part.features.end(),
      [requested](const sketchcad::PartFeature& feature) {
        return feature.id == requested;
      });
  if (it == part.features.end()) return false;
  const auto index = static_cast<std::size_t>(it - part.features.begin());
  const auto target = static_cast<std::ptrdiff_t>(index) + direction;
  if (target < 0 || target >= static_cast<std::ptrdiff_t>(part.features.size()))
    return false;
  std::swap(part.features[index], part.features[static_cast<std::size_t>(target)]);
  if (!sketchcad::valid_part_definition(part)) {
    error_ = tr("Такой порядок операций недопустим.");
    emit changed();
    return false;
  }
  clear_selection_state();
  controller_.prepare_file_operation();
  if (!document_.set_part(std::move(part),
                          direction < 0 ? "Move feature up" : "Move feature down")) {
    error_ = tr("Не удалось переставить операцию.");
    emit changed();
    return false;
  }
  revision_seen_.reset();
  notify_document();
  error_.clear();
  emit changed();
  return true;
}

std::optional<sketchcad::Length> PartController::parse_length(
    const QVariant& value) {
  if (value.metaType().id() == QMetaType::QString)
    return sketchcad::Length::from_text(value.toString().toStdString());
  bool ok = false;
  const double number = value.toDouble(&ok);
  if (!ok || !std::isfinite(number)) return std::nullopt;
  return sketchcad::Length(number);
}

QString PartController::length_text(
    const sketchcad::Length& value,
    const sketchcad::ParameterValues& parameters) {
  const auto resolved = value.resolve(parameters);
  if (const auto* number = std::get_if<double>(&resolved))
    return QString::number(*number);
  if (value.is_expression()) return QString::fromStdString(value.expression());
  return QString::number(value.millimetres());
}

QVariantList PartController::parameters() const {
  QVariantList rows;
  const auto part = definition();
  for (const auto& parameter : part.parameters) {
    rows.push_back(QVariantMap{
        {"name", QString::fromStdString(parameter.name)},
        {"expression", QString::fromStdString(parameter.expression)}});
  }
  return rows;
}

bool PartController::import_script_body(const QString& script, int solid) {
  const std::string text = script.toStdString();
  if (text.empty() || text.size() > sketchcad::kScriptMaxBytes) {
    error_ = tr("Скрипт пуст или больше 256 КиБ.");
    emit changed();
    return false;
  }
  if (solid < 0) {
    error_ = tr("Не выбрано тело скрипта.");
    emit changed();
    return false;
  }
  const auto parsed = sketchcad::parse_script(text);
  if (const auto* failure = std::get_if<sketchcad::ScriptFailure>(&parsed)) {
    error_ = tr("Скрипт: %1").arg(
        QString::fromStdString(failure->message));
    emit changed();
    return false;
  }
  clear_selection_state();
  controller_.prepare_file_operation();
  const auto id = document_.allocate_feature_id();
  if (!id) {
    error_ = tr("Не удалось выделить идентификатор построения.");
    emit changed();
    return false;
  }
  sketchcad::PartDefinition candidate;
  candidate.features.push_back(
      {*id, sketchcad::PartScriptBody{text, solid}});
  if (!build(candidate)) return false;
  if (!document_.set_part(std::move(candidate), "Import script body"))
    return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  return true;
}

bool PartController::import_script_all(const QString& script, int solids) {
  const std::string text = script.toStdString();
  if (text.empty() || text.size() > sketchcad::kScriptMaxBytes) {
    error_ = tr("Скрипт пуст или больше 256 КиБ.");
    emit changed();
    return false;
  }
  if (solids <= 0 || solids > 64) {
    error_ = tr("В скрипте нет тел для импорта.");
    emit changed();
    return false;
  }
  const auto parsed = sketchcad::parse_script(text);
  if (const auto* failure = std::get_if<sketchcad::ScriptFailure>(&parsed)) {
    error_ = tr("Скрипт: %1").arg(
        QString::fromStdString(failure->message));
    emit changed();
    return false;
  }
  clear_selection_state();
  controller_.prepare_file_operation();
  sketchcad::PartDefinition candidate;
  for (int index = 0; index < solids; ++index) {
    const auto id = document_.allocate_feature_id();
    if (!id) {
      error_ = tr("Не удалось выделить идентификатор построения.");
      emit changed();
      return false;
    }
    candidate.features.push_back(
        {*id, sketchcad::PartScriptBody{text, index}});
  }
  if (!build(candidate)) return false;
  if (!document_.set_part(std::move(candidate), "Import script layout"))
    return false;
  revision_seen_.reset();
  notify_document();
  controller_.fit();
  return true;
}

bool PartController::export_stl(const QString& path) {
  return export_shape(path, ExportFormat::kStl);
}

bool PartController::export_step(const QString& path) {
  return export_shape(path, ExportFormat::kStep);
}

bool PartController::export_3mf(const QString& path) {
  return export_shape(path, ExportFormat::kThreeMf);
}

bool PartController::export_stl_set(const QString& path) {
  if (bodies_.size() < 2 || path.isEmpty()) return false;
  QString local = path;
  const QUrl url(path);
  if (url.isLocalFile()) local = url.toLocalFile();
  QFileInfo info(local);
  const QString stem = info.path() + QStringLiteral("/") + info.completeBaseName();
  for (std::size_t index = 0; index < bodies_.size(); ++index) {
    const QString part = QStringLiteral("%1-%2.stl").arg(stem).arg(index + 1);
    if (!sketchcad::write_stl(bodies_[index].shape, part.toStdString())) {
      error_ = tr("Не удалось записать %1").arg(part);
      emit changed();
      return false;
    }
  }
  error_.clear();
  emit changed();
  return true;
}

bool PartController::export_shape(const QString& path, ExportFormat format) {
  if (!committed_ || committed_->shape.IsNull()) {
    error_ = tr("Сначала постройте тело детали.");
    emit changed();
    return false;
  }
  QString local = path;
  const QUrl url(path);
  if (url.isLocalFile()) local = url.toLocalFile();
  if (local.isEmpty()) {
    error_ = tr("Не указан путь для экспорта.");
    emit changed();
    return false;
  }
  bool ok = false;
  const char* name = "STL";
  switch (format) {
    case ExportFormat::kStl:
      ok = sketchcad::write_stl(committed_->shape, local.toStdString());
      break;
    case ExportFormat::kStep:
      ok = sketchcad::write_step(committed_->shape, local.toStdString());
      name = "STEP";
      break;
    case ExportFormat::kThreeMf: {
      const auto part = definition();
      const bool has_layers = !part.layers.empty();
      const bool multiple = bodies_.size() > 1;
      if (multiple || has_layers) {
        static const char* palette[] = {
            "#3B82F6FF", "#F5E6C8FF", "#22C55EFF",
            "#F97316FF", "#A855F7FF", "#EF4444FF"};
        std::map<sketchcad::FeatureId, std::string> titles;
        for (const auto& row : features()) {
          const auto map = row.toMap();
          bool parsed_id = false;
          const auto id =
              map.value("id").toString().toULongLong(&parsed_id);
          if (parsed_id)
            titles.emplace(id, map.value("title").toString().toStdString());
        }
        std::vector<TopoDS_Shape> shapes;
        std::vector<sketchcad::ThreeMfStyle> styles;
        shapes.reserve(bodies_.size());
        styles.reserve(bodies_.size());
        for (std::size_t index = 0; index < bodies_.size(); ++index) {
          const std::size_t number = index + 1;
          sketchcad::ThreeMfStyle style;
          style.name = "Body " + std::to_string(number);
          style.material = "Body " + std::to_string(number);
          sketchcad::FeatureId body_id = 0;
          if (index < body_feature_ids_.size()) body_id = body_feature_ids_[index];
          if (const auto title = titles.find(body_id); title != titles.end())
            style.name = title->second;
          const std::string* layer_name = nullptr;
          for (const auto& feature : part.features)
            if (feature.id == body_id) {
              layer_name = &feature.layer;
              break;
            }
          const sketchcad::PartLayer* layer = nullptr;
          if (layer_name)
            for (const auto& candidate : part.layers)
              if (candidate.name == *layer_name) {
                layer = &candidate;
                break;
              }
          if (layer) {
            style.material = layer->name;
            if (parse_layer_color(layer->color))
              style.color = layer->color;
            else
              style.color = palette[index % (sizeof(palette) / sizeof(palette[0]))];
          } else if (multiple || has_layers) {
            style.color = palette[index % (sizeof(palette) / sizeof(palette[0]))];
          }
          shapes.push_back(bodies_[index].shape);
          styles.push_back(std::move(style));
        }
        ok = sketchcad::write_3mf_styles(shapes, styles, local.toStdString());
      } else {
        ok = sketchcad::write_3mf(committed_->shape, local.toStdString());
      }
      name = "3MF";
      break;
    }
  }
  if (!ok) {
    error_ = tr("Не удалось записать %1: %2").arg(name, local);
    emit changed();
    return false;
  }
  error_.clear();
  emit changed();
  return true;
}

bool PartController::set_parameter(const QString& name,
                                   const QString& expression) {
  clear_selection_state();
  const std::string key = name.trimmed().toStdString();
  if (key.empty()) {
    error_ = tr("У параметра должно быть имя.");
    emit changed();
    return false;
  }
  controller_.prepare_file_operation();
  auto part = definition();
  if (!document_.part_definition() && !document_.extrusion_height())
    part.features.resize(1);
  const auto found =
      std::find_if(part.parameters.begin(), part.parameters.end(),
                   [&](const sketchcad::PartParameter& parameter) {
                     return parameter.name == key;
                   });
  if (found == part.parameters.end()) {
    part.parameters.push_back({key, expression.toStdString()});
  } else {
    found->expression = expression.toStdString();
  }
  const auto resolved = sketchcad::resolve_part_dimensions(part);
  if (const auto* failure =
          std::get_if<sketchcad::DimensionParameterFailure>(&resolved)) {
    error_ = dimension_failure_message(*failure);
    emit changed();
    return false;
  }
  if (!document_.set_part(
          std::get<sketchcad::PartDefinition>(std::move(resolved)),
          "Parameter " + key))
    return false;
  clear_selection_state();
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::remove_parameter(const QString& name) {
  if (!document_.part_definition()) return false;
  clear_selection_state();
  auto part = definition();
  const std::string key = name.toStdString();
  const auto found =
      std::find_if(part.parameters.begin(), part.parameters.end(),
                   [&](const sketchcad::PartParameter& parameter) {
                     return parameter.name == key;
                   });
  if (found == part.parameters.end()) return false;
  controller_.prepare_file_operation();
  part.parameters.erase(found);
  if (!document_.set_part(std::move(part), "Remove parameter " + key))
    return false;
  revision_seen_.reset();
  notify_document();
  return true;
}

QVariantList PartController::features() const {
  QVariantList rows;
  if (!has_extrusion() && !document_.part_definition()) {
    rows.push_back(QVariantMap{{"id", "1"}, {"kind", "sketch"},
                              {"title", tr("Эскиз 1 · XY")}, {"supported", false},
                              {"consumed", false}});
    return rows;
  }
  const auto part = definition();
  const auto evaluated = sketchcad::evaluate_parameters(part.parameters);
  const sketchcad::ParameterValues no_parameters;
  const auto& parameter_values =
      std::holds_alternative<sketchcad::ParameterValues>(evaluated)
          ? std::get<sketchcad::ParameterValues>(evaluated)
          : no_parameters;
  int sketch_number = 0, cut_number = 0;
  for (const auto& f : part.features) {
    QString kind, title;
    bool supported = false, consumed = false;
    if (const auto* s = std::get_if<sketchcad::PartSketch>(&f.operation)) {
      kind = "sketch";
      supported = s->support.is_body() || s->support.is_face();
      QString plane_label = QStringLiteral("XY");
      if (s->support.is_fixed()) {
        plane_label = tr("произвольная плоскость");
      } else if (s->support.is_face()) {
        plane_label = tr("выбранная грань");
      } else if (s->support.is_plane()) {
        if (s->support.datum == sketchcad::SketchPlane::kXz) plane_label = QStringLiteral("XZ");
        if (s->support.datum == sketchcad::SketchPlane::kYz) plane_label = QStringLiteral("YZ");
      } else {
        switch (s->support.face) {
          case sketchcad::BodyFace::kTop: plane_label = tr("верхняя грань"); break;
          case sketchcad::BodyFace::kBottom: plane_label = tr("нижняя грань"); break;
          case sketchcad::BodyFace::kFront: plane_label = tr("передняя грань"); break;
          case sketchcad::BodyFace::kBack: plane_label = tr("задняя грань"); break;
          case sketchcad::BodyFace::kRight: plane_label = tr("правая грань"); break;
          case sketchcad::BodyFace::kLeft: plane_label = tr("левая грань"); break;
          default: plane_label = tr("неизвестная грань"); break;
        }
      }
      title = tr("Эскиз %1 · %2").arg(++sketch_number).arg(plane_label);
      for (const auto& other : part.features) {
        if (const auto* e = std::get_if<sketchcad::PartExtrusion>(&other.operation))
          consumed = consumed || e->sketch == f.id;
        if (const auto* c = std::get_if<sketchcad::PartThroughCut>(&other.operation))
          consumed = consumed || c->sketch == f.id;
        if (const auto* c = std::get_if<sketchcad::PartBoundedCut>(&other.operation))
          consumed = consumed || c->sketch == f.id;
      }
    } else if (const auto* text =
                   std::get_if<sketchcad::PartSketchText>(&f.operation)) {
      kind = "text";
      title = tr("Текст · %1 мм").arg(text->height);
    } else if (const auto* mirror =
                   std::get_if<sketchcad::PartSketchMirror>(&f.operation)) {
      kind = "mirror";
      title = mirror->mirror_x ? tr("Зеркало по X") : tr("Зеркало по Y");
    } else if (const auto* pattern =
                   std::get_if<sketchcad::PartSketchPattern>(&f.operation)) {
      kind = "pattern";
      title = pattern->circular
                  ? tr("Круговой массив · %1 шт.").arg(pattern->count)
                  : tr("Массив · %1×%2").arg(pattern->count).arg(pattern->count_y);
      supported = true;
    } else if (const auto* e = std::get_if<sketchcad::PartExtrusion>(&f.operation)) {
      kind = "extrusion";
      title = tr("Выдавливание · %1 мм")
                  .arg(length_text(e->height, parameter_values));
    } else if (const auto* script = std::get_if<sketchcad::PartScriptBody>(&f.operation)) {
      kind = "script";
      title = tr("Тело из скрипта · №%1").arg(script->solid + 1);
    } else if (const auto* fillet = std::get_if<sketchcad::PartFilletAllEdges>(&f.operation)) {
      kind = "fillet";
      title = tr("Скругление · R%1 мм").arg(fillet->radius);
    } else if (const auto* fillet = std::get_if<sketchcad::PartFilletEdges>(&f.operation)) {
      kind = "fillet";
      title = tr("Скругление · R%1 мм · рёбер: %2")
                  .arg(fillet->radius)
                  .arg(fillet->edges.size());
    } else if (const auto* chamfer = std::get_if<sketchcad::PartChamferAllEdges>(&f.operation)) {
      kind = "chamfer";
      title = tr("Фаска · %1 мм").arg(chamfer->distance);
    } else if (const auto* chamfer = std::get_if<sketchcad::PartChamferEdges>(&f.operation)) {
      kind = "chamfer";
      title = tr("Фаска · %1 мм · рёбер: %2")
                  .arg(chamfer->distance)
                  .arg(chamfer->edges.size());
    } else if (const auto* shell = std::get_if<sketchcad::PartShell>(&f.operation)) {
      kind = "shell";
      QString face = tr("верх");
      if (shell->opening == sketchcad::BodyFace::kBottom) face = tr("низ");
      else if (shell->opening == sketchcad::BodyFace::kFront) face = tr("перед");
      else if (shell->opening == sketchcad::BodyFace::kBack) face = tr("зад");
      else if (shell->opening == sketchcad::BodyFace::kRight) face = tr("право");
      else if (shell->opening == sketchcad::BodyFace::kLeft) face = tr("лево");
      title = tr("Оболочка · %1 мм · %2").arg(shell->thickness).arg(face);
    } else if (const auto* mirror =
                   std::get_if<sketchcad::PartBodyMirror>(&f.operation)) {
      kind = "body_mirror";
      QString axis = QStringLiteral("X");
      if (mirror->axis == sketchcad::PrimitiveAxis::kY) axis = QStringLiteral("Y");
      else if (mirror->axis == sketchcad::PrimitiveAxis::kZ) axis = QStringLiteral("Z");
      title = tr("Зеркало тела · %1").arg(axis);
    } else if (const auto* pattern =
                   std::get_if<sketchcad::PartBodyPattern>(&f.operation)) {
      kind = "body_pattern";
      title = tr("Массив тела · %1×%2")
                  .arg(pattern->count_x)
                  .arg(pattern->count_y);
    } else if (const auto* cut = std::get_if<sketchcad::PartBoundedCut>(&f.operation)) {
      kind = "cut";
      title = tr("Вырез %1 · %2 мм")
                  .arg(++cut_number)
                  .arg(length_text(cut->depth, parameter_values));
    } else if (const auto* box =
                   std::get_if<sketchcad::PartBoxPrimitive>(&f.operation)) {
      kind = "primitive";
      title = box->cut ? tr("Вырез · параллелепипед")
                       : tr("Параллелепипед");
    } else if (const auto* ellipsoid =
                   std::get_if<sketchcad::PartEllipsoidPrimitive>(
                       &f.operation)) {
      kind = "primitive";
      title = ellipsoid->cut ? tr("Вырез · эллипсоид") : tr("Эллипсоид");
    } else if (const auto* cylinder =
                   std::get_if<sketchcad::PartCylinderPrimitive>(
                       &f.operation)) {
      kind = "primitive";
      title = cylinder->cut ? tr("Вырез · цилиндр") : tr("Цилиндр");
    } else if (const auto* torus =
                   std::get_if<sketchcad::PartTorusPrimitive>(&f.operation)) {
      kind = "primitive";
      title = torus->cut ? tr("Вырез · тор") : tr("Тор");
    } else if (const auto* wool =
                   std::get_if<sketchcad::PartWoolPrimitive>(&f.operation)) {
      kind = "primitive";
      title = tr("Шерсть · %1 бугров").arg(wool->rings * wool->segments);
    } else {
      kind = "cut";
      title = tr("Вырез %1 · насквозь").arg(++cut_number);
    }
    QVariantMap row{{"id", QString::number(f.id)}, {"kind", kind},
                    {"title", title}, {"supported", supported},
                    {"consumed", consumed},
                    {"layer", QString::fromStdString(f.layer)}};
    if (const auto* pattern =
            std::get_if<sketchcad::PartSketchPattern>(&f.operation)) {
      row.insert("count", pattern->count);
      row.insert("step", pattern->step_degrees);
    }
    if (const auto* mirror =
            std::get_if<sketchcad::PartSketchMirror>(&f.operation))
      row.insert("mirrorX", mirror->mirror_x);
    if (const auto* text =
            std::get_if<sketchcad::PartSketchText>(&f.operation)) {
      row.insert("height", text->height);
      row.insert("text", QString::fromStdString(text->text));
    }
    if (const auto* fillet =
            std::get_if<sketchcad::PartFilletAllEdges>(&f.operation))
      row.insert("radius", fillet->radius);
    else if (const auto* fillet =
                 std::get_if<sketchcad::PartFilletEdges>(&f.operation))
      row.insert("radius", fillet->radius);
    if (const auto* chamfer =
            std::get_if<sketchcad::PartChamferAllEdges>(&f.operation))
      row.insert("distance", chamfer->distance);
    else if (const auto* chamfer =
                 std::get_if<sketchcad::PartChamferEdges>(&f.operation))
      row.insert("distance", chamfer->distance);
    if (const auto* shell =
            std::get_if<sketchcad::PartShell>(&f.operation)) {
      row.insert("thickness", shell->thickness);
      row.insert("opening", static_cast<int>(shell->opening));
    }
    rows.push_back(row);
  }
  return rows;
}
