#include "house/house_ai_agent.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QString>

#include <utility>

#include "house/house_ai_plan.h"
#include "sketchcad/house_declarative.h"
#include "sketchcad/house_object_library.h"
#include "sketchcad/house_plan.h"
#include "sketchcad/script_model.h"
#include "sketchcad/script_rebuild.h"

namespace sketchcad::house_ai {
namespace {

constexpr const char* kPlanStagePrompt =
    "You are in stage 1 of a plan-first house workflow. Build only the house "
    "plan: storey dimensions, wall layout, and roof form. Use floors[].walls "
    "for a non-rectangular outer outline when needed. Do not include "
    "openings, terrace, plinth, accent, colours, finishes, gutters, chimney, "
    "or assumptions yet; they will be requested after the plan image is shown "
    "to you. Call set_facade_parameters exactly once with the plan fields "
    "only, or choose set_house_declaration with a complete declaration. ";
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
    "calling a tool. You may instead call set_house_declaration to replace the "
    "whole house with a complete declaration; a compile error is returned as "
    "feedback.";

constexpr const char* kDeclarationPrompt =
    "Alternatively call set_house_declaration exactly once with "
    "{\"declaration\":\"<complete house-decl text>\"}. This is a complete "
    "replacement house, not a patch. Use it when the user asks for a "
    "declarative/script house or when the whole house is simpler to state "
    "directly. house-decl is line-based: house \"name\"; units mm; "
    "footprint W D; walls height H thickness T finish plaster; "
    "roof gable ridge x|y rise R overhang OH center C thickness T; "
    "gable left|right|front|back; window side offset width height sill "
    "columns C rows R layers L; carport left width depth centerY columns; "
    "colors wall #rrggbb roof #rrggbb trim #rrggbb panel #rrggbb plinth "
    "#rrggbb; plinth H; gutters; chimney x y width depth height capWidth "
    "capHeight; view iso|iso_left. Example: house \"simple\"\nunits mm\n"
    "footprint 9000 10000\nwalls height 5600 thickness 250 finish plaster\n"
    "roof gable ridge x rise 2600 overhang 500 center 0 thickness 180\n"
    "gable left\ngable right\n. Do not call other tools together with "
    "set_house_declaration.";

constexpr const char* kScriptObjectPrompt =
    "To add one custom house object, call place_house_script_object with "
    "{\"script\":\"<OpenSCAD-subset script>\",\"placement\":\"floor\","
    "\"x\":...,\"y\":...,\"width\":...,\"depth\":...,\"height\":...,"
    "\"sill\":...} for floor/site placement, or {\"script\":...,"
    "\"placement\":\"wall\",\"wall\":0,\"offset\":...,\"width\":...,"
    "\"height\":...,\"sill\":...} for wall placement. The script must "
    "produce one or more solids (all become one compound object) and is "
    "scaled to the given width/depth/height (wall: width/height); use it for "
    "custom geometry, not for catalog "
    "windows/doors. The script language is the same OpenSCAD subset used in "
    "the Part editor.";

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
  plan_request.tool_schema_json = house_plan_tool_schema_json();
  plan_request.system_prompt =
      std::string(kPlanStagePrompt) + "\n" + kDeclarationPrompt;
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
  const sketchcad::ProviderToolCall* declaration_call = nullptr;
  for (const sketchcad::ProviderToolCall& call : plan_response.calls) {
    if (call.name == kHouseDeclarationTool) {
      declaration_call = &call;
    } else if (call.name == sketchcad::kHousePlanTool) {
      plan_call = &call;
    }
  }
  if (declaration_call) {
    QJsonParseError declaration_error;
    const QJsonDocument declaration_doc = QJsonDocument::fromJson(
        QByteArray::fromStdString(declaration_call->arguments_json),
        &declaration_error);
    const QString declaration =
        declaration_error.error == QJsonParseError::NoError &&
                declaration_doc.isObject()
            ? declaration_doc.object().value(QStringLiteral("declaration")).toString()
            : QString();
    if (declaration.trimmed().isEmpty()) {
      fail(result, "ai_invalid_house_declaration", plan_response.text);
      return result;
    }
    const auto compiled =
        sketchcad::compile_house_declaration(declaration.toStdString());
    if (!compiled.ok) {
      fail(result, "ai_invalid_house_declaration: " + compiled.error,
           plan_response.text);
      return result;
    }
    result.ok = true;
    result.done = true;
    result.declaration = declaration.toStdString();
    result.text = plan_response.text;
    result.steps = 1;
    result.arguments_json.clear();
    return result;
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
    details_request.system_prompt =
        std::string(kDetailsStagePrompt) + "\n" + kDeclarationPrompt + "\n" +
        kScriptObjectPrompt;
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
          call.name != kHousePlanObjectTool &&
          call.name != kHouseDeclarationTool &&
          call.name != kHouseScriptObjectTool) {
        tool.content = R"({"ok":false,"error":"unknown_tool"})";
      } else if (call.name == kHouseScriptObjectTool) {
        QJsonParseError script_error;
        const QJsonDocument script_doc = QJsonDocument::fromJson(
            QByteArray::fromStdString(call.arguments_json), &script_error);
        const QJsonObject script_object =
            script_error.error == QJsonParseError::NoError &&
                    script_doc.isObject()
                ? script_doc.object()
                : QJsonObject{};
        const QString script =
            script_object.value(QStringLiteral("script")).toString();
        const QString placement =
            script_object.value(QStringLiteral("placement")).toString();
        const bool wall_placement =
            placement == QStringLiteral("wall") ||
            (placement.isEmpty() &&
             script_object.value(QStringLiteral("wall")).isDouble());
        const bool floor_placement =
            placement == QStringLiteral("floor") ||
            (placement.isEmpty() &&
             !script_object.value(QStringLiteral("wall")).isDouble());
        const bool valid_placement =
            (floor_placement &&
             script_object.value(QStringLiteral("x")).isDouble() &&
             script_object.value(QStringLiteral("y")).isDouble() &&
             script_object.value(QStringLiteral("width")).toDouble() > 0.0 &&
             script_object.value(QStringLiteral("depth")).toDouble() > 0.0 &&
             script_object.value(QStringLiteral("height")).toDouble() > 0.0) ||
            (wall_placement &&
             script_object.value(QStringLiteral("wall")).isDouble() &&
             script_object.value(QStringLiteral("wall")).toInt() >= 0 &&
             script_object.value(QStringLiteral("offset")).isDouble() &&
             script_object.value(QStringLiteral("offset")).toDouble() >= 0.0 &&
             script_object.value(QStringLiteral("width")).toDouble() > 0.0 &&
             script_object.value(QStringLiteral("height")).toDouble() > 0.0);
        if (script.trimmed().isEmpty() || !valid_placement) {
          tool.content =
              R"({"ok":false,"error":"invalid_script_object_placement"})";
        } else {
          bool script_ok = false;
          std::string script_message = "script did not build";
          const auto parsed = sketchcad::parse_script(script.toStdString());
          if (const auto* failure =
                  std::get_if<sketchcad::ScriptFailure>(&parsed)) {
            script_message = failure->message;
          } else {
            const auto built = sketchcad::build_script_model(
                std::get<sketchcad::ScriptProgram>(parsed));
            if (const auto* failure =
                    std::get_if<sketchcad::ScriptFailure>(&built)) {
              script_message = failure->message;
            } else if (std::get<sketchcad::ScriptBuild>(built).solids.empty()) {
              script_message = "script produced no solids";
            } else {
              script_ok = true;
            }
          }
          if (!script_ok) {
            QJsonObject error{{QStringLiteral("ok"), false},
                              {QStringLiteral("error"),
                               QStringLiteral("script_object_invalid")},
                              {QStringLiteral("message"),
                               QString::fromStdString(script_message)}};
            tool.content = QJsonDocument(error)
                               .toJson(QJsonDocument::Compact)
                               .toStdString();
          } else {
            QJsonObject object = script_object;
            object.remove(QStringLiteral("placement"));
            object.insert(QStringLiteral("type_id"),
                          wall_placement ? QStringLiteral("script_wall_object")
                                         : QStringLiteral("script_object"));
            if (wall_placement) {
              object.remove(QStringLiteral("x"));
              object.remove(QStringLiteral("y"));
              object.remove(QStringLiteral("depth"));
            } else {
              object.insert(QStringLiteral("wall"), -1);
            }
            if (!object.contains(QStringLiteral("sill")))
              object.insert(QStringLiteral("sill"), 0.0);
            QJsonArray objects =
                merged.value(QStringLiteral("plan_objects")).toArray();
            objects.append(object);
            merged.insert(QStringLiteral("plan_objects"), objects);
            QJsonObject ok{{QStringLiteral("ok"), true}};
            tool.content = QJsonDocument(ok).toJson(QJsonDocument::Compact)
                               .toStdString();
            step_ok = true;
            applied = true;
          }
        }
      } else if (call.name == kHouseDeclarationTool) {
        QJsonParseError declaration_error;
        const QJsonDocument declaration_doc = QJsonDocument::fromJson(
            QByteArray::fromStdString(call.arguments_json),
            &declaration_error);
        const QString declaration =
            declaration_error.error == QJsonParseError::NoError &&
                    declaration_doc.isObject()
                ? declaration_doc.object()
                      .value(QStringLiteral("declaration"))
                      .toString()
                : QString();
        if (declaration.trimmed().isEmpty()) {
          tool.content =
              R"({"ok":false,"error":"invalid_house_declaration"})";
        } else {
          const auto compiled =
              sketchcad::compile_house_declaration(declaration.toStdString());
          if (!compiled.ok) {
            QJsonObject error{{QStringLiteral("ok"), false},
                              {QStringLiteral("error"),
                               QStringLiteral("house_declaration_compile_failed")},
                              {QStringLiteral("message"),
                               QString::fromStdString(compiled.error)}};
            tool.content = QJsonDocument(error)
                               .toJson(QJsonDocument::Compact)
                               .toStdString();
          } else {
            QJsonObject ok{{QStringLiteral("ok"), true}};
            tool.content = QJsonDocument(ok).toJson(QJsonDocument::Compact).toStdString();
            report(progress_, step + 1, call.name, call.arguments_json, true);
            result.ok = true;
            result.done = true;
            result.declaration = declaration.toStdString();
            result.arguments_json.clear();
            result.text = last_text;
            return result;
          }
        }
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
