#include "house/house_ai_worker.h"

#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QUrl>

#include <string>
#include <vector>

#include "house/house_ai_agent.h"
#include "qt_http_transport.h"
#include "sketchcad/openai_provider.h"

void HouseAiWorker::run(const QString& goal, const QString& image_path,
                        quint64 generation, const QString& base_url,
                        const QString& model, const QString& api_key,
                        const QString& reasoning_effort) {
  if (api_key.isEmpty()) {
    emit finished(generation, false,
                  QStringLiteral("AI key is not configured. Open settings to "
                                 "enter the key."),
                  QString(), QString(), QString());
    return;
  }
  std::vector<std::string> images;
  if (!image_path.trimmed().isEmpty()) {
    QString local_path = image_path;
    if (local_path.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
      local_path = QUrl(local_path).toLocalFile();
    QFile file(local_path);
    if (!file.open(QIODevice::ReadOnly)) {
      emit finished(generation, false,
                    QStringLiteral("Cannot read the attached image"), QString(),
                    QString(), QString());
      return;
    }
    if (file.size() > 8 * 1024 * 1024) {
      emit finished(generation, false,
                    QStringLiteral("Attached image is larger than 8 MiB"),
                    QString(), QString(), QString());
      return;
    }
    const QFileInfo info(local_path);
    const auto suffix = info.suffix().toLower();
    QString mime;
    if (suffix == "png") mime = "image/png";
    else if (suffix == "jpg" || suffix == "jpeg") mime = "image/jpeg";
    else if (suffix == "webp") mime = "image/webp";
    else if (suffix == "bmp") mime = "image/bmp";
    if (mime.isEmpty()) {
      emit finished(generation, false,
                    QStringLiteral("Unsupported image format (use PNG, JPEG, "
                                   "WebP or BMP)"),
                    QString(), QString(), QString());
      return;
    }
    QImageReader reader(local_path);
    if (!reader.canRead()) {
      emit finished(generation, false,
                    QStringLiteral("The attached file is not a readable image"),
                    QString(), QString(), QString());
      return;
    }
    const QByteArray bytes = file.readAll();
    images.push_back(("data:" + mime.toStdString() + ";base64," +
                      bytes.toBase64().toStdString()));
  }

  constexpr const char* kPlanStagePrompt =
      "You are in stage 1 of a plan-first house workflow. Build only the "
      "house plan: storey dimensions, wall layout, and roof form. Use "
      "floors[].walls for a non-rectangular outer outline when needed. Do "
      "not include openings, terrace, plinth, accent, colours, finishes, "
      "gutters, chimney, or assumptions yet; they will be requested after "
      "the plan image is shown to you. Call set_facade_parameters exactly "
      "once with the plan fields only.";
  constexpr const char* kDetailsStagePrompt =
      "You are in stage 2 of a plan-first house workflow. The plan geometry "
      "is fixed and was rendered as the attached top-down plan image. Add "
      "the missing details step by step: openings, doors/windows, terrace, "
      "plinth, accent, colours, finishes, gutters, chimney, and explicit "
      "assumptions. Call set_facade_parameters with only detail fields; do "
      "not change the wall plan, dimensions, or roof geometry. To add a "
      "typed library object call place_house_object with type_id, wall "
      "(-1 for floor/site), and the placement fields. After each call the "
      "app applies the details and sends an updated plan image. When the "
      "house is complete, answer DONE without calling a tool.";

  QtHttpTransport transport;
  const sketchcad::OpenAiCompatibleConfig config{
      api_key.toStdString(), model.toStdString(), base_url.toStdString(),
      reasoning_effort.toStdString(), true};
  sketchcad::OpenAiCompatibleProvider provider(config, transport);
  QString pending_content;
  QString pending_reasoning;
  QElapsedTimer token_timer;
  token_timer.start();
  const auto flush_tokens = [&]() {
    if (pending_content.isEmpty() && pending_reasoning.isEmpty()) return;
    emit token(generation, pending_content, pending_reasoning);
    pending_content.clear();
    pending_reasoning.clear();
    token_timer.restart();
  };
  sketchcad::house_ai::HouseAiAgent agent(
      provider, goal.toStdString(), images,
      [this, generation](const sketchcad::AgentStep& step) {
        QString line = QStringLiteral("Шаг %1: %2")
                           .arg(step.step)
                           .arg(QString::fromStdString(step.tool));
        if (!step.ok && !step.error.empty())
          line += QStringLiteral(" — ") + QString::fromStdString(step.error);
        emit progress(generation, line);
      },
      [&](std::string content, std::string reasoning) {
        pending_content += QString::fromStdString(content);
        pending_reasoning += QString::fromStdString(reasoning);
        if (token_timer.elapsed() >= 80 ||
            pending_content.size() + pending_reasoning.size() >= 4096)
          flush_tokens();
      });
  agent.set_snapshot_provider(snapshot_provider_);
  const auto result = agent.run(6);
  flush_tokens();
  if (!result.ok) {
    const QString error = result.errors.empty()
                              ? QStringLiteral("ai_agent_failed")
                              : QString::fromStdString(result.errors.front());
    emit finished(generation, false, error, QString(), QString(),
                  QString::fromStdString(result.text));
    return;
  }
  emit finished(generation, true, QString(),
                QString::fromStdString(result.arguments_json),
                QString::fromStdString(result.declaration),
                QString::fromStdString(result.text));

}
