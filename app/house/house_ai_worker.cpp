#include "house/house_ai_worker.h"

#include <QElapsedTimer>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUrl>

#include <algorithm>
#include <string>
#include <vector>

#include "house/house_ai_agent.h"
#include "house/house_ai_review.h"
#include "qt_http_transport.h"
#include "sketchcad/openai_provider.h"

namespace {

bool write_data_url(const std::string& url, const QString& path) {
  const auto comma = url.find(',');
  if (comma == std::string::npos) return false;
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly)) return false;
  return file.write(QByteArray::fromBase64(
             QByteArray::fromStdString(url.substr(comma + 1)))) >= 0;
}

QString save_review_report(const sketchcad::house_ai::HouseAiReviewResult& result,
                           const std::vector<std::string>& images,
                           const QString& model) {
  const QString root =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
      QStringLiteral("/house-ai-evals/") +
      QDateTime::currentDateTimeUtc().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz"));
  if (!QDir().mkpath(root)) return {};
  QFile house(root + QStringLiteral("/house.house"));
  if (house.open(QIODevice::WriteOnly | QIODevice::Text))
    house.write(QByteArray::fromStdString(result.best_state.declaration));
  QJsonArray rounds;
  for (const auto& round : result.rounds) {
    QJsonObject entry{{QStringLiteral("round"), round.round},
                      {QStringLiteral("score"), round.score},
                      {QStringLiteral("reached_target"), round.reached_target},
                      {QStringLiteral("declaration"), QString::fromStdString(round.declaration)},
                      {QStringLiteral("judge"), round.judge}};
    QJsonArray errors;
    for (const std::string& error : round.errors)
      errors.append(QString::fromStdString(error));
    entry.insert(QStringLiteral("errors"), errors);
    rounds.append(entry);
  }
  const QJsonObject report{
      {QStringLiteral("model"), model},
      {QStringLiteral("target"), 70},
      {QStringLiteral("best_round"), result.best_round},
      {QStringLiteral("best_score"), result.best_score},
      {QStringLiteral("reached_target"), result.reached_target},
      {QStringLiteral("rounds"), rounds}};
  QFile report_file(root + QStringLiteral("/report.json"));
  if (report_file.open(QIODevice::WriteOnly | QIODevice::Text))
    report_file.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
  if (result.best_round > 0 && result.best_round <= static_cast<int>(result.rounds.size())) {
    const auto& best = result.rounds[result.best_round - 1];
    QFile judge_file(root + QStringLiteral("/judge.json"));
    if (judge_file.open(QIODevice::WriteOnly | QIODevice::Text))
      judge_file.write(QJsonDocument(best.judge).toJson(QJsonDocument::Indented));
    write_data_url(best.snapshot, root + QStringLiteral("/render.png"));
  }
  if (!images.empty()) write_data_url(images.front(), root + QStringLiteral("/reference.png"));
  return root;
}

}  // namespace

void HouseAiWorker::run(const QString& goal, const QString& image_path,
                        quint64 generation, const QString& base_url,
                        const QString& model, const QString& api_key,
                        const QString& reasoning_effort, int max_rounds,
                        int judge_samples) {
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
  const auto apply_with_progress =
      [this, generation](const sketchcad::house_ai::HouseAiState& state) {
        emit progress(generation,
                      QStringLiteral("Дом: применяю декларацию и рендерю кадр"));
        auto applied = apply_provider_(state);
        emit progress(generation,
                      applied.ok ? QStringLiteral("Дом: кадр готов")
                                 : QStringLiteral("Дом: рендер не удался"));
        return applied;
      };
  sketchcad::house_ai::HouseAiReviewer reviewer(
      provider, goal.toStdString(), images, apply_with_progress, 70,
      std::clamp(max_rounds, 1, 10), std::clamp(judge_samples, 1, 5),
      [this, generation](const std::string& line) {
        emit progress(generation, QString::fromStdString(line));
      },
      [&](std::string content, std::string reasoning) {
        pending_content += QString::fromStdString(content);
        pending_reasoning += QString::fromStdString(reasoning);
        if (token_timer.elapsed() >= 80 ||
            pending_content.size() + pending_reasoning.size() >= 4096)
          flush_tokens();
      });
  emit progress(generation, QStringLiteral("Дом: судейство и доработка"));
  const auto result = reviewer.run();
  flush_tokens();
  emit progress(generation, QStringLiteral("Дом: сохраняю отчёт"));
  QString report_path;
  if (result.ok) report_path = save_review_report(result, images, model);
  if (!result.ok) {
    QString error = result.error.empty()
                        ? QStringLiteral("ai_agent_failed")
                        : QString::fromStdString(result.error);
    emit finished(generation, false, error, QString(), QString(),
                  QString::fromStdString(result.best_text));
    return;
  }
  QString text = QString::fromStdString(result.best_text);
  if (!result.summary.empty())
    text += QStringLiteral("\n\n") + QString::fromStdString(result.summary);
  if (!report_path.isEmpty())
    text += QStringLiteral("\nОтчёт AI: ") + report_path;
  emit finished(generation, true, QString(),
                QString::fromStdString(result.best_state.arguments_json),
                QString::fromStdString(result.best_state.declaration), text);

}
