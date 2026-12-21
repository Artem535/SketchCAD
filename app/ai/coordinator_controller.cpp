#include "coordinator_controller.h"

#include <QMetaObject>
#include <QString>

#include <utility>

#include "ai_key.h"
#include "ai_settings.h"
#include "coordinator_worker.h"
#include "house/house_controller.h"
#include "part_controller.h"

CoordinatorController::CoordinatorController(HouseController& house,
                                             PartController& part,
                                             AiSettings* settings,
                                             QObject* parent)
    : QObject(parent), house_(house), part_(part), settings_(settings) {
  worker_ = new CoordinatorWorker(&house_, &part_);
  worker_->moveToThread(&thread_);
  connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
  connect(worker_, &CoordinatorWorker::progress, this,
          &CoordinatorController::worker_progress, Qt::QueuedConnection);
  connect(worker_, &CoordinatorWorker::finished, this,
          &CoordinatorController::worker_finished, Qt::QueuedConnection);
  connect(worker_, &CoordinatorWorker::workspaceRequested, this,
          &CoordinatorController::worker_workspace, Qt::QueuedConnection);
  connect(&part_, &PartController::changed, this,
          &CoordinatorController::changed);
  thread_.start();
}

CoordinatorController::~CoordinatorController() {
  thread_.quit();
  thread_.wait();
}

bool CoordinatorController::previewing() const {
  return part_.previewing() && part_.preview_kind() == QStringLiteral("ai");
}

bool CoordinatorController::can_apply() const {
  return !running_ && previewing() && part_.can_confirm();
}

void CoordinatorController::run(const QString& goal, const QString& image_path) {
  if (running_) return;
  QString key = settings_ ? settings_->api_key() : QString();
  if (key.isEmpty()) key = load_ai_key();
  if (key.isEmpty()) {
    error_ = QStringLiteral(
        "AI key is not configured. Open settings to enter the key.");
    status_ = QStringLiteral("Ключ не настроен");
    text_.clear();
    emit changed();
    return;
  }
  const QString base_url =
      settings_ && !settings_->base_url().isEmpty()
          ? settings_->base_url()
          : default_ai_base_url();
  const QString model = settings_ && !settings_->model().isEmpty()
                            ? settings_->model()
                            : default_ai_model();
  const QString reasoning = settings_ ? settings_->reasoning_effort() : QString();
  generation_++;
  running_ = true;
  error_.clear();
  text_.clear();
  status_ = QStringLiteral("Координатор выбирает действие");
  emit changed();
  const quint64 generation = generation_;
  const sketchcad::PartDefinition part_context = part_.current_definition();
  QMetaObject::invokeMethod(
      worker_,
      [worker = worker_, goal, image_path, generation, base_url, model, key,
       reasoning, workspace = workspace_, part_context]() {
        worker->run(goal, image_path, generation, base_url, model, key,
                    reasoning, workspace, part_context);
      },
      Qt::QueuedConnection);
}

void CoordinatorController::cancel() {
  if (!running_) return;
  generation_++;
  running_ = false;
  status_ = QStringLiteral("Запрос отменён");
  emit changed();
}

void CoordinatorController::apply_part() {
  if (!can_apply()) return;
  if (part_.confirm()) {
    status_ = QStringLiteral("Деталь применена");
    error_.clear();
  } else {
    error_ = part_.error();
  }
  emit changed();
}

void CoordinatorController::set_workspace(const QString& workspace) {
  workspace_ = workspace;
}

void CoordinatorController::clear() {
  if (running_) return;
  text_.clear();
  error_.clear();
  status_.clear();
  emit changed();
}

void CoordinatorController::worker_finished(quint64 generation, bool ok,
                                            const QString& error,
                                            const QString& text) {
  if (generation != generation_ || !running_) return;
  running_ = false;
  error_ = error;
  text_ = text;
  status_ = ok ? QStringLiteral("Готово") : QStringLiteral("Ошибка координатора");
  emit changed();
  emit finished(generation, ok, error, text);
}

void CoordinatorController::worker_progress(quint64 generation,
                                            const QString& line) {
  if (generation != generation_ || !running_) return;
  status_ = line;
  emit changed();
}

void CoordinatorController::worker_workspace(const QString& workspace) {
  workspace_ = workspace;
  emit workspaceRequested(workspace);
  emit changed();
}
