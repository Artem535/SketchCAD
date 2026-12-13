#include "script_controller.h"

#include <QString>
#include <QUrl>

#include <string>
#include <variant>

namespace {
QString message(const sketchcad::ScriptFailure& failure) {
  return QString::fromStdString(failure.message);
}
}  // namespace

ScriptController::ScriptController(QObject* parent) : QObject(parent) {}

bool ScriptController::build(const QString& code) {
  const auto parsed = sketchcad::parse_script(code.toStdString());
  if (const auto* failure = std::get_if<sketchcad::ScriptFailure>(&parsed)) {
    model_.reset();
    error_ = message(*failure);
    status_.clear();
    emit changed();
    return false;
  }
  const auto built = sketchcad::build_script_model(
      std::get<sketchcad::ScriptProgram>(parsed));
  if (const auto* failure = std::get_if<sketchcad::ScriptFailure>(&built)) {
    model_.reset();
    error_ = message(*failure);
    status_.clear();
    emit changed();
    return false;
  }
  model_ = std::get<sketchcad::ScriptBuild>(built);
  error_.clear();
  status_ = tr("%1 тел · %2 мм³")
                .arg(model_->solids.size())
                .arg(QString::number(model_->volume, 'f', 1));
  emit changed();
  return true;
}

bool ScriptController::export_stl(const QString& code, const QString& path) {
  if (!build(code)) return false;
  QString local = path;
  const QUrl url(path);
  if (url.isLocalFile()) local = url.toLocalFile();
  if (!sketchcad::write_stl(model_->shape, local.toStdString())) {
    error_ = tr("Не удалось записать STL: %1").arg(local);
    emit changed();
    return false;
  }
  status_ = tr("STL сохранён: %1").arg(local);
  emit changed();
  return true;
}
