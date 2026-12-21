#include "part_controller.h"

#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QUrl>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

#include "sketchcad/assembly_geometry.h"
#include "sketchcad/assembly_interference.h"
#include "sketchcad/assembly_solver.h"
#include "sketchcad/project_io.h"
#include "sketch_controller.h"

namespace {
struct AssemblyKey {
  bool mesh = false;
  std::uint64_t id = 0;
  bool model = false;
  bool operator==(const AssemblyKey&) const = default;
};

sketchcad::AssemblyComponentRef component_ref(const AssemblyKey& key) {
  sketchcad::AssemblyComponentRef ref;
  ref.mesh = key.mesh;
  ref.model = key.model;
  ref.id = key.id;
  return ref;
}

bool same_component(const sketchcad::AssemblyComponentRef& ref,
                    const AssemblyKey& key) {
  return ref.mesh == key.mesh && ref.model == key.model &&
         ref.id == key.id;
}

std::optional<AssemblyKey> parse_assembly_key(const QString& text) {
  const int colon = text.indexOf(':');
  if (colon <= 0) return std::nullopt;
  bool ok = false;
  const std::uint64_t id = text.mid(colon + 1).toULongLong(&ok);
  if (!ok || id == 0) return std::nullopt;
  AssemblyKey key;
  key.id = id;
  if (text.startsWith(QStringLiteral("body:"))) return key;
  if (text.startsWith(QStringLiteral("mesh:"))) {
    key.mesh = true;
    return key;
  }
  if (text.startsWith(QStringLiteral("model:"))) {
    key.model = true;
    return key;
  }
  return std::nullopt;
}

bool finite_triplet(const std::array<double, 3>& values) {
  return std::isfinite(values[0]) && std::isfinite(values[1]) &&
         std::isfinite(values[2]);
}

bool identity_triplet(const std::array<double, 3>& values) {
  return values[0] == 0 && values[1] == 0 && values[2] == 0;
}

bool same_triplet(const std::array<double, 3>& a,
                  const std::array<double, 3>& b) {
  return std::abs(a[0] - b[0]) <= 1e-9 && std::abs(a[1] - b[1]) <= 1e-9 &&
         std::abs(a[2] - b[2]) <= 1e-9;
}

std::optional<QColor> parse_assembly_color(const std::string& text) {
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

std::optional<QColor> primary_layer_color(
    const std::vector<sketchcad::PartLayer>& layers) {
  std::optional<QColor> fallback;
  for (const auto& layer : layers) {
    if (!layer.visible) continue;
    const auto color = parse_assembly_color(layer.color);
    if (!color) continue;
    if (layer.name == "main") return color;
    if (!fallback) fallback = color;
  }
  return fallback;
}

QString qml_assembly_color(const std::optional<QColor>& color) {
  return color && color->isValid() ? color->name(QColor::HexArgb) : QString();
}

std::optional<sketchcad::AssemblyConstraintKind> constraint_kind_from_text(
    const QString& text) {
  const QString value = text.toLower();
  if (value == QStringLiteral("fixed")) {
    return sketchcad::AssemblyConstraintKind::kFixed;
  }
  if (value == QStringLiteral("coincident")) {
    return sketchcad::AssemblyConstraintKind::kCoincident;
  }
  if (value == QStringLiteral("coaxial")) {
    return sketchcad::AssemblyConstraintKind::kCoaxial;
  }
  if (value == QStringLiteral("parallel")) {
    return sketchcad::AssemblyConstraintKind::kParallel;
  }
  if (value == QStringLiteral("perpendicular")) {
    return sketchcad::AssemblyConstraintKind::kPerpendicular;
  }
  if (value == QStringLiteral("distance")) {
    return sketchcad::AssemblyConstraintKind::kDistance;
  }
  if (value == QStringLiteral("angle")) {
    return sketchcad::AssemblyConstraintKind::kAngle;
  }
  return std::nullopt;
}

QString constraint_kind_text(sketchcad::AssemblyConstraintKind kind) {
  switch (kind) {
    case sketchcad::AssemblyConstraintKind::kFixed: return QStringLiteral("fixed");
    case sketchcad::AssemblyConstraintKind::kCoincident:
      return QStringLiteral("coincident");
    case sketchcad::AssemblyConstraintKind::kCoaxial:
      return QStringLiteral("coaxial");
    case sketchcad::AssemblyConstraintKind::kParallel:
      return QStringLiteral("parallel");
    case sketchcad::AssemblyConstraintKind::kPerpendicular:
      return QStringLiteral("perpendicular");
    case sketchcad::AssemblyConstraintKind::kDistance:
      return QStringLiteral("distance");
    case sketchcad::AssemblyConstraintKind::kAngle: return QStringLiteral("angle");
  }
  return {};
}

std::optional<sketchcad::PrimitiveAxis> constraint_axis_from_text(
    const QString& text) {
  const QString value = text.toLower();
  if (value == QStringLiteral("x")) return sketchcad::PrimitiveAxis::kX;
  if (value == QStringLiteral("y")) return sketchcad::PrimitiveAxis::kY;
  if (value == QStringLiteral("z")) return sketchcad::PrimitiveAxis::kZ;
  return std::nullopt;
}

QString constraint_axis_text(sketchcad::PrimitiveAxis axis) {
  switch (axis) {
    case sketchcad::PrimitiveAxis::kX: return QStringLiteral("x");
    case sketchcad::PrimitiveAxis::kY: return QStringLiteral("y");
    case sketchcad::PrimitiveAxis::kZ: return QStringLiteral("z");
  }
  return QStringLiteral("z");
}

QString constraint_axis_label(sketchcad::PrimitiveAxis axis) {
  return constraint_axis_text(axis).toUpper();
}

bool constraint_uses_axes(sketchcad::AssemblyConstraintKind kind) {
  return kind == sketchcad::AssemblyConstraintKind::kCoaxial ||
         kind == sketchcad::AssemblyConstraintKind::kParallel ||
         kind == sketchcad::AssemblyConstraintKind::kPerpendicular ||
         kind == sketchcad::AssemblyConstraintKind::kAngle;
}

std::optional<gp_Trsf> inverse_assembly_transform(
    const std::array<double, 6>& bounds,
    const std::array<double, 3>& translation,
    const std::array<double, 3>& rotation) {
  for (const double value : bounds)
    if (!std::isfinite(value)) return std::nullopt;
  for (const double value : translation)
    if (!std::isfinite(value)) return std::nullopt;
  for (const double value : rotation)
    if (!std::isfinite(value)) return std::nullopt;
  const gp_Pnt center((bounds[0] + bounds[3]) / 2.0,
                      (bounds[1] + bounds[4]) / 2.0,
                      (bounds[2] + bounds[5]) / 2.0);
  constexpr double kRadians = std::numbers::pi_v<double> / 180.0;
  gp_Trsf rotate_x;
  gp_Trsf rotate_y;
  gp_Trsf rotate_z;
  rotate_x.SetRotation(gp_Ax1(center, gp_Dir(1, 0, 0)), rotation[0] * kRadians);
  rotate_y.SetRotation(gp_Ax1(center, gp_Dir(0, 1, 0)), rotation[1] * kRadians);
  rotate_z.SetRotation(gp_Ax1(center, gp_Dir(0, 0, 1)), rotation[2] * kRadians);
  const gp_Trsf rotation_transform = rotate_z * rotate_y * rotate_x;
  gp_Trsf translation_transform;
  translation_transform.SetTranslation(
      gp_Vec(translation[0], translation[1], translation[2]));
  return (translation_transform * rotation_transform).Inverted();
}

std::optional<sketchcad::AssemblyReference> parse_assembly_reference(
    const QVariantList& values) {
  if (values.size() != 7) return std::nullopt;
  const QString kind = values.at(0).toString().toLower();
  sketchcad::AssemblyReference reference;
  if (kind == QStringLiteral("point")) {
    reference.kind = sketchcad::AssemblyReferenceKind::kPoint;
  } else if (kind == QStringLiteral("axis")) {
    reference.kind = sketchcad::AssemblyReferenceKind::kAxis;
  } else if (kind == QStringLiteral("plane")) {
    reference.kind = sketchcad::AssemblyReferenceKind::kPlane;
  } else {
    return std::nullopt;
  }
  for (int index = 0; index < 3; ++index) {
    bool ok = false;
    reference.point[index] = values.at(1 + index).toDouble(&ok);
    if (!ok || !std::isfinite(reference.point[index])) return std::nullopt;
    reference.direction[index] = values.at(4 + index).toDouble(&ok);
    if (!ok || !std::isfinite(reference.direction[index]))
      return std::nullopt;
  }
  if (reference.kind != sketchcad::AssemblyReferenceKind::kPoint) {
    const double length =
        std::sqrt(reference.direction[0] * reference.direction[0] +
                  reference.direction[1] * reference.direction[1] +
                  reference.direction[2] * reference.direction[2]);
    if (!(length > 1e-9)) return std::nullopt;
  }
  return reference;
}

QString component_key_text(const sketchcad::AssemblyComponentRef& component) {
  return QStringLiteral("%1:%2")
      .arg(component.model ? QStringLiteral("model")
                           : component.mesh ? QStringLiteral("mesh")
                                            : QStringLiteral("body"))
      .arg(component.id);
}

std::array<double, 3> bounds_center(const std::array<double, 6>& bounds) {
  return {(bounds[0] + bounds[3]) / 2.0, (bounds[1] + bounds[4]) / 2.0,
          (bounds[2] + bounds[5]) / 2.0};
}

void apply_assembly_frames(
    sketchcad::PartDefinition& part,
    const std::vector<sketchcad::AssemblyFrame>& frames) {
  for (const auto& frame : frames) {
    const bool identity =
        identity_triplet(frame.translation) && identity_triplet(frame.rotation);
    if (frame.component.model) {
      for (auto& model : part.assembly.models) {
        if (model.id != frame.component.id) continue;
        model.translation = frame.translation;
        model.rotation = frame.rotation;
        break;
      }
      continue;
    }
    if (!frame.component.mesh) {
      auto& placements = part.assembly.bodies;
      auto it = std::find_if(
          placements.begin(), placements.end(),
          [&](const sketchcad::AssemblyPlacement& placement) {
            return placement.body == frame.component.id;
          });
      if (it == placements.end()) {
        if (identity) continue;
        sketchcad::AssemblyPlacement placement;
        placement.body = frame.component.id;
        placement.translation = frame.translation;
        placement.rotation = frame.rotation;
        placements.push_back(placement);
        continue;
      }
      it->translation = frame.translation;
      it->rotation = frame.rotation;
      if (it->visible && identity) placements.erase(it);
      continue;
    }
    for (auto& mesh : part.assembly.meshes) {
      if (mesh.id != frame.component.id) continue;
      mesh.translation = frame.translation;
      mesh.rotation = frame.rotation;
      break;
    }
  }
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

// Builds an assembly with external models on a worker thread. The temporary
// controllers live entirely on that thread; only the final shape/cache snapshot
// crosses back to the GUI thread.
AssemblyGeometrySnapshot load_assembly_snapshot(
    sketchcad::Sketch base_sketch, std::uint64_t revision, bool saved,
    std::optional<double> extrusion_height,
    std::optional<sketchcad::PartDefinition> part,
    sketchcad::FeatureId next_feature_id, const QString& directory) {
  SketchController sketch;
  // Construct the temporary PartController before replacing the document:
  // SketchController's 2D-only constructor installs a rejecting part validator
  // that PartController replaces with the OCCT one.
  PartController worker(sketch);
  worker.set_assembly_async_enabled(false);
  // PartController::refresh() returns early when its revision watermark is
  // equal to the document revision. The temporary document is never saved,
  // so use revision 1 for the common revision-0 project; the result carries
  // no history back to the GUI document.
  const auto worker_revision = revision == 0 ? std::uint64_t{1} : revision;
  if (!sketch.document().replace(std::move(base_sketch), worker_revision, saved,
                                 extrusion_height, std::move(part),
                                 next_feature_id)) {
    AssemblyGeometrySnapshot snapshot;
    snapshot.message = QObject::tr("Не удалось подготовить документ сборки.");
    return snapshot;
  }
  worker.set_project_directory(directory);
  if (!worker.enter_assembly_mode()) {
    AssemblyGeometrySnapshot snapshot;
    snapshot.message = QObject::tr("Не удалось открыть сборку.");
    return snapshot;
  }
  return worker.take_assembly_snapshot();
}
}  // namespace

bool PartController::assembly_available() const {
  return document_.part_definition().has_value();
}

QVariantList PartController::assembly_components() const {
  QVariantList rows;
  const auto part = document_.part_definition();
  if (!part) return rows;
  const QVariantList feature_rows = features();
  for (std::size_t index = 0;
       index < bodies_.size() && index < body_feature_ids_.size(); ++index) {
    const sketchcad::FeatureId id = body_feature_ids_[index];
    QString title = tr("Тело %1").arg(index + 1);
    for (const auto& feature : feature_rows) {
      const auto map = feature.toMap();
      if (map.value(QStringLiteral("id")).toString() == QString::number(id)) {
        title = map.value(QStringLiteral("title")).toString();
        break;
      }
    }
    std::array<double, 3> translation{0, 0, 0};
    std::array<double, 3> rotation{0, 0, 0};
    bool visible = true;
    for (const auto& placement : part->assembly.bodies) {
      if (placement.body != id) continue;
      translation = placement.translation;
      rotation = placement.rotation;
      visible = placement.visible;
      break;
    }
    QString color_text;
    for (const auto& feature : part->features)
      if (feature.id == id) {
        for (const auto& layer : part->layers)
          if (layer.name == feature.layer) {
            color_text =
                qml_assembly_color(parse_assembly_color(layer.color));
            break;
          }
        break;
      }
    rows.push_back(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("body:%1").arg(id)},
        {QStringLiteral("source"), QStringLiteral("body")},
        {QStringLiteral("name"), title},
        {QStringLiteral("color"), color_text},
        {QStringLiteral("translation"),
         QVariantList{translation[0], translation[1], translation[2]}},
        {QStringLiteral("rotation"),
         QVariantList{rotation[0], rotation[1], rotation[2]}},
        {QStringLiteral("visible"), visible},
        {QStringLiteral("present"), true},
        {QStringLiteral("message"), QString()}});
  }
  for (const auto& mesh : part->assembly.meshes) {
    bool present = false;
    QString message;
    const auto cached = assembly_stl_cache_.find(mesh.path);
    if (cached == assembly_stl_cache_.end()) {
      message = tr("STL не загружен");
    } else if (!cached->second.error.empty()) {
      message = QString::fromStdString(cached->second.error);
    } else if (mesh.shell >= cached->second.shells.size()) {
      message = tr("В STL нет шелла %1").arg(mesh.shell + 1);
    } else {
      present = true;
    }
    rows.push_back(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("mesh:%1").arg(mesh.id)},
        {QStringLiteral("source"), QStringLiteral("mesh")},
        {QStringLiteral("name"), QString::fromStdString(mesh.name)},
        {QStringLiteral("color"), QString()},
        {QStringLiteral("translation"),
         QVariantList{mesh.translation[0], mesh.translation[1],
                      mesh.translation[2]}},
        {QStringLiteral("rotation"),
         QVariantList{mesh.rotation[0], mesh.rotation[1], mesh.rotation[2]}},
        {QStringLiteral("visible"), mesh.visible},
        {QStringLiteral("present"), present},
        {QStringLiteral("message"), message}});
  }
  for (const auto& model : part->assembly.models) {
    bool present = false;
    QString message;
    const QString resolved = resolve_assembly_model_path(model.path);
    const auto cached = assembly_model_cache_.find(resolved.toStdString());
    if (cached == assembly_model_cache_.end())
      message = tr("Модель не загружена");
    else if (!cached->second.error.isEmpty())
      message = cached->second.error;
    else
      present = true;
    QString color_text;
    if (cached != assembly_model_cache_.end() && cached->second.color)
      color_text = qml_assembly_color(cached->second.color);
    rows.push_back(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("model:%1").arg(model.id)},
        {QStringLiteral("source"), QStringLiteral("model")},
        {QStringLiteral("name"), QString::fromStdString(model.name)},
        {QStringLiteral("color"), color_text},
        {QStringLiteral("translation"),
         QVariantList{model.translation[0], model.translation[1],
                      model.translation[2]}},
        {QStringLiteral("rotation"),
         QVariantList{model.rotation[0], model.rotation[1], model.rotation[2]}},
        {QStringLiteral("visible"), model.visible},
        {QStringLiteral("present"), present},
        {QStringLiteral("message"), message}});
  }
  return rows;
}

bool PartController::assembly_only() const {
  const auto part = document_.part_definition();
  return part && part->features.empty() && !part->assembly.models.empty();
}

void PartController::set_project_directory(const QString& directory) {
  const QString normalized =
      directory.isEmpty() ? QString() : QDir(directory).absolutePath();
  if (normalized == project_directory_) return;
  project_directory_ = normalized;
  assembly_model_cache_.clear();
  if (assembly_mode_ && document_.part_definition()) {
    revision_seen_.reset();
    const auto part = *document_.part_definition();
    if (assembly_async_enabled_ && part.features.empty() &&
        !part.assembly.models.empty())
      start_assembly_load();
    else
      refresh();
  }
}

QString PartController::resolve_assembly_model_path(
    const std::string& path) const {
  const QString stored = QString::fromStdString(path);
  if (stored.isEmpty()) return {};
  const QFileInfo info(stored);
  if (info.isAbsolute() || project_directory_.isEmpty())
    return info.absoluteFilePath();
  return QDir(project_directory_).absoluteFilePath(stored);
}

const AssemblyModelCacheEntry* PartController::load_assembly_model(
    const QString& resolved) {
  const std::string key = resolved.toStdString();
  auto found = assembly_model_cache_.find(key);
  if (found != assembly_model_cache_.end()) return &found->second;
  AssemblyModelCacheEntry entry;
  QFile file(resolved);
  if (!file.open(QIODevice::ReadOnly)) {
    entry.error = tr("Файл модели не найден или недоступен.");
    return &assembly_model_cache_.emplace(key, std::move(entry)).first->second;
  }
  const QByteArray bytes = file.readAll();
  const auto decoded = sketchcad::decode_project(
      std::string_view(bytes.constData(), bytes.size()));
  if (!std::holds_alternative<sketchcad::ProjectData>(decoded)) {
    entry.error = tr("Файл не является корректным проектом SketchCAD.");
    return &assembly_model_cache_.emplace(key, std::move(entry)).first->second;
  }
  const auto& project = std::get<sketchcad::ProjectData>(decoded);
  if (!project.part) {
    entry.error = tr("Файл модели не содержит деталь.");
    return &assembly_model_cache_.emplace(key, std::move(entry)).first->second;
  }
  auto built = sketchcad::rebuild_part(*project.part);
  if (const auto* failure = std::get_if<sketchcad::PartFailure>(&built)) {
    entry.error = tr("Не удалось перестроить модель (код %1).")
                      .arg(int(failure->reason));
    return &assembly_model_cache_.emplace(key, std::move(entry)).first->second;
  }
  const auto& build = std::get<sketchcad::PartBuild>(built);
  entry.shape = build.body.shape;
  entry.bounds = build.body.bounds;
  entry.color = primary_layer_color(project.part->layers);
  return &assembly_model_cache_.emplace(key, std::move(entry)).first->second;
}

bool PartController::start_assembly_load() {
  const auto part = document_.part_definition();
  if (!part) return false;
  if (assembly_watcher_) {
    assembly_watcher_->disconnect(this);
    assembly_watcher_->deleteLater();
    assembly_watcher_ = nullptr;
  }
  ++assembly_generation_;
  const auto generation = assembly_generation_;
  assembly_loading_ = true;
  assembly_status_ = tr("Загрузка моделей сборки…");
  assembly_message_.clear();
  assembly_conflicts_.clear();
  assembly_shape_.reset();
  assembly_colored_components_.clear();
  assembly_load_revision_ = document_.revision();
  revision_seen_ = document_.revision();
  emit changed();
  auto* watcher = new QFutureWatcher<AssemblyGeometrySnapshot>(this);
  assembly_watcher_ = watcher;
  connect(watcher, &QFutureWatcher<AssemblyGeometrySnapshot>::finished, this,
          [this, watcher, generation] {
            if (assembly_watcher_ == watcher) assembly_watcher_ = nullptr;
            const bool current = generation == assembly_generation_ &&
                                 assembly_loading_ && assembly_mode_;
            watcher->deleteLater();
            if (!current) return;
            if (document_.revision() != assembly_load_revision_) {
              assembly_loading_ = false;
              assembly_status_.clear();
              assembly_message_ =
                  tr("Сборка изменилась во время загрузки.");
              update_assembly_geometry();
              emit changed();
              return;
            }
            assembly_loading_ = false;
            apply_assembly_snapshot(watcher->result());
          });
  const auto base = document_.base_sketch();
  const auto revision = document_.revision();
  const auto extrusion = document_.extrusion_height();
  const auto next = document_.next_feature_id();
  const auto directory = project_directory_;
  const auto definition = *part;
  watcher->setFuture(QtConcurrent::run(
      [base, revision, extrusion, next, definition, directory]() {
        return load_assembly_snapshot(base, revision, true, extrusion,
                                      definition, next, directory);
      }));
  return true;
}

void PartController::apply_assembly_snapshot(
    AssemblyGeometrySnapshot snapshot) {
  assembly_shape_ = std::move(snapshot.shape);
  assembly_message_ = std::move(snapshot.message);
  assembly_conflicts_ = std::move(snapshot.conflicts);
  assembly_model_cache_ = std::move(snapshot.models);
  assembly_stl_cache_ = std::move(snapshot.stls);
  assembly_colored_components_ = std::move(snapshot.colors);
  assembly_loading_ = false;
  update_assembly_diagnosis();
  publish();
  emit changed();
}

AssemblyGeometrySnapshot PartController::take_assembly_snapshot() {
  AssemblyGeometrySnapshot snapshot;
  snapshot.shape = std::move(assembly_shape_);
  snapshot.message = std::move(assembly_message_);
  snapshot.conflicts = std::move(assembly_conflicts_);
  snapshot.models = std::move(assembly_model_cache_);
  snapshot.stls = std::move(assembly_stl_cache_);
  snapshot.colors = std::move(assembly_colored_components_);
  return snapshot;
}

bool PartController::import_assembly_model(const QString& path) {
  if (!assembly_mode_ || !document_.part_definition()) return false;
  QString local = path;
  const QUrl url(path);
  if (url.isLocalFile()) local = url.toLocalFile();
  local = QFileInfo(local).absoluteFilePath();
  const auto* loaded = load_assembly_model(local);
  if (!loaded || !loaded->error.isEmpty()) {
    assembly_message_ = loaded ? loaded->error
                               : tr("Не удалось загрузить модель.");
    emit changed();
    return false;
  }
  auto part = definition();
  if (part.assembly.next_model_id == 0 ||
      part.assembly.next_model_id == UINT64_MAX) {
    assembly_message_ = tr("Не удалось выделить идентификатор компонента.");
    emit changed();
    return false;
  }
  QString stored = local;
  if (!project_directory_.isEmpty()) {
    const QString relative = QDir(project_directory_).relativeFilePath(local);
    if (!relative.startsWith(QStringLiteral("..")) &&
        !QDir::isAbsolutePath(relative))
      stored = relative;
  }
  sketchcad::AssemblyModel model;
  model.id = part.assembly.next_model_id++;
  model.name = QFileInfo(local).completeBaseName().toStdString();
  model.path = stored.toStdString();
  part.assembly.models.push_back(std::move(model));
  if (!document_.set_part(std::move(part), "Import model")) {
    if (assembly_message_.isEmpty() && !error_.isEmpty())
      assembly_message_ = error_;
    else if (assembly_message_.isEmpty())
      assembly_message_ = tr("Не удалось добавить модель в сборку.");
    emit changed();
    return false;
  }
  assembly_message_.clear();
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::enter_assembly_mode() {
  if (!document_.part_definition() || document_.gesture_active()) return false;
  if (previewing_) cancel();
  clear_selection_state();
  assembly_mode_ = true;
  assembly_message_.clear();
  assembly_conflicts_.clear();
  assembly_shape_.reset();
  assembly_colored_components_.clear();
  assembly_stl_cache_.clear();
  assembly_model_cache_.clear();
  assembly_dof_ = -1;
  assembly_status_.clear();
  assembly_violated_.clear();
  assembly_dependent_.clear();
  revision_seen_.reset();
  const auto part = document_.part_definition();
  if (assembly_async_enabled_ && part && part->features.empty() &&
      !part->assembly.models.empty() &&
      start_assembly_load())
    return true;
  refresh();
  return true;
}

void PartController::leave_assembly_mode() {
  if (!assembly_mode_) return;
  ++assembly_generation_;
  assembly_loading_ = false;
  assembly_mode_ = false;
  assembly_shape_.reset();
  assembly_colored_components_.clear();
  assembly_message_.clear();
  assembly_conflicts_.clear();
  assembly_stl_cache_.clear();
  assembly_model_cache_.clear();
  assembly_dof_ = -1;
  assembly_status_.clear();
  assembly_violated_.clear();
  assembly_dependent_.clear();
  publish();
  emit changed();
}

void PartController::clear_assembly_state() {
  ++assembly_generation_;
  assembly_loading_ = false;
  assembly_mode_ = false;
  assembly_shape_.reset();
  assembly_colored_components_.clear();
  assembly_message_.clear();
  assembly_conflicts_.clear();
  assembly_stl_cache_.clear();
  assembly_model_cache_.clear();
  assembly_dof_ = -1;
  assembly_status_.clear();
  assembly_violated_.clear();
  assembly_dependent_.clear();
}

bool PartController::set_assembly_placement(const QString& component,
                                            double tx, double ty, double tz,
                                            double rx, double ry, double rz,
                                            bool visible) {
  if (!assembly_mode_ || !document_.part_definition()) return false;
  const auto key = parse_assembly_key(component);
  if (!key) return false;
  const std::array<double, 3> translation{tx, ty, tz};
  const std::array<double, 3> rotation{rx, ry, rz};
  if (!finite_triplet(translation) || !finite_triplet(rotation)) {
    assembly_message_ = tr("Положение должно быть конечным числом.");
    emit changed();
    return false;
  }
  auto part = definition();
  const sketchcad::AssemblyComponentRef reference = component_ref(*key);
  std::array<double, 3> current_translation{0, 0, 0};
  std::array<double, 3> current_rotation{0, 0, 0};
  bool fixed = false;
  if (!key->mesh && !key->model) {
    for (const auto& placement : part.assembly.bodies)
      if (placement.body == key->id) {
        current_translation = placement.translation;
        current_rotation = placement.rotation;
        break;
      }
  } else if (key->model) {
    for (const auto& model : part.assembly.models)
      if (model.id == key->id) {
        current_translation = model.translation;
        current_rotation = model.rotation;
        break;
      }
  } else {
    for (const auto& mesh : part.assembly.meshes)
      if (mesh.id == key->id) {
        current_translation = mesh.translation;
        current_rotation = mesh.rotation;
        break;
      }
  }
  for (const auto& constraint : part.assembly.constraints)
    if (constraint.kind == sketchcad::AssemblyConstraintKind::kFixed &&
        constraint.first == reference)
      fixed = true;
  if (fixed && (!same_triplet(translation, current_translation) ||
                !same_triplet(rotation, current_rotation))) {
    assembly_message_ = tr("Компонент зафиксирован связью и не перемещается.");
    emit changed();
    return false;
  }
  if (!key->mesh && !key->model) {
    bool known_body = false;
    for (const auto id : body_feature_ids_)
      known_body = known_body || id == key->id;
    if (!known_body) return false;
    auto& placements = part.assembly.bodies;
    auto it = std::find_if(
        placements.begin(), placements.end(),
        [&](const sketchcad::AssemblyPlacement& placement) {
          return placement.body == key->id;
        });
    if (it == placements.end()) {
      sketchcad::AssemblyPlacement placement;
      placement.body = key->id;
      placements.push_back(placement);
      it = placements.end() - 1;
    }
    it->translation = translation;
    it->rotation = rotation;
    it->visible = visible;
    if (visible && identity_triplet(translation) && identity_triplet(rotation))
      placements.erase(it);
  } else if (key->model) {
    auto it = std::find_if(
        part.assembly.models.begin(), part.assembly.models.end(),
        [&](const sketchcad::AssemblyModel& model) {
          return model.id == key->id;
        });
    if (it == part.assembly.models.end()) return false;
    it->translation = translation;
    it->rotation = rotation;
    it->visible = visible;
  } else {
    auto it = std::find_if(
        part.assembly.meshes.begin(), part.assembly.meshes.end(),
        [&](const sketchcad::AssemblyMesh& mesh) {
          return mesh.id == key->id;
        });
    if (it == part.assembly.meshes.end()) return false;
    it->translation = translation;
    it->rotation = rotation;
    it->visible = visible;
  }
  const bool transform_changed =
      !same_triplet(translation, current_translation) ||
      !same_triplet(rotation, current_rotation);
  if (transform_changed && !part.assembly.constraints.empty()) {
    const auto frames = assembly_frames(part);
    const auto solved = sketchcad::solve_assembly(frames, part.assembly.constraints);
    if (solved.status == sketchcad::AssemblySolveStatus::kSolved) {
      apply_assembly_frames(part, solved.components);
    } else {
      assembly_message_ =
          tr("Положение несовместимо с текущими связями.");
      emit changed();
      return false;
    }
  }
  if (!document_.set_part(std::move(part), "Move component")) {
    if (assembly_message_.isEmpty() && !error_.isEmpty())
      assembly_message_ = error_;
    emit changed();
    return false;
  }
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::set_assembly_visibility(const QString& component,
                                             bool visible) {
  if (!assembly_mode_ || !document_.part_definition()) return false;
  const auto key = parse_assembly_key(component);
  if (!key) return false;
  const auto part = definition();
  if (!key->mesh && !key->model) {
    for (const auto& placement : part.assembly.bodies)
      if (placement.body == key->id)
        return set_assembly_placement(
            component, placement.translation[0], placement.translation[1],
            placement.translation[2], placement.rotation[0],
            placement.rotation[1], placement.rotation[2], visible);
    return set_assembly_placement(component, 0, 0, 0, 0, 0, 0, visible);
  }
  if (key->model) {
    for (const auto& model : part.assembly.models)
      if (model.id == key->id)
        return set_assembly_placement(
            component, model.translation[0], model.translation[1],
            model.translation[2], model.rotation[0], model.rotation[1],
            model.rotation[2], visible);
    return false;
  }
  for (const auto& mesh : part.assembly.meshes)
    if (mesh.id == key->id)
      return set_assembly_placement(
          component, mesh.translation[0], mesh.translation[1],
          mesh.translation[2], mesh.rotation[0], mesh.rotation[1],
          mesh.rotation[2], visible);
  return false;
}

bool PartController::reset_assembly_placement(const QString& component) {
  return set_assembly_placement(component, 0, 0, 0, 0, 0, 0, true);
}

bool PartController::import_assembly_stl(const QString& path) {
  if (!assembly_mode_ || !document_.part_definition()) return false;
  QString local = path;
  const QUrl url(path);
  if (url.isLocalFile()) local = url.toLocalFile();
  local = QFileInfo(local).absoluteFilePath();
  auto imported = sketchcad::read_stl_shells(local.toStdString());
  if (!imported.error.empty()) {
    assembly_message_ = tr("STL: %1").arg(QString::fromStdString(imported.error));
    emit changed();
    return false;
  }
  if (imported.shells.empty()) {
    assembly_message_ = tr("STL не содержит тел.");
    emit changed();
    return false;
  }
  auto part = definition();
  if (part.assembly.next_mesh_id == 0 ||
      part.assembly.next_mesh_id == UINT64_MAX) {
    assembly_message_ = tr("Не удалось выделить идентификатор компонента.");
    emit changed();
    return false;
  }
  const QString base = QFileInfo(local).completeBaseName();
  const std::size_t shell_count = imported.shells.size();
  for (std::size_t index = 0; index < shell_count; ++index) {
    sketchcad::AssemblyMesh mesh;
    mesh.id = part.assembly.next_mesh_id++;
    mesh.name = (shell_count == 1
                     ? base
                     : tr("%1 · %2").arg(base).arg(index + 1))
                    .toStdString();
    mesh.path = local.toStdString();
    mesh.shell = index;
    part.assembly.meshes.push_back(std::move(mesh));
  }
  const std::string cache_key = local.toStdString();
  assembly_stl_cache_[cache_key] = std::move(imported);
  if (!document_.set_part(std::move(part), "Import STL")) {
    if (assembly_message_.isEmpty() && !error_.isEmpty())
      assembly_message_ = error_;
    else if (assembly_message_.isEmpty())
      assembly_message_ = tr("Не удалось добавить STL в сборку.");
    emit changed();
    return false;
  }
  assembly_message_.clear();
  revision_seen_.reset();
  notify_document();
  return true;
}

std::vector<sketchcad::AssemblyFrame> PartController::assembly_frames(
    const sketchcad::PartDefinition& part) const {
  std::vector<sketchcad::AssemblyFrame> frames;
  const std::size_t body_count =
      std::min(bodies_.size(), body_feature_ids_.size());
  for (std::size_t index = 0; index < body_count; ++index) {
    const sketchcad::FeatureId id = body_feature_ids_[index];
    sketchcad::AssemblyFrame frame;
    frame.component = {false, id};
    frame.center = bounds_center(bodies_[index].bounds);
    for (const auto& placement : part.assembly.bodies)
      if (placement.body == id) {
        frame.translation = placement.translation;
        frame.rotation = placement.rotation;
        break;
      }
    frames.push_back(frame);
  }
  for (const auto& mesh : part.assembly.meshes) {
    const auto cached = assembly_stl_cache_.find(mesh.path);
    if (cached == assembly_stl_cache_.end() ||
        !cached->second.error.empty() ||
        mesh.shell >= cached->second.shells.size())
      continue;
    sketchcad::AssemblyFrame frame;
    frame.component = {true, mesh.id};
    frame.center = bounds_center(cached->second.shells[mesh.shell].bounds);
    frame.translation = mesh.translation;
    frame.rotation = mesh.rotation;
    frames.push_back(frame);
  }
  for (const auto& model : part.assembly.models) {
    const QString resolved = resolve_assembly_model_path(model.path);
    const auto cached = assembly_model_cache_.find(resolved.toStdString());
    if (cached == assembly_model_cache_.end() ||
        !cached->second.error.isEmpty())
      continue;
    sketchcad::AssemblyFrame frame;
    frame.component.mesh = false;
    frame.component.model = true;
    frame.component.id = model.id;
    frame.center = bounds_center(cached->second.bounds);
    frame.translation = model.translation;
    frame.rotation = model.rotation;
    frames.push_back(frame);
  }
  return frames;
}

void PartController::update_assembly_diagnosis() {
  const auto part = document_.part_definition();
  if (!part || !assembly_mode_) {
    assembly_dof_ = -1;
    assembly_status_.clear();
    assembly_violated_.clear();
    assembly_dependent_.clear();
    return;
  }
  const auto frames = assembly_frames(*part);
  const auto diagnosis =
      sketchcad::diagnose_assembly(frames, part->assembly.constraints);
  assembly_dof_ = diagnosis.dof.value_or(-1);
  assembly_violated_ = diagnosis.violated;
  assembly_dependent_ = diagnosis.dependent;
  if (diagnosis.status == sketchcad::AssemblyDiagnosisStatus::kUnknown ||
      !diagnosis.dof) {
    assembly_status_ = tr("DOF ?");
  } else if (diagnosis.status ==
             sketchcad::AssemblyDiagnosisStatus::kConflicting) {
    assembly_status_ = tr("Конфликт · DOF %1").arg(*diagnosis.dof);
  } else if (diagnosis.status ==
             sketchcad::AssemblyDiagnosisStatus::kRedundant) {
    assembly_status_ = tr("Избыточно · DOF %1").arg(*diagnosis.dof);
  } else if (*diagnosis.dof == 0) {
    assembly_status_ = tr("DOF 0 · Полностью определён");
  } else {
    assembly_status_ = tr("Свободно: DOF %1").arg(*diagnosis.dof);
  }
}

QVariantList PartController::assembly_constraints() const {
  QVariantList rows;
  const auto part = document_.part_definition();
  if (!part) return rows;
  const QVariantList components = assembly_components();
  const auto name_for = [&](const sketchcad::AssemblyComponentRef& component) {
    const QString key = component_key_text(component);
    for (const auto& row : components) {
      const auto map = row.toMap();
      if (map.value(QStringLiteral("id")).toString() == key)
        return map.value(QStringLiteral("name")).toString();
    }
    return key;
  };
  const auto contains = [](const std::vector<std::uint64_t>& ids,
                           const std::uint64_t id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
  };
  for (const auto& constraint : part->assembly.constraints) {
    const QString first_key = component_key_text(constraint.first);
    const QString second_key = component_key_text(constraint.second);
    const QString first_name = name_for(constraint.first);
    const QString second_name =
        constraint.kind == sketchcad::AssemblyConstraintKind::kFixed
            ? QString()
            : name_for(constraint.second);
    const QString first_axis = constraint_axis_label(constraint.first_axis);
    const QString second_axis = constraint_axis_label(constraint.second_axis);
    QString text;
    switch (constraint.kind) {
      case sketchcad::AssemblyConstraintKind::kFixed:
        text = tr("Фиксация: %1").arg(first_name);
        break;
      case sketchcad::AssemblyConstraintKind::kCoincident:
        if (constraint.first_reference.kind ==
                sketchcad::AssemblyReferenceKind::kPoint &&
            constraint.second_reference.kind ==
                sketchcad::AssemblyReferenceKind::kPoint) {
          text = tr("Совпадение точек: %1 ↔ %2").arg(first_name, second_name);
        } else if (constraint.first_reference.kind ==
                       sketchcad::AssemblyReferenceKind::kPlane &&
                   constraint.second_reference.kind ==
                       sketchcad::AssemblyReferenceKind::kPlane) {
          text = tr("Совпадение граней: %1 ↔ %2").arg(first_name, second_name);
        } else {
          text = tr("Совпадение центров: %1 ↔ %2").arg(first_name, second_name);
        }
        break;
      case sketchcad::AssemblyConstraintKind::kCoaxial:
        if (constraint.first_reference.kind ==
                sketchcad::AssemblyReferenceKind::kAxis &&
            constraint.second_reference.kind ==
                sketchcad::AssemblyReferenceKind::kAxis) {
          text = tr("Соосность осей: %1 ↔ %2").arg(first_name, second_name);
        } else {
          text = tr("Соосность: %1.%2 ↔ %3.%4")
                     .arg(first_name, first_axis, second_name, second_axis);
        }
        break;
      case sketchcad::AssemblyConstraintKind::kParallel:
        text = tr("Параллельность: %1.%2 ↔ %3.%4")
                   .arg(first_name, first_axis, second_name, second_axis);
        break;
      case sketchcad::AssemblyConstraintKind::kPerpendicular:
        text = tr("Перпендикулярность: %1.%2 ↔ %3.%4")
                   .arg(first_name, first_axis, second_name, second_axis);
        break;
      case sketchcad::AssemblyConstraintKind::kDistance:
        text = tr("Расстояние: %1 ↔ %2 = %3 мм")
                   .arg(first_name, second_name,
                        QString::number(constraint.value, 'g', 6));
        break;
      case sketchcad::AssemblyConstraintKind::kAngle:
        text = tr("Угол: %1.%2 ↔ %3.%4 = %5°")
                   .arg(first_name, first_axis, second_name, second_axis,
                        QString::number(constraint.value, 'g', 6));
        break;
    }
    rows.push_back(QVariantMap{
        {QStringLiteral("id"), QString::number(constraint.id)},
        {QStringLiteral("kind"),
         constraint_kind_text(constraint.kind)},
        {QStringLiteral("first"), first_key},
        {QStringLiteral("second"), second_key},
        {QStringLiteral("first_axis"),
         constraint_axis_text(constraint.first_axis)},
        {QStringLiteral("second_axis"),
         constraint_axis_text(constraint.second_axis)},
        {QStringLiteral("value"), constraint.value},
        {QStringLiteral("text"), text},
        {QStringLiteral("conflicting"),
         contains(assembly_violated_, constraint.id)},
        {QStringLiteral("dependent"),
         contains(assembly_dependent_, constraint.id)}});
  }
  return rows;
}

bool PartController::add_assembly_constraint(const QString& kind,
                                             const QString& first,
                                             const QString& second,
                                             const QString& first_axis,
                                             const QString& second_axis,
                                             double value) {
  if (!assembly_mode_ || !document_.part_definition()) return false;
  const auto parsed_kind = constraint_kind_from_text(kind);
  if (!parsed_kind) {
    assembly_message_ = tr("Неизвестный тип связи.");
    emit changed();
    return false;
  }
  const auto first_key = parse_assembly_key(first);
  const auto second_key = parse_assembly_key(second);
  if (!first_key || (*parsed_kind != sketchcad::AssemblyConstraintKind::kFixed &&
                     !second_key)) {
    assembly_message_ = tr("Не выбран компонент для связи.");
    emit changed();
    return false;
  }
  if (*parsed_kind != sketchcad::AssemblyConstraintKind::kFixed &&
      *first_key == *second_key) {
    assembly_message_ = tr("Нужны два разных компонента.");
    emit changed();
    return false;
  }
  if (constraint_uses_axes(*parsed_kind)) {
    if (!constraint_axis_from_text(first_axis) ||
        !constraint_axis_from_text(second_axis)) {
      assembly_message_ = tr("Выберите оси для связи.");
      emit changed();
      return false;
    }
  }
  if (!std::isfinite(value) ||
      (*parsed_kind == sketchcad::AssemblyConstraintKind::kDistance &&
       value <= 0) ||
      (*parsed_kind == sketchcad::AssemblyConstraintKind::kAngle &&
       (value < 0 || value > 180))) {
    assembly_message_ = tr("Недопустимое значение связи.");
    emit changed();
    return false;
  }
  auto part = definition();
  const auto frames = assembly_frames(part);
  const auto available = [&](const AssemblyKey& key) {
    for (const auto& frame : frames)
      if (same_component(frame.component, key)) return true;
    return false;
  };
  if (!available(*first_key) ||
      (*parsed_kind != sketchcad::AssemblyConstraintKind::kFixed &&
       !available(*second_key))) {
    assembly_message_ = tr("Компонент недоступен для связи.");
    emit changed();
    return false;
  }
  if (*parsed_kind == sketchcad::AssemblyConstraintKind::kFixed) {
    for (const auto& constraint : part.assembly.constraints)
      if (constraint.kind == sketchcad::AssemblyConstraintKind::kFixed &&
          constraint.first == component_ref(*first_key)) {
        assembly_message_ = tr("Компонент уже зафиксирован.");
        emit changed();
        return false;
      }
  }
  if (part.assembly.next_constraint_id == 0 ||
      part.assembly.next_constraint_id == UINT64_MAX) {
    assembly_message_ = tr("Не удалось выделить идентификатор связи.");
    emit changed();
    return false;
  }
  sketchcad::AssemblyConstraint constraint;
  constraint.id = part.assembly.next_constraint_id++;
  constraint.kind = *parsed_kind;
  constraint.first = component_ref(*first_key);
  if (second_key) constraint.second = component_ref(*second_key);
  if (constraint_uses_axes(*parsed_kind)) {
    constraint.first_axis = *constraint_axis_from_text(first_axis);
    constraint.second_axis = *constraint_axis_from_text(second_axis);
  } else {
    constraint.first_axis = sketchcad::PrimitiveAxis::kZ;
    constraint.second_axis = sketchcad::PrimitiveAxis::kZ;
  }
  if (*parsed_kind == sketchcad::AssemblyConstraintKind::kDistance ||
      *parsed_kind == sketchcad::AssemblyConstraintKind::kAngle)
    constraint.value = value;
  part.assembly.constraints.push_back(constraint);
  const auto solved =
      sketchcad::solve_assembly(frames, part.assembly.constraints);
  if (solved.status == sketchcad::AssemblySolveStatus::kInvalidInput ||
      solved.status == sketchcad::AssemblySolveStatus::kNumericalFailure) {
    assembly_message_ =
        tr("Не удалось решить связи; связь не добавлена.");
    emit changed();
    return false;
  }
  if (solved.status == sketchcad::AssemblySolveStatus::kSolved)
    apply_assembly_frames(part, solved.components);
  if (!document_.set_part(std::move(part), "Add assembly constraint")) {
    if (assembly_message_.isEmpty() && !error_.isEmpty())
      assembly_message_ = error_;
    emit changed();
    return false;
  }
  revision_seen_.reset();
  notify_document();
  return true;
}

bool PartController::add_assembly_reference_constraint(
    const QString& kind, const QString& first, const QString& second,
    const QVariantList& first_reference,
    const QVariantList& second_reference) {
  if (!assembly_mode_ || !document_.part_definition()) return false;
  const auto parsed_kind = constraint_kind_from_text(kind);
  if (!parsed_kind ||
      (*parsed_kind != sketchcad::AssemblyConstraintKind::kCoincident &&
       *parsed_kind != sketchcad::AssemblyConstraintKind::kCoaxial)) {
    assembly_message_ = tr("Для геометрических ссылок доступны совпадение и соосность.");
    emit changed();
    return false;
  }
  const auto first_key = parse_assembly_key(first);
  const auto second_key = parse_assembly_key(second);
  const auto first_parsed = parse_assembly_reference(first_reference);
  const auto second_parsed = parse_assembly_reference(second_reference);
  if (!first_key || !second_key || *first_key == *second_key ||
      !first_parsed || !second_parsed) {
    assembly_message_ = tr("Выберите два разных тела и две корректные ссылки.");
    emit changed();
    return false;
  }
  if (first_key->mesh || first_key->model || second_key->mesh ||
      second_key->model) {
    assembly_message_ =
        tr("Геометрические ссылки доступны только для тел детали, не для STL и внешних моделей.");
    emit changed();
    return false;
  }
  auto part = definition();
  const auto frames = assembly_frames(part);
  const auto available = [&](const AssemblyKey& key) {
    for (const auto& frame : frames)
      if (same_component(frame.component, key)) return true;
    return false;
  };
  if (!available(*first_key) || !available(*second_key)) {
    assembly_message_ = tr("Компонент недоступен для связи.");
    emit changed();
    return false;
  }
  if (part.assembly.next_constraint_id == 0 ||
      part.assembly.next_constraint_id == UINT64_MAX) {
    assembly_message_ = tr("Не удалось выделить идентификатор связи.");
    emit changed();
    return false;
  }
  sketchcad::AssemblyConstraint constraint;
  constraint.id = part.assembly.next_constraint_id++;
  constraint.kind = *parsed_kind;
  constraint.first = component_ref(*first_key);
  constraint.second = component_ref(*second_key);
  constraint.first_reference = *first_parsed;
  constraint.second_reference = *second_parsed;
  if (!sketchcad::valid_assembly_reference_pair(constraint)) {
    assembly_message_ = tr("Тип ссылки не подходит к выбранной связи.");
    emit changed();
    return false;
  }
  part.assembly.constraints.push_back(constraint);
  const auto solved =
      sketchcad::solve_assembly(frames, part.assembly.constraints);
  if (solved.status == sketchcad::AssemblySolveStatus::kInvalidInput ||
      solved.status == sketchcad::AssemblySolveStatus::kNumericalFailure) {
    assembly_message_ =
        tr("Не удалось решить связи; ссылочная связь не добавлена.");
    emit changed();
    return false;
  }
  if (solved.status == sketchcad::AssemblySolveStatus::kSolved)
    apply_assembly_frames(part, solved.components);
  if (!document_.set_part(std::move(part), "Add assembly reference constraint")) {
    if (!error_.isEmpty()) assembly_message_ = error_;
    emit changed();
    return false;
  }
  revision_seen_.reset();
  notify_document();
  return true;
}


QVariantList PartController::localize_assembly_reference(
    const QString& component, const QVariantList& world_reference) {
  if (!assembly_mode_ || !document_.part_definition()) return {};
  const auto key = parse_assembly_key(component);
  const auto parsed = parse_assembly_reference(world_reference);
  if (!key || key->mesh || key->model || !parsed) return {};
  const auto body_count = std::min(bodies_.size(), body_feature_ids_.size());
  for (std::size_t index = 0; index < body_count; ++index) {
    if (body_feature_ids_[index] != key->id) continue;
    std::array<double, 3> translation{0, 0, 0};
    std::array<double, 3> rotation{0, 0, 0};
    const auto part = definition();
    for (const auto& placement : part.assembly.bodies)
      if (placement.body == key->id) {
        translation = placement.translation;
        rotation = placement.rotation;
        break;
      }
    const auto inverse = inverse_assembly_transform(
        bodies_[index].bounds, translation, rotation);
    if (!inverse) return {};
    gp_Pnt point(parsed->point[0], parsed->point[1], parsed->point[2]);
    gp_Vec direction(parsed->direction[0], parsed->direction[1],
                     parsed->direction[2]);
    point.Transform(*inverse);
    direction.Transform(*inverse);
    if (parsed->kind != sketchcad::AssemblyReferenceKind::kPoint &&
        direction.Magnitude() > 1e-12)
      direction.Normalize();
    constexpr double kBoundsMargin = 1e-3;
    if (point.X() < bodies_[index].bounds[0] - kBoundsMargin ||
        point.X() > bodies_[index].bounds[3] + kBoundsMargin ||
        point.Y() < bodies_[index].bounds[1] - kBoundsMargin ||
        point.Y() > bodies_[index].bounds[4] + kBoundsMargin ||
        point.Z() < bodies_[index].bounds[2] - kBoundsMargin ||
        point.Z() > bodies_[index].bounds[5] + kBoundsMargin)
      return {};
    sketchcad::AssemblyReference local_reference = *parsed;
    local_reference.point = {point.X(), point.Y(), point.Z()};
    local_reference.direction = {direction.X(), direction.Y(), direction.Z()};
    if (!sketchcad::assembly_reference_matches_shape(
            bodies_[index].shape, local_reference, 1e-3))
      return {};
    return QVariantList{QString::fromLatin1(
                            parsed->kind == sketchcad::AssemblyReferenceKind::kPoint
                                ? "point"
                                : parsed->kind == sketchcad::AssemblyReferenceKind::kAxis
                                      ? "axis"
                                      : "plane"),
                        point.X(), point.Y(), point.Z(), direction.X(),
                        direction.Y(), direction.Z()};
  }
  return {};
}


bool PartController::remove_assembly_constraint(const QString& id) {
  if (!assembly_mode_ || !document_.part_definition()) return false;
  bool ok = false;
  const std::uint64_t value = id.toULongLong(&ok);
  if (!ok || value == 0) return false;
  auto part = definition();
  const auto it = std::find_if(
      part.assembly.constraints.begin(), part.assembly.constraints.end(),
      [&](const sketchcad::AssemblyConstraint& constraint) {
        return constraint.id == value;
      });
  if (it == part.assembly.constraints.end()) return false;
  part.assembly.constraints.erase(it);
  if (!document_.set_part(std::move(part), "Remove assembly constraint")) {
    if (!error_.isEmpty()) assembly_message_ = error_;
    emit changed();
    return false;
  }
  revision_seen_.reset();
  notify_document();
  return true;
}

void PartController::update_assembly_geometry() {
  assembly_shape_.reset();
  assembly_colored_components_.clear();
  assembly_message_.clear();
  assembly_conflicts_.clear();
  const auto part = document_.part_definition();
  if (!part) return;
  for (const auto& model : part->assembly.models) {
    const QString resolved = resolve_assembly_model_path(model.path);
    if (!resolved.isEmpty()) load_assembly_model(resolved);
  }
  struct PlacedComponent {
    QString name;
    std::array<double, 6> bounds{};
    TopoDS_Shape shape;
    bool exact = true;
  };
  const QVariantList component_rows = assembly_components();
  const auto display_name = [&](bool mesh, bool model, std::uint64_t id) {
    sketchcad::AssemblyComponentRef ref;
    ref.mesh = mesh;
    ref.model = model;
    ref.id = id;
    const QString key = component_key_text(ref);
    for (const auto& row : component_rows) {
      const auto map = row.toMap();
      if (map.value(QStringLiteral("id")).toString() == key)
        return map.value(QStringLiteral("name")).toString();
    }
    return model ? tr("Модель %1").arg(id)
                 : mesh ? tr("STL %1").arg(id) : tr("Тело %1").arg(id);
  };
  std::vector<PlacedComponent> placed_components;
  std::vector<CadColoredShape> colored_components;
  TopoDS_Compound compound;
  BRep_Builder builder;
  builder.MakeCompound(compound);
  bool any = false;
  const auto append_message = [&](const QString& text) {
    if (!assembly_message_.isEmpty()) assembly_message_ += QLatin1Char('\n');
    assembly_message_ += text;
  };
  for (std::size_t index = 0;
       index < bodies_.size() && index < body_feature_ids_.size(); ++index) {
    const sketchcad::FeatureId id = body_feature_ids_[index];
    const sketchcad::AssemblyPlacement* placement = nullptr;
    for (const auto& candidate : part->assembly.bodies)
      if (candidate.body == id) {
        placement = &candidate;
        break;
      }
    if (placement && !placement->visible) continue;
    std::string layer_name = "main";
    for (const auto& feature : part->features)
      if (feature.id == id) {
        layer_name = feature.layer;
        break;
      }
    if (!layer_effective_visible(part->layers, layer_name)) continue;
    std::optional<QColor> layer_color;
    for (const auto& layer : part->layers)
      if (layer.name == layer_name) {
        layer_color = parse_assembly_color(layer.color);
        break;
      }
    const std::array<double, 3> translation =
        placement ? placement->translation : std::array<double, 3>{0, 0, 0};
    const std::array<double, 3> rotation =
        placement ? placement->rotation : std::array<double, 3>{0, 0, 0};
    const auto moved = sketchcad::place_assembly_shape(
        bodies_[index].shape, bodies_[index].bounds, translation, rotation);
    if (!moved) {
      append_message(tr("Не удалось разместить тело %1.").arg(id));
      continue;
    }
    builder.Add(compound, *moved);
    any = true;
    if (layer_color)
      colored_components.push_back({*moved, *layer_color});
    if (const auto bounds = sketchcad::shape_bounds(*moved))
      placed_components.push_back(
          {display_name(false, false, id), *bounds, *moved, true});
  }
  for (const auto& mesh : part->assembly.meshes) {
    auto cached = assembly_stl_cache_.find(mesh.path);
    if (cached == assembly_stl_cache_.end()) {
      cached = assembly_stl_cache_
                   .emplace(mesh.path, sketchcad::read_stl_shells(mesh.path))
                   .first;
    }
    if (!cached->second.error.empty()) {
      append_message(tr("%1: %2")
                         .arg(QString::fromStdString(mesh.name),
                              QString::fromStdString(cached->second.error)));
      continue;
    }
    if (mesh.shell >= cached->second.shells.size()) {
      append_message(tr("%1: в STL нет шелла %2")
                         .arg(QString::fromStdString(mesh.name))
                         .arg(mesh.shell + 1));
      continue;
    }
    if (!mesh.visible) continue;
    const auto& shell = cached->second.shells[mesh.shell];
    const auto moved = sketchcad::place_assembly_shape(
        shell.shape, shell.bounds, mesh.translation, mesh.rotation);
    if (!moved) {
      append_message(tr("Не удалось разместить %1.")
                         .arg(QString::fromStdString(mesh.name)));
      continue;
    }
    builder.Add(compound, *moved);
    any = true;
    if (const auto bounds = sketchcad::shape_bounds(*moved))
      placed_components.push_back(
          {display_name(true, false, mesh.id), *bounds, *moved, false});
  }
  for (const auto& model : part->assembly.models) {
    const QString resolved = resolve_assembly_model_path(model.path);
    const auto cached = assembly_model_cache_.find(resolved.toStdString());
    if (cached == assembly_model_cache_.end()) {
      append_message(tr("%1: модель не загружена.")
                         .arg(QString::fromStdString(model.name)));
      continue;
    }
    if (!cached->second.error.isEmpty()) {
      append_message(tr("%1: %2")
                         .arg(QString::fromStdString(model.name),
                              cached->second.error));
      continue;
    }
    if (!model.visible) continue;
    const auto moved = sketchcad::place_assembly_shape(
        cached->second.shape, cached->second.bounds, model.translation,
        model.rotation);
    if (!moved) {
      append_message(tr("Не удалось разместить %1.")
                         .arg(QString::fromStdString(model.name)));
      continue;
    }
    builder.Add(compound, *moved);
    any = true;
    if (cached->second.color)
      colored_components.push_back({*moved, *cached->second.color});
    if (const auto bounds = sketchcad::shape_bounds(*moved))
      placed_components.push_back(
          {display_name(false, true, model.id), *bounds, *moved, true});
  }
  if (any) assembly_shape_ = compound;
  assembly_colored_components_ = std::move(colored_components);
  std::vector<sketchcad::AssemblyCheckShape> checks;
  checks.reserve(placed_components.size());
  for (const auto& component : placed_components)
    checks.push_back({component.shape, component.exact});
  const auto overlaps = sketchcad::find_assembly_interference(checks);
  for (const auto& overlap : overlaps) {
    const auto& first = placed_components[overlap.first];
    const auto& second = placed_components[overlap.second];
    if (overlap.exact) {
      assembly_conflicts_.push_back(
          tr("%1 ↔ %2 · %3 мм³")
              .arg(first.name, second.name,
                   QString::number(overlap.volume, 'g', 6)));
    } else if (first.exact && second.exact) {
      assembly_conflicts_.push_back(
          tr("%1 ↔ %2 · AABB (ошибка B-Rep)").arg(first.name, second.name));
    } else {
      assembly_conflicts_.push_back(
          tr("%1 ↔ %2 · AABB (STL)").arg(first.name, second.name));
    }
  }
  for (const auto& constraint : part->assembly.constraints) {
    if (constraint.first_reference.kind ==
        sketchcad::AssemblyReferenceKind::kNone)
      continue;
    const auto has_geometry = [&](const sketchcad::AssemblyComponentRef& ref,
                                  const sketchcad::AssemblyReference& reference) {
      if (ref.mesh || ref.model) return false;
      const auto body_count = std::min(bodies_.size(), body_feature_ids_.size());
      for (std::size_t index = 0; index < body_count; ++index)
        if (body_feature_ids_[index] == ref.id)
          return sketchcad::assembly_reference_matches_shape(
              bodies_[index].shape, reference, 1e-3);
      return false;
    };
    if (!has_geometry(constraint.first, constraint.first_reference) ||
        !has_geometry(constraint.second, constraint.second_reference))
      append_message(tr("Геометрическая ссылка потеряна: %1 ↔ %2")
                         .arg(display_name(constraint.first.mesh,
                                           constraint.first.model,
                                           constraint.first.id),
                              display_name(constraint.second.mesh,
                                           constraint.second.model,
                                           constraint.second.id)));
  }
  update_assembly_diagnosis();
}
