#include "coordinator_worker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QString>
#include <QUrl>
#include <QUuid>

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ai_controller.h"
#include "ai_key.h"
#include "house/house_ai_worker.h"
#include "house/house_controller.h"
#include "materials/materials_controller.h"
#include "part_controller.h"
#include "sketchcad/agent_coordinator.h"
#include "sketchcad/house_declarative.h"
#include "sketchcad/openai_provider.h"
#include "qt_http_transport.h"

namespace {

std::optional<std::string> image_data_url(const QString& image_path,
                                          QString* error) {
  if (image_path.trimmed().isEmpty()) return std::nullopt;
  QString local = image_path;
  if (local.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
    local = QUrl(local).toLocalFile();
  QFile file(local);
  if (!file.open(QIODevice::ReadOnly)) {
    if (error) *error = QStringLiteral("Cannot read the attached image");
    return std::nullopt;
  }
  if (file.size() > 8 * 1024 * 1024) {
    if (error) *error = QStringLiteral("Attached image is larger than 8 MiB");
    return std::nullopt;
  }
  const QFileInfo info(local);
  const QString suffix = info.suffix().toLower();
  QString mime;
  if (suffix == QStringLiteral("png")) mime = QStringLiteral("image/png");
  else if (suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg"))
    mime = QStringLiteral("image/jpeg");
  else if (suffix == QStringLiteral("webp")) mime = QStringLiteral("image/webp");
  else if (suffix == QStringLiteral("bmp")) mime = QStringLiteral("image/bmp");
  if (mime.isEmpty()) {
    if (error) *error = QStringLiteral("Unsupported image format");
    return std::nullopt;
  }
  QImageReader reader(local);
  if (!reader.canRead()) {
    if (error) *error = QStringLiteral("The attached file is not a readable image");
    return std::nullopt;
  }
  const QByteArray bytes = file.readAll();
  return "data:" + mime.toStdString() + ";base64," + bytes.toBase64().toStdString();
}

QString preview_snapshot(HouseController* house) {
  if (!house) return {};
  const QUrl url(house->preview_url());
  if (!url.isLocalFile()) return {};
  QFile file(url.toLocalFile());
  if (!file.open(QIODevice::ReadOnly)) return {};
  const QByteArray bytes = file.readAll();
  if (bytes.isEmpty()) return {};
  return QStringLiteral("data:image/png;base64,") + QString::fromLatin1(bytes.toBase64());
}

QString current_material_context(MaterialsController* materials) {
  if (!materials) return {};
  QString context;
  QMetaObject::invokeMethod(
      materials,
      [materials, &context]() {
        QJsonArray slot_rows;
        for (const QVariant& entry : materials->surfaceSlots()) {
          const QVariantMap row = entry.toMap();
          slot_rows.append(QJsonObject{
              {QStringLiteral("id"), row.value(QStringLiteral("id")).toString()},
              {QStringLiteral("title"), row.value(QStringLiteral("title")).toString()},
              {QStringLiteral("material"), row.value(QStringLiteral("material")).toString()}});
        }
        QJsonArray catalog;
        for (const QVariant& entry : materials->materials()) {
          const QVariantMap row = entry.toMap();
          catalog.append(QJsonObject{
              {QStringLiteral("id"), row.value(QStringLiteral("id")).toString()},
              {QStringLiteral("title"), row.value(QStringLiteral("title")).toString()}});
        }
        context = QString::fromUtf8(QJsonDocument(
            QJsonObject{{QStringLiteral("slots"), slot_rows},
                        {QStringLiteral("catalog"), catalog}}).toJson(QJsonDocument::Compact));
      },
      Qt::BlockingQueuedConnection);
  return context;
}

sketchcad::house_ai::HouseAiApplyResult apply_house(
    HouseController* house, const sketchcad::house_ai::HouseAiState& state) {
  sketchcad::house_ai::HouseAiApplyResult result;
  if (!house) {
    result.error = "house controller unavailable";
    return result;
  }
  QMetaObject::invokeMethod(
      house,
      [house, state, &result]() {
        const bool applied =
            !state.declaration.empty()
                ? house->apply_ai_declaration(
                      QString::fromStdString(state.declaration),
                      QStringLiteral("AI coordinator"))
                : house->apply_ai_plan(
                      QString::fromStdString(state.arguments_json),
                      QStringLiteral("AI coordinator"));
        if (!applied) {
          result.error = house->ai_error().toStdString();
          if (result.error.empty()) result.error = "house_apply_failed";
          return;
        }
        result.ok = true;
        house->set_view_preset(QStringLiteral("photo_left"));
        // Render the AI snapshot on a clean presentation-mode controller. The
        // main controller is in plan mode while the AI is running, and its
        // plan render layout does not include the photo environment.
        const auto compiled =
            sketchcad::compile_house_declaration(state.declaration);
        if (compiled.ok) {
          HouseController clean_house;
          clean_house.set_house_project(compiled.house);
          clean_house.set_view_preset(QStringLiteral("photo_left"));
          const QString clean_scene = QDir(QDir::tempPath())
                                          .filePath(QStringLiteral(
                                              "sketchcad-ai-house-scene-%1.json")
                                                        .arg(QUuid::createUuid()
                                                                 .toString(
                                                                     QUuid::WithoutBraces)));
          if (clean_house.export_render_scene(clean_scene)) {
            const QString photo = clean_house.render_photo_image(
                clean_scene, 640, 360, 128, QStringLiteral("mitsuba-embedded"));
            if (!photo.isEmpty()) result.snapshot = photo.toStdString();
            QFile::remove(clean_scene);
          }
        }
        const int old_width = house->render_width();
        const int old_height = house->render_height();
        const int old_quality = house->render_quality();
        house->set_render_size(960, 540);
        house->set_render_quality(0);
        const bool rendered = house->render_preview(QStringLiteral("filament"));
        house->set_render_size(old_width, old_height);
        house->set_render_quality(old_quality);
        if (rendered) {
          const QString snapshot = preview_snapshot(house);
          if (!snapshot.isEmpty())
            result.snapshot = snapshot.toStdString();
        }
      },
      Qt::BlockingQueuedConnection);
  return result;
}

}  // namespace

CoordinatorWorker::CoordinatorWorker(HouseController* house,
                                     PartController* part,
                                     MaterialsController* materials)
    : house_(house), part_(part), materials_(materials) {}

void CoordinatorWorker::run(
    const QString& goal, const QString& image_path, quint64 generation,
    const QString& base_url, const QString& model, const QString& api_key,
    const QString& reasoning_effort, const QString& workspace,
    const sketchcad::PartDefinition& part_context,
    const std::vector<sketchcad::ProviderMessage>& history,
    const QString& material_context) {
  QString image_error;
  const auto image = image_data_url(image_path, &image_error);
  if (!image_error.isEmpty()) {
    emit finished(generation, false, image_error, QString());
    return;
  }
  std::vector<std::string> images;
  if (image) images.push_back(*image);

  QtHttpTransport transport;
  const sketchcad::OpenAiCompatibleConfig config{
      api_key.toStdString(), model.toStdString(), base_url.toStdString(),
      reasoning_effort.toStdString(), true};
  sketchcad::OpenAiCompatibleProvider provider(config, transport);
  QString current_workspace = workspace.isEmpty() ? QStringLiteral("unknown")
                                                  : workspace;
  QString result_text;

  const auto run_house =
      [this, &image_path, generation, &base_url, &model, &api_key,
       &reasoning_effort](
          const QString& delegate_goal) -> sketchcad::CoordinatorDelegateResult {
    sketchcad::CoordinatorDelegateResult result;
    if (cancelled_.load()) {
      result.error = "ai_cancelled";
      return result;
    }
    if (!house_) {
      result.error = "house controller unavailable";
      return result;
    }
    HouseAiWorker worker;
    worker.set_apply_provider(
        [this](const sketchcad::house_ai::HouseAiState& state) {
          if (cancelled_.load()) {
            sketchcad::house_ai::HouseAiApplyResult result;
            result.error = "ai_cancelled";
            return result;
          }
          return apply_house(house_, state);
        });
    bool ok = false;
    QString error;
    QString text;
    QObject::connect(
        &worker, &HouseAiWorker::finished, &worker,
        [&](quint64, bool worker_ok, const QString& worker_error,
            const QString&, const QString&, const QString& worker_text) {
          ok = worker_ok;
          error = worker_error;
          text = worker_text;
        });
    QObject::connect(
        &worker, &HouseAiWorker::token, &worker,
        [this, generation](quint64, const QString& content,
                           const QString& reasoning) {
          emit token(generation, content, reasoning);
        });
    QObject::connect(
        &worker, &HouseAiWorker::progress, &worker,
        [this, generation](quint64, const QString& line) {
          emit progress(generation, QStringLiteral("Дом: ") + line);
        });
    worker.run(delegate_goal, image_path, generation, base_url, model, api_key,
               reasoning_effort);
    if (cancelled_.load()) {
      result.error = "ai_cancelled";
      return result;
    }
    result.ok = ok;
    result.summary = text.toStdString();
    if (!ok) {
      result.error = error.isEmpty() ? "house_agent_failed"
                                     : error.toStdString();
    }
    return result;
  };

  const auto run_part =
      [this, &image_path, generation, &part_context, &base_url, &model,
       &api_key](const QString& delegate_goal)
          -> sketchcad::CoordinatorDelegateResult {
    sketchcad::CoordinatorDelegateResult result;
    if (cancelled_.load()) {
      result.error = "ai_cancelled";
      return result;
    }
    if (!part_) {
      result.error = "part controller unavailable";
      return result;
    }
    AiWorker worker;
    AiBuildResult part_result;
    QObject::connect(
        &worker, &AiWorker::finished, &worker,
        [&](quint64, AiBuildResult built) {
          part_result = std::move(built);
        });
    QObject::connect(
        &worker, &AiWorker::token, &worker,
        [this, generation](quint64, QString content, QString reasoning) {
          emit token(generation, content, reasoning);
        });
    QObject::connect(
        &worker, &AiWorker::progress, &worker,
        [this, generation](quint64, QString line) {
          emit progress(generation, QStringLiteral("Деталь: ") + line);
        });
    worker.run(delegate_goal, image_path, generation, part_context, QString(),
               base_url, model, api_key);
    if (!part_result.ok) {
      result.error = part_result.errors.isEmpty()
                         ? "part_agent_failed"
                         : part_result.errors.join(QStringLiteral("; ")).toStdString();
      return result;
    }
    if (cancelled_.load()) {
      result.error = "ai_cancelled";
      return result;
    }
    bool preview_ok = false;
    QMetaObject::invokeMethod(
        part_,
        [this, &part_result, &preview_ok]() {
          preview_ok = part_->begin_ai_preview(part_result.definition,
                                               "AI coordinator");
        },
        Qt::BlockingQueuedConnection);
    if (!preview_ok) {
      result.error = "cannot preview AI part";
      return result;
    }
    result.ok = true;
    result.preview_pending = true;
    result.summary = part_result.text.isEmpty()
                         ? std::string("part preview ready; press Apply")
                         : part_result.text.toStdString();
    return result;
  };

  sketchcad::AgentCoordinator coordinator(
      provider, goal.toStdString(), images,
      [this, &current_workspace](const std::string& target,
                                 std::string*) {
        current_workspace = QString::fromStdString(target);
        emit workspaceRequested(current_workspace);
        return true;
      },
      [&run_house](const std::string& delegate_goal,
                   const std::vector<std::string>&) {
        return run_house(QString::fromStdString(delegate_goal));
      },
      [&run_part](const std::string& delegate_goal,
                  const std::vector<std::string>&) {
        return run_part(QString::fromStdString(delegate_goal));
      },
      [this, &current_workspace, &material_context]() {
        QString fresh = current_material_context(materials_);
        if (fresh.isEmpty()) fresh = material_context;
        const std::string materials = fresh.isEmpty()
                                          ? std::string("{}")
                                          : fresh.toStdString();
        return "{\"workspace\":\"" + current_workspace.toStdString() +
               "\",\"materials\":" + materials + "}";
      },
      [this, generation](const sketchcad::AgentStep& step) {
        QString line;
        if (step.tool == "coordinator") {
          line = step.name == "repair"
                     ? QStringLiteral("Координатор исправляет ошибку…")
                     : QStringLiteral("Координатор думает…");
        } else {
          line = QStringLiteral("Шаг %1: %2")
                     .arg(step.step)
                     .arg(QString::fromStdString(step.tool));
          if (!step.ok && !step.error.empty())
            line += QStringLiteral(" — ") + QString::fromStdString(step.error);
        }
        emit progress(generation, line);
      });
  coordinator.set_history(history);
  coordinator.set_token_callback(
      [this, generation](std::string content, std::string reasoning) {
        emit token(generation, QString::fromStdString(content),
                   QString::fromStdString(reasoning));
      });
  if (house_) {
    coordinator.set_photo_provider(
        [this, generation](int width, int height, int samples,
                          std::string* error) -> bool {
          Q_UNUSED(width);
          Q_UNUSED(height);
          Q_UNUSED(samples);
          if (cancelled_.load()) {
            if (error) *error = "ai_cancelled";
            return false;
          }
          QString mode;
          int render_width = 1920;
          int render_height = 1080;
          int render_samples = 1024;
          QMetaObject::invokeMethod(
              house_,
              [this, &mode, &render_width, &render_height, &render_samples]() {
                mode = house_->render_mode();
                render_width = house_->render_width();
                render_height = house_->render_height();
                render_samples = house_->render_samples();
              },
              Qt::BlockingQueuedConnection);
          if (mode == QStringLiteral("filament")) {
            QString image;
            QMetaObject::invokeMethod(
                house_,
                [this, &image]() {
                  if (house_->render_preview(QStringLiteral("filament")))
                    image = preview_snapshot(house_);
                },
                Qt::BlockingQueuedConnection);
            if (image.isEmpty()) {
              if (error) *error = "Filament render failed";
              return false;
            }
            emit photoReady(generation, image);
            return true;
          }
          if (mode != QStringLiteral("mitsuba")) {
            if (error) *error = "unknown render mode";
            return false;
          }
          const QString scene_path =
              QDir(QDir::tempPath())
                  .filePath(QStringLiteral("sketchcad-coordinator-photo-%1.json")
                                .arg(QUuid::createUuid().toString(
                                    QUuid::WithoutBraces)));
          bool exported = false;
          QMetaObject::invokeMethod(
              house_,
              [this, &scene_path, &exported]() {
                exported = house_->export_render_scene(scene_path);
              },
              Qt::BlockingQueuedConnection);
          if (!exported) {
            if (error) *error = "cannot export the house scene";
            QFile::remove(scene_path);
            return false;
          }
          if (cancelled_.load()) {
            QFile::remove(scene_path);
            if (error) *error = "ai_cancelled";
            return false;
          }
          const QString image = house_->render_photo_image(
              scene_path, render_width, render_height, render_samples,
              QStringLiteral("mitsuba-embedded"));
          QFile::remove(scene_path);
          if (image.isEmpty()) {
            if (error) *error = "photo render failed";
            return false;
          }
          emit photoReady(generation, image);
          return true;
        });
  }

  if (materials_) {
    coordinator.set_materials_provider(
        [this](const std::string& slot, const std::string& material_id,
               std::string* error) -> bool {
          bool ok = false;
          QString message;
          QMetaObject::invokeMethod(
              materials_,
              [this, &slot, &material_id, &ok, &message]() {
                ok = materials_->assign(QString::fromStdString(slot),
                                        QString::fromStdString(material_id));
                message = materials_->error();
              },
              Qt::BlockingQueuedConnection);
          if (!ok && error)
            *error = message.isEmpty() ? "material assignment failed"
                                        : message.toStdString();
          return ok;
        });
  }
  const auto outcome = coordinator.run(16);
  result_text = QString::fromStdString(outcome.text);
  QString error;
  if (!outcome.ok && !outcome.errors.empty())
    error = QString::fromStdString(outcome.errors.front());
  else if (!outcome.ok)
    error = QStringLiteral("coordinator_failed");
  emit finished(generation, outcome.ok, error, result_text);
}
