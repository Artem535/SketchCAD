#include "house/house_ai_worker.h"

#include <QFile>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QUrl>

#include <string>
#include <vector>

#include "house/house_ai_plan.h"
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
      reasoning_effort.toStdString(), false};
  sketchcad::OpenAiCompatibleProvider provider(config, transport);
  sketchcad::ProviderRequest plan_request =
      sketchcad::build_house_plan_request(goal.toStdString(), images);
  plan_request.system_prompt = kPlanStagePrompt;
  const sketchcad::ProviderResponse plan_response =
      provider.complete(plan_request);
  if (!plan_response.error.empty()) {
    emit finished(generation, false,
                  QString::fromStdString(plan_response.error), QString(),
                  QString::fromStdString(plan_response.text));
    return;
  }
  const sketchcad::ProviderToolCall* plan_call = nullptr;
  for (const sketchcad::ProviderToolCall& call : plan_response.calls) {
    if (call.name == sketchcad::kHousePlanTool) {
      plan_call = &call;
      break;
    }
  }
  if (!plan_call) {
    emit finished(generation, false, QStringLiteral("ai_no_tool_call"),
                  QString(), QString::fromStdString(plan_response.text));
    return;
  }
  QJsonParseError plan_error;
  const QJsonDocument plan_doc = QJsonDocument::fromJson(
      QByteArray::fromStdString(plan_call->arguments_json), &plan_error);
  if (plan_error.error != QJsonParseError::NoError || !plan_doc.isObject()) {
    emit finished(generation, false, QStringLiteral("ai_invalid_plan"),
                  QString(), QString::fromStdString(plan_response.text));
    return;
  }
  const QJsonObject plan =
      sketchcad::house_ai::plan_only_json(plan_doc.object());
  if (!plan.contains(QStringLiteral("house_depth")) &&
      !plan.contains(QStringLiteral("floors"))) {
    emit finished(generation, false, QStringLiteral("ai_plan_missing"),
                  QString(), QString::fromStdString(plan_response.text));
    return;
  }

  sketchcad::ProviderToolCall first_call = *plan_call;
  if (first_call.id.empty()) first_call.id = "call_plan_0";
  std::vector<sketchcad::ProviderMessage> history;
  sketchcad::ProviderMessage plan_assistant;
  plan_assistant.role = "assistant";
  plan_assistant.content = plan_response.text;
  plan_assistant.tool_calls = {first_call};
  plan_assistant.reasoning = plan_response.reasoning;
  history.push_back(std::move(plan_assistant));
  sketchcad::ProviderMessage plan_tool;
  plan_tool.role = "tool";
  plan_tool.tool_call_id = first_call.id;
  plan_tool.content = R"({"ok":true})";
  history.push_back(std::move(plan_tool));

  QJsonObject merged = plan;
  QString last_text = QString::fromStdString(plan_response.text);
  for (int step = 0; step < 6; ++step) {
    const QJsonDocument merged_doc(merged);
    const std::string plan_json =
        merged_doc.toJson(QJsonDocument::Compact).toStdString();
    const QString plan_image =
        sketchcad::house_ai::plan_image_data_url(merged, 768);
    if (plan_image.isEmpty()) {
      emit finished(generation, false, QStringLiteral("ai_plan_render_failed"),
                    QString(), last_text);
      return;
    }
    std::vector<std::string> request_images = images;
    request_images.push_back(plan_image.toStdString());
    std::vector<std::string> feedback{
        "Current plan JSON: " + plan_json,
        "Add missing details for the house. The plan image is authoritative."};
    sketchcad::ProviderRequest details_request{
        goal.toStdString(), "{}",
        sketchcad::house_ai::details_tool_schema_json(), feedback, history,
        request_images};
    details_request.system_prompt = kDetailsStagePrompt;
    const sketchcad::ProviderResponse response =
        provider.complete(details_request);
    if (!response.error.empty()) {
      emit finished(generation, false,
                    QString::fromStdString(response.error), QString(),
                    last_text);
      return;
    }
    if (!response.text.empty()) last_text = QString::fromStdString(response.text);
    if (response.calls.empty()) break;

    sketchcad::ProviderMessage assistant;
    assistant.role = "assistant";
    assistant.content = response.text;
    assistant.reasoning = response.reasoning;
    assistant.tool_calls = response.calls;
    for (std::size_t i = 0; i < assistant.tool_calls.size(); ++i) {
      if (assistant.tool_calls[i].id.empty())
        assistant.tool_calls[i].id =
            "call_step_" + std::to_string(step) + "_" + std::to_string(i);
    }
    history.push_back(assistant);
    bool applied = false;
    for (const sketchcad::ProviderToolCall& call : response.calls) {
      sketchcad::ProviderMessage tool;
      tool.role = "tool";
      tool.tool_call_id = call.id;
      if (call.name != sketchcad::kHousePlanTool &&
          call.name != sketchcad::house_ai::kHousePlanObjectTool) {
        tool.content = R"({"ok":false,"error":"unknown_tool"})";
      } else {
        QJsonParseError detail_error;
        const QJsonDocument detail_doc = QJsonDocument::fromJson(
            QByteArray::fromStdString(call.arguments_json), &detail_error);
        if (detail_error.error != QJsonParseError::NoError ||
            !detail_doc.isObject()) {
          tool.content = R"({"ok":false,"error":"invalid_detail_json"})";
        } else if (call.name == sketchcad::house_ai::kHousePlanObjectTool) {
          const QJsonObject object = detail_doc.object();
          if (!object.contains(QStringLiteral("type_id")) ||
              !object.contains(QStringLiteral("wall"))) {
            tool.content = R"({"ok":false,"error":"invalid_plan_object"})";
          } else {
            QJsonArray objects =
                merged.value(QStringLiteral("plan_objects")).toArray();
            objects.append(object);
            merged.insert(QStringLiteral("plan_objects"), objects);
            tool.content = R"({"ok":true})";
            applied = true;
          }
        } else {
          merged = sketchcad::house_ai::merge_detail_json(
              merged, detail_doc.object());
          tool.content = R"({"ok":true})";
          applied = true;
        }
      }
      history.push_back(std::move(tool));
    }
    if (!applied && step + 1 == 6) break;
  }

  const QJsonDocument final_doc(merged);
  emit finished(generation, true, QString(),
                QString::fromUtf8(final_doc.toJson(QJsonDocument::Compact)),
                last_text);

}
