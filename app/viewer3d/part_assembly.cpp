#include "part_controller.h"

#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>

#include <QFileInfo>
#include <QUrl>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "sketchcad/assembly_geometry.h"
#include "sketch_controller.h"

namespace {
struct AssemblyKey {
  bool mesh = false;
  std::uint64_t id = 0;
};

std::optional<AssemblyKey> parse_assembly_key(const QString& text) {
  const int colon = text.indexOf(':');
  if (colon <= 0) return std::nullopt;
  bool ok = false;
  const std::uint64_t id = text.mid(colon + 1).toULongLong(&ok);
  if (!ok || id == 0) return std::nullopt;
  if (text.startsWith(QStringLiteral("body:"))) return AssemblyKey{false, id};
  if (text.startsWith(QStringLiteral("mesh:"))) return AssemblyKey{true, id};
  return std::nullopt;
}

bool finite_triplet(const std::array<double, 3>& values) {
  return std::isfinite(values[0]) && std::isfinite(values[1]) &&
         std::isfinite(values[2]);
}

bool identity_triplet(const std::array<double, 3>& values) {
  return values[0] == 0 && values[1] == 0 && values[2] == 0;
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
    rows.push_back(QVariantMap{
        {QStringLiteral("id"), QStringLiteral("body:%1").arg(id)},
        {QStringLiteral("source"), QStringLiteral("body")},
        {QStringLiteral("name"), title},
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
        {QStringLiteral("translation"),
         QVariantList{mesh.translation[0], mesh.translation[1],
                      mesh.translation[2]}},
        {QStringLiteral("rotation"),
         QVariantList{mesh.rotation[0], mesh.rotation[1], mesh.rotation[2]}},
        {QStringLiteral("visible"), mesh.visible},
        {QStringLiteral("present"), present},
        {QStringLiteral("message"), message}});
  }
  return rows;
}

bool PartController::enter_assembly_mode() {
  if (!document_.part_definition() || document_.gesture_active()) return false;
  if (previewing_) cancel();
  clear_selection_state();
  assembly_mode_ = true;
  assembly_message_.clear();
  assembly_conflicts_.clear();
  assembly_shape_.reset();
  assembly_stl_cache_.clear();
  revision_seen_.reset();
  refresh();
  return true;
}

void PartController::leave_assembly_mode() {
  if (!assembly_mode_) return;
  assembly_mode_ = false;
  assembly_shape_.reset();
  assembly_message_.clear();
  assembly_conflicts_.clear();
  assembly_stl_cache_.clear();
  publish();
  emit changed();
}

void PartController::clear_assembly_state() {
  assembly_mode_ = false;
  assembly_shape_.reset();
  assembly_message_.clear();
  assembly_conflicts_.clear();
  assembly_stl_cache_.clear();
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
  if (!key->mesh) {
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
  if (!key->mesh) {
    for (const auto& placement : part.assembly.bodies)
      if (placement.body == key->id)
        return set_assembly_placement(
            component, placement.translation[0], placement.translation[1],
            placement.translation[2], placement.rotation[0],
            placement.rotation[1], placement.rotation[2], visible);
    return set_assembly_placement(component, 0, 0, 0, 0, 0, 0, visible);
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

void PartController::update_assembly_geometry() {
  assembly_shape_.reset();
  assembly_message_.clear();
  assembly_conflicts_.clear();
  const auto part = document_.part_definition();
  if (!part) return;
  struct PlacedComponent {
    QString name;
    std::array<double, 6> bounds{};
  };
  std::vector<PlacedComponent> placed_components;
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
    if (const auto bounds = sketchcad::shape_bounds(*moved))
      placed_components.push_back(
          {tr("тело %1").arg(id), *bounds});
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
          {QString::fromStdString(mesh.name), *bounds});
  }
  if (any) assembly_shape_ = compound;
  constexpr double kConflictTolerance = 1e-4;
  for (std::size_t first = 0; first < placed_components.size(); ++first)
    for (std::size_t second = first + 1; second < placed_components.size();
         ++second) {
      const auto& a = placed_components[first].bounds;
      const auto& b = placed_components[second].bounds;
      const bool overlap =
          a[3] > b[0] + kConflictTolerance &&
          b[3] > a[0] + kConflictTolerance &&
          a[4] > b[1] + kConflictTolerance &&
          b[4] > a[1] + kConflictTolerance &&
          a[5] > b[2] + kConflictTolerance &&
          b[5] > a[2] + kConflictTolerance;
      if (overlap)
        assembly_conflicts_.push_back(
            QStringLiteral("%1 ↔ %2")
                .arg(placed_components[first].name,
                     placed_components[second].name));
    }
}
