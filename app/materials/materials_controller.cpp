#include "materials/materials_controller.h"

#include <QUrl>
#include <QVariantMap>

#include "house/house_controller.h"
#include "sketchcad/house_materials.h"

MaterialsController::MaterialsController(HouseController* house,
                                         QObject* parent)
    : QObject(parent), house_(house) {
  if (house_) {
    connect(house_, &HouseController::changed, this,
            &MaterialsController::changed);
  }
}

QVariantList MaterialsController::materials() const {
  QVariantList rows;
  for (const sketchcad::HouseMaterial& material :
       sketchcad::house_materials()) {
    QVariantMap row;
    row.insert(QStringLiteral("id"), QString::fromStdString(material.id));
    row.insert(QStringLiteral("title"), QString::fromStdString(material.title));
    row.insert(QStringLiteral("category"),
               QString::fromStdString(material.category));
    row.insert(QStringLiteral("base_color"),
               QString::fromStdString(material.base_color));
    row.insert(QStringLiteral("roughness"), material.roughness);
    row.insert(QStringLiteral("metallic"), material.metallic);
    row.insert(QStringLiteral("license"),
               QString::fromStdString(material.license));
    row.insert(QStringLiteral("source"), QString::fromStdString(material.source));
    QString preview_url;
    if (!material.albedo.empty()) {
      preview_url = QUrl::fromLocalFile(
                        QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                        QStringLiteral("/assets/") +
                        QString::fromStdString(material.albedo))
                        .toString();
    }
    row.insert(QStringLiteral("preview_url"), preview_url);
    rows.append(row);
  }
  return rows;
}

QVariantList MaterialsController::surfaceSlots() const {
  QVariantList rows;
  std::map<std::string, std::string> assignments;
  if (house_) assignments = house_->material_assignments();
  for (const sketchcad::HouseMaterialSlot& slot :
       sketchcad::house_material_slots()) {
    QVariantMap row;
    row.insert(QStringLiteral("id"), QString::fromStdString(slot.id));
    row.insert(QStringLiteral("title"), QString::fromStdString(slot.title));
    const auto found = assignments.find(slot.id);
    const std::string material_id =
        found == assignments.end() ? std::string() : found->second;
    row.insert(QStringLiteral("material"), QString::fromStdString(material_id));
    const sketchcad::HouseMaterial* material =
        material_id.empty() ? nullptr : sketchcad::find_house_material(material_id);
    row.insert(QStringLiteral("material_title"),
               material ? QString::fromStdString(material->title) : QString());
    rows.append(row);
  }
  return rows;
}

bool MaterialsController::assign(const QString& slot, const QString& material_id) {
  error_.clear();
  if (!house_ ||
      !house_->set_material_assignment(slot.toStdString(),
                                       material_id.toStdString())) {
    error_ = house_ ? house_->error() : QStringLiteral("house_missing");
    emit changed();
    return false;
  }
  emit changed();
  return true;
}

bool MaterialsController::clear(const QString& slot) {
  error_.clear();
  if (!house_ || !house_->clear_material_assignment(slot.toStdString())) {
    error_ = house_ ? house_->error() : QStringLiteral("house_missing");
    emit changed();
    return false;
  }
  emit changed();
  return true;
}

void MaterialsController::refresh() { emit changed(); }
