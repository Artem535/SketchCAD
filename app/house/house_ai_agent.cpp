#include "house/house_ai_agent.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QString>

#include <utility>

#include "house/house_ai_plan.h"
#include "sketchcad/house_plan.h"

namespace sketchcad::house_ai {
namespace {

constexpr const char* kPlanStagePrompt =
    "You are in stage 1 of a plan-first house workflow. Build only the house "
    "plan: storey dimensions, wall layout, and roof form. Use floors[].walls "
    "for a non-rectangular outer outline when needed. Do not include "
    "openings, terrace, plinth, accent, colours, finishes, gutters, chimney, "
    "or assumptions yet; they will be requested after the plan image is shown "
    "to you. Call set_facade_parameters exactly once with the plan fields "
    "only.";
constexpr const char* kDetailsStagePrompt =
    "You are in stage 2 of a plan-first house workflow. The plan geometry is "
    "fixed and was rendered as the attached top-down plan image. Add the "
    "missing details step by step: openings, doors/windows, terrace, plinth, "
    "accent, colours, finishes, gutters, chimney, and explicit assumptions. "
    "Call set_facade_parameters with only detail fields; do not change the "
    "wall plan, dimensions, or roof geometry. To add a typed library object "
    "call place_house_object with type_id, wall (-1 for floor/site), and the "
    "placement fields. After each call the app applies the details and sends "
    "an updated plan image. When the house is complete, answer DONE without "
    "calling a tool.";

void report(const sketchcad::AgentProgress& progress, int step,
            const std::string& tool, const std::string& arguments, bool ok,
            const std::string& error = {}) {
  if (!progress) return;
  sketchcad::AgentStep update;
  update.step = step;
  update.tool = tool;
  update.arguments = arguments;
  update.ok = ok;
  update.error = error;
  progress(update);
}

void fail(HouseAiAgentResult& result, const std::string& error,
          const std::string& text = {}) {
  result.ok = false;
  result.done = false;
  result.text = text;
  result.errors.push_back(error);
}

}  // namespace

HouseAiAgent::HouseAiAgent(sketchcad::AiProvider& provider, std::string goal,
                           std::vector<std::string> images,
                           sketchcad::AgentProgress progress,
                           TokenCallback token_callback)
    : provider_(provider),
      goal_(std::move(goal)),
      images_(std::move(images)),
      progress_(std::move(progress)),
      token_callback_(std::move(token_callback)) {}

HouseAiAgentResult HouseAiAgent::run(int max_detail_steps) {
  HouseAiAgentResult result;
  max_detail_steps = std::max(1, max_detail_steps);

  report(progress_, 0, "plan", "stage 1: build plan", true);
  sketchcad::ProviderRequest plan_request =
      sketchcad::build_house_plan_request(goal_, images_);
  plan_request.system_prompt = kPlanStagePrompt;
  if (token_callback_) {
    plan_request.stream_callback = [this](const sketchcad::ProviderStreamEvent& event) {
      token_callback_(event.content, event.reasoning);
    };
  }
  const sketchcad::ProviderResponse plan_response =
      provider_.complete(plan_request);
  result.steps = 1;
  result.text = plan_response.text;
  if (!plan_response.error.empty()) {
    fail(result, plan_response.error, plan_response.text);
    return result;
  }
  const sketchcad::ProviderToolCall* plan_call = nullptr;
  for (const sketchcad::ProviderToolCall& call : plan_response.calls) {
    if (call.name == sketchcad::kHousePlanTool) {
      plan_call = &call;
      break;
    }
  }
  if (!plan_call) {
    fail(result, "ai_no_tool_call", plan_response.text);
    return result;
  }
  QJsonParseError plan_error;
  const QJsonDocument plan_doc = QJsonDocument::fromJson(
      QByteArray::fromStdString(plan_call->arguments_json), &plan_error);
  if (plan_error.error != QJsonParseError::NoError || !plan_doc.isObject()) {
    fail(result, "ai_invalid_plan", plan_response.text);
    return result;
  }
  const QJsonObject plan = plan_only_json(plan_doc.object());
  if (!plan.contains(QStringLiteral("house_depth")) &&
      !plan.contains(QStringLiteral("floors"))) {
    fail(result, "ai_plan_missing", plan_response.text);
    return result;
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
  std::string last_text = plan_response.text;
  result.done = false;
  for (int step = 0; step < max_detail_steps; ++step) {
    const std::string plan_json =
        QJsonDocument(merged).toJson(QJsonDocument::Compact).toStdString();
    const QString plan_image = plan_image_data_url(merged, 768);
    const std::optional<std::string> snapshot =
        snapshot_provider_ ? snapshot_provider_(plan_json) : std::nullopt;
    if (plan_image.isEmpty()) {
      fail(result, "ai_plan_render_failed", last_text);
      return result;
    }
    std::vector<std::string> request_images = images_;
    request_images.push_back(plan_image.toStdString());
    if (snapshot && !snapshot->empty()) request_images.push_back(*snapshot);
    std::vector<std::string> feedback{
        "Current plan JSON: " + plan_json,
        "Add missing details for the house. The plan image is authoritative."};
    sketchcad::ProviderRequest details_request{
        goal_, "{}", details_tool_schema_json(), feedback, history,
        request_images};
    details_request.system_prompt = kDetailsStagePrompt;
    if (token_callback_) {
      details_request.stream_callback = [this](
          const sketchcad::ProviderStreamEvent& event) {
        token_callback_(event.content, event.reasoning);
      };
    }
    const sketchcad::ProviderResponse response =
        provider_.complete(details_request);
    ++result.steps;
    if (!response.text.empty()) last_text = response.text;
    result.text = last_text;
    if (!response.error.empty()) {
      fail(result, response.error, last_text);
      return result;
    }
    if (response.calls.empty()) {
      result.ok = true;
      result.done = true;
      break;
    }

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
      bool step_ok = false;
      if (call.name != sketchcad::kHousePlanTool &&
          call.name != kHousePlanObjectTool) {
        tool.content = R"({"ok":false,"error":"unknown_tool"})";
      } else {
        QJsonParseError detail_error;
        const QJsonDocument detail_doc = QJsonDocument::fromJson(
            QByteArray::fromStdString(call.arguments_json), &detail_error);
        if (detail_error.error != QJsonParseError::NoError ||
            !detail_doc.isObject()) {
          tool.content = R"({"ok":false,"error":"invalid_detail_json"})";
        } else if (call.name == kHousePlanObjectTool) {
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
            step_ok = true;
            applied = true;
          }
        } else {
          merged = merge_detail_json(merged, detail_doc.object());
          tool.content = R"({"ok":true})";
          step_ok = true;
          applied = true;
        }
      }
      report(progress_, step + 1, call.name, call.arguments_json, step_ok,
             step_ok ? std::string{} : "tool failed");
      history.push_back(std::move(tool));
    }
    if (!applied && step + 1 == max_detail_steps) break;
    if (step + 1 == max_detail_steps) {
      result.ok = true;
      result.done = true;
    }
  }

  result.arguments_json =
      QJsonDocument(merged).toJson(QJsonDocument::Compact).toStdString();
  if (result.steps == 1) {
    result.ok = false;
    result.errors.push_back("ai_no_detail_step");
  } else if (!result.done) {
    result.ok = true;
    result.done = true;
  }
  return result;
}

}  // namespace sketchcad::house_ai
