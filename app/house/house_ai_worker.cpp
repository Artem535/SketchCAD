#include "house/house_ai_worker.h"

#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QUrl>

#include <string>
#include <vector>

#include "qt_http_transport.h"
#include "sketchcad/house_plan.h"
#include "sketchcad/openai_provider.h"

void HouseAiWorker::run(const QString& goal, const QString& image_path,
                        quint64 generation, const QString& base_url,
                        const QString& model, const QString& api_key,
                        const QString& reasoning_effort) {
  if (api_key.isEmpty()) {
    emit finished(generation, false,
                  QStringLiteral("AI key is not configured. Open settings to "
                                 "enter the key."),
                  QString(), QString());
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
                    QString());
      return;
    }
    if (file.size() > 8 * 1024 * 1024) {
      emit finished(generation, false,
                    QStringLiteral("Attached image is larger than 8 MiB"),
                    QString(), QString());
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
                    QString(), QString());
      return;
    }
    QImageReader reader(local_path);
    if (!reader.canRead()) {
      emit finished(generation, false,
                    QStringLiteral("The attached file is not a readable image"),
                    QString(), QString());
      return;
    }
    const QByteArray bytes = file.readAll();
    images.push_back(("data:" + mime.toStdString() + ";base64," +
                      bytes.toBase64().toStdString()));
  }

  QtHttpTransport transport;
  const sketchcad::OpenAiCompatibleConfig config{
      api_key.toStdString(), model.toStdString(), base_url.toStdString(),
      reasoning_effort.toStdString(), false};
  sketchcad::OpenAiCompatibleProvider provider(config, transport);
  const sketchcad::ProviderRequest request = sketchcad::build_house_plan_request(
      goal.toStdString(), images);
  const sketchcad::ProviderResponse response = provider.complete(request);
  const QString text = QString::fromStdString(response.text);
  if (!response.error.empty()) {
    emit finished(generation, false, QString::fromStdString(response.error),
                  QString(), text);
    return;
  }
  for (const sketchcad::ProviderToolCall& call : response.calls) {
    if (call.name == sketchcad::kHousePlanTool) {
      emit finished(generation, true, QString(),
                    QString::fromStdString(call.arguments_json), text);
      return;
    }
  }
  emit finished(generation, false, QStringLiteral("ai_no_tool_call"),
                QString(), text);
}
