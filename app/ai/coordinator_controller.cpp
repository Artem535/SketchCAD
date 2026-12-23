#include "coordinator_controller.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QString>
#include <QVariantList>

#include <utility>

#include "ai_key.h"
#include "ai_settings.h"
#include "coordinator_worker.h"
#include "house/house_controller.h"
#include "materials/materials_controller.h"
#include "sketchcad/ai_provider.h"
#include "stream_text.h"
#include "part_controller.h"

CoordinatorController::CoordinatorController(HouseController& house,
                                             PartController& part,
                                             MaterialsController* materials,
                                             AiSettings* settings,
                                             QObject* parent)
    : QObject(parent), house_(house), part_(part), materials_(materials),
      settings_(settings) {
  worker_ = new CoordinatorWorker(&house_, &part_, materials_);
  worker_->moveToThread(&thread_);
  connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
  connect(worker_, &CoordinatorWorker::progress, this,
          &CoordinatorController::worker_progress, Qt::QueuedConnection);
  connect(worker_, &CoordinatorWorker::finished, this,
          &CoordinatorController::worker_finished, Qt::QueuedConnection);
  connect(worker_, &CoordinatorWorker::workspaceRequested, this,
          &CoordinatorController::worker_workspace, Qt::QueuedConnection);
  connect(worker_, &CoordinatorWorker::photoReady, this,
          &CoordinatorController::worker_photo, Qt::QueuedConnection);
  connect(worker_, &CoordinatorWorker::token, this,
          &CoordinatorController::worker_token, Qt::QueuedConnection);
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
  const int max_rounds = settings_ ? settings_->house_rounds() : 3;
  const int judge_samples = settings_ ? settings_->judge_samples() : 1;
  generation_++;
  running_ = true;
  worker_->begin_run();
  error_.clear();
  text_.clear();
  streaming_text_.clear();
  photo_url_.clear();
  status_ = QStringLiteral("Координатор выбирает действие");
  emit changed();
  const quint64 generation = generation_;
  const sketchcad::PartDefinition part_context = part_.current_definition();
  std::vector<sketchcad::ProviderMessage> history;
  for (const QVariant& entry : conversation_) {
    const QVariantMap row = entry.toMap();
    sketchcad::ProviderMessage message;
    message.role = row.value(QStringLiteral("role")).toString().toStdString();
    message.content = row.value(QStringLiteral("text")).toString().toStdString();
    history.push_back(std::move(message));
  }
  QString material_context;
  if (materials_) {
    QJsonArray slotRows;
    for (const QVariant& entry : materials_->surfaceSlots()) {
      const QVariantMap row = entry.toMap();
      slotRows.append(QJsonObject{
          {QStringLiteral("id"), row.value(QStringLiteral("id")).toString()},
          {QStringLiteral("title"), row.value(QStringLiteral("title")).toString()},
          {QStringLiteral("material"), row.value(QStringLiteral("material")).toString()}});
    }
    QJsonArray catalog;
    for (const QVariant& entry : materials_->materials()) {
      const QVariantMap row = entry.toMap();
      catalog.append(QJsonObject{
          {QStringLiteral("id"), row.value(QStringLiteral("id")).toString()},
          {QStringLiteral("title"), row.value(QStringLiteral("title")).toString()}});
    }
    material_context = QString::fromUtf8(QJsonDocument(
        QJsonObject{{QStringLiteral("slots"), slotRows},
                    {QStringLiteral("catalog"), catalog}}).toJson(QJsonDocument::Compact));
  }
  QMetaObject::invokeMethod(
      worker_,
      [worker = worker_, goal, image_path, generation, base_url, model, key,
       reasoning, workspace = workspace_, part_context, history,
       material_context, max_rounds, judge_samples]() {
        worker->run(goal, image_path, generation, base_url, model, key,
                    reasoning, workspace, part_context, history,
                    material_context, max_rounds, judge_samples);
      },
      Qt::QueuedConnection);
}

void CoordinatorController::cancel() {
  if (!running_) return;
  worker_->request_cancel();
  generation_++;
  running_ = false;
  streaming_text_.clear();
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

void CoordinatorController::set_conversation(const QVariantList& conversation) {
  conversation_ = conversation;
}

void CoordinatorController::clear() {
  if (running_) return;
  text_.clear();
  streaming_text_.clear();
  photo_url_.clear();
  error_.clear();
  status_.clear();
  emit changed();
}

void CoordinatorController::worker_finished(quint64 generation, bool ok,
                                            const QString& error,
                                            const QString& text) {
  if (generation != generation_ || !running_) return;
  running_ = false;
  streaming_text_.clear();
  error_ = error;
  text_ = text;
  status_ = ok ? QStringLiteral("Готово")
               : (error == QStringLiteral("coordinator_step_limit")
                      ? QStringLiteral("Координатор не завершил задачу")
                      : QStringLiteral("Ошибка координатора"));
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

void CoordinatorController::worker_token(quint64 generation,
                                         const QString& content,
                                         const QString& reasoning) {
  if (generation != generation_ || !running_) return;
  append_ai_stream_delta(&streaming_text_, content, reasoning);
  emit changed();
}

void CoordinatorController::worker_photo(quint64 generation,
                                         const QString& data_url) {
  if (generation != generation_ || !running_) return;
  photo_url_ = data_url;
  emit changed();
}
