#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

class HouseController;

// QML-facing adapter of the built-in material library. It owns the catalog
// view and delegates assignments to the current house project; the same
// assignments are persisted and exported to the Blender scene.
class MaterialsController : public QObject {
  Q_OBJECT
  Q_PROPERTY(QVariantList materials READ materials NOTIFY changed)
  Q_PROPERTY(QVariantList surfaceSlots READ surfaceSlots NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)

 public:
  explicit MaterialsController(HouseController* house,
                               QObject* parent = nullptr);

  QVariantList materials() const;
  QVariantList surfaceSlots() const;
  QString error() const { return error_; }

  Q_INVOKABLE bool assign(const QString& slot, const QString& material_id);
  Q_INVOKABLE bool clear(const QString& slot);
  Q_INVOKABLE void refresh();

 signals:
  void changed();

 private:
  HouseController* house_ = nullptr;
  QString error_;
};
