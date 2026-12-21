#pragma once

#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariantList>

#include <optional>

#include "sketchcad/script_rebuild.h"

// Builds a parsed OpenSCAD-subset script into a compound model and exports it
// to STL. One-shot: the result is not part of the document history.
class ScriptController : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(int solids READ solids NOTIFY changed)
  Q_PROPERTY(double volume READ volume NOTIFY changed)
  Q_PROPERTY(bool built READ built NOTIFY changed)
  Q_PROPERTY(QString code READ code NOTIFY changed)
  Q_PROPERTY(QVariantList parameters READ parameters NOTIFY changed)
 public:
  explicit ScriptController(QObject* parent = nullptr);
  QString error() const { return error_; }
  QString status() const { return status_; }
  int solids() const {
    return model_ ? static_cast<int>(model_->solids.size()) : 0;
  }
  double volume() const { return model_ ? model_->volume : 0; }
  bool built() const { return model_.has_value(); }
  QString code() const { return code_; }
  QVariantList parameters() const { return parameters_; }
  Q_INVOKABLE bool build(const QString& code);
  // Rewrites one top-level scalar parameter, rebuilds, and updates `code`.
  Q_INVOKABLE bool set_parameter(const QString& name,
                                 const QString& expression);
  Q_INVOKABLE bool export_stl(const QString& code, const QString& path);
  // Attaches the 3D preview; the controller publishes the built compound.
  Q_INVOKABLE void attach_view(QObject* view);
 signals:
  void changed();
  // A successful build replaced the canonical script text (for example after
  // a parameter edit); the dialog can now refresh its editor.
  void code_changed();
 private:
  void publish();
  std::optional<sketchcad::ScriptBuild> model_;
  QPointer<QObject> view_;
  QString error_;
  QString status_;
  QString code_;
  QVariantList parameters_;
};
