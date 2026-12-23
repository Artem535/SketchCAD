#include "sketchcad/agent_coordinator.h"

#include <algorithm>
#include <optional>
#include <string>
#include <utility>

#include <rfl/json.hpp>

namespace sketchcad {
namespace coordinator_wire {

struct WorkspaceOpenArgs {
  std::string workspace;
};
struct DelegateArgs {
  std::string goal;
};
struct MaterialsArgs {
  std::string slot;
  std::string material_id;
};
struct PhotoRenderArgs {
  std::optional<int> width;
  std::optional<int> height;
  std::optional<int> samples;
};
struct CoordinatorToolResult {
  bool ok = false;
  std::string summary;
  std::string error;
  bool preview_pending = false;
};

}  // namespace coordinator_wire

namespace {

using coordinator_wire::CoordinatorToolResult;
using coordinator_wire::DelegateArgs;
using coordinator_wire::MaterialsArgs;
using coordinator_wire::PhotoRenderArgs;
using coordinator_wire::WorkspaceOpenArgs;

std::string tool_result_json(const CoordinatorToolResult& result) {
  return rfl::json::write(result);
}

CoordinatorToolResult failure(const std::string& error) {
  CoordinatorToolResult result;
  result.error = error;
  return result;
}

}  // namespace

std::string AgentCoordinator::system_prompt() {
  return "You are the SketchCAD coordinator. You do not design geometry "
         "directly and you do not receive the low-level house or part "
         "tools. Use workspace_open to switch tabs when needed. Use "
         "house_delegate for a house, facade, material, photo brief or "
         "scene task, part_delegate for a sketch or solid part task, and "
         "materials_assign for a material slot assignment, and photo_render "
         "for the final photograph. "
         "Give the delegate a self-contained goal. Keep house and part "
         "work in separate delegated tasks; do not combine their "
         "instructions in one tool call. Delegate one task at a time and "
         "wait for its result before deciding the next step. If a house "
         "already matches the reference, do not ask the house agent to "
         "rebuild it; ask only for the named repair and preserve correct "
         "fields. Do not include the final photograph in a house_delegate "
         "goal; call photo_render separately after the house is accepted. "
         "Only when the enclosed house walls themselves form a U/L/composite "
         "plan, tell the house delegate to use house-decl with footprint "
         "polygon/roof_segment. An attached open carport, porch or terrace is "
         "not a polygon plan: keep the rectangle and use the carport/porch "
         "commands. When the reference shows the main gable continuing over "
         "an attached carport, tell the house delegate to use the carport "
         "continuation (no separate). If a delegate fails, pass its error into "
         "a "
         "focused repair request and retry before giving up. If the user only "
         "wants to navigate, "
         "call workspace_open. If no tool is needed, answer briefly. Never "
         "claim that a part preview was applied: the user must press Apply. "
         "After a delegate result, summarize what happened and name any "
         "unresolved error.";
}

std::string AgentCoordinator::tool_schema_json() {
  return "{\"tools\":["
         "{\"name\":\"workspace_open\",\"parameters\":{\"type\":\"object\","
         "\"properties\":{\"workspace\":{\"type\":\"string\",\"enum\":"
         "[\"sketch\",\"house\",\"part\",\"render\"]}},\"required\":"
         "[\"workspace\"],\"additionalProperties\":false}},"
         "{\"name\":\"house_delegate\",\"parameters\":{\"type\":\"object\","
         "\"properties\":{\"goal\":{\"type\":\"string\"}},\"required\":"
         "[\"goal\"],\"additionalProperties\":false}},"
         "{\"name\":\"part_delegate\",\"parameters\":{\"type\":\"object\","
         "\"properties\":{\"goal\":{\"type\":\"string\"}},\"required\":"
         "[\"goal\"],\"additionalProperties\":false}},"
         "{\"name\":\"materials_assign\",\"parameters\":{\"type\":\"object\","
         "\"properties\":{\"slot\":{\"type\":\"string\"},"
         "\"material_id\":{\"type\":\"string\"}},\"required\":"
         "[\"slot\",\"material_id\"],\"additionalProperties\":false}},"
         "{\"name\":\"photo_render\",\"parameters\":{\"type\":\"object\","
         "\"properties\":{\"width\":{\"type\":\"integer\"},"
         "\"height\":{\"type\":\"integer\"},"
         "\"samples\":{\"type\":\"integer\"}}}}]}";
}

AgentCoordinator::AgentCoordinator(
    AiProvider& provider, std::string goal, std::vector<std::string> images,
    CoordinatorWorkspaceFn workspace, CoordinatorDelegateFn house,
    CoordinatorDelegateFn part, CoordinatorObservationFn observation,
    AgentProgress progress)
    : provider_(provider),
      goal_(std::move(goal)),
      images_(std::move(images)),
      workspace_(std::move(workspace)),
      house_(std::move(house)),
      part_(std::move(part)),
      observation_(std::move(observation)),
      progress_(std::move(progress)) {}

CoordinatorResult AgentCoordinator::run(int max_steps) {
  CoordinatorResult result;
  max_steps = std::max(1, max_steps);
  std::vector<ProviderMessage> history = history_;
  std::vector<std::string> feedback;
  std::string workspace = "unknown";
  bool completed = false;
  bool unresolved_failure = false;

  for (int step = 0; step < max_steps; ++step) {
    std::string observation =
        observation_ ? observation_() : "{\"workspace\":\"" + workspace + "\"}";
    ProviderRequest request{goal_, observation, tool_schema_json(), feedback,
                            history, images_};
    request.system_prompt = system_prompt();
    if (progress_) {
      AgentStep update;
      update.step = step;
      update.tool = "coordinator";
      update.name = unresolved_failure ? "repair" : "thinking";
      update.ok = true;
      progress_(update);
    }
    if (token_callback_) {
      request.stream_callback = [this](const ProviderStreamEvent& event) {
        token_callback_(event.content, event.reasoning);
      };
    }
    ProviderResponse response = provider_.complete(request);
    ++result.steps;
    if (!response.text.empty()) {
      if (!result.text.empty()) result.text += "\n\n";
      result.text += response.text;
    }
    if (!response.error.empty()) {
      result.errors.push_back(response.error);
      break;
    }

    std::vector<ProviderToolCall> calls = response.calls;
    for (std::size_t i = 0; i < calls.size(); ++i) {
      if (calls[i].id.empty())
        calls[i].id = "coordinator_" + std::to_string(step) + "_" +
                      std::to_string(i);
    }
    ProviderMessage assistant;
    assistant.role = "assistant";
    assistant.content = response.text;
    assistant.reasoning = response.reasoning;
    assistant.tool_calls = calls;
    history.push_back(std::move(assistant));

    if (calls.empty()) {
      if (response.text.empty()) {
        result.errors.push_back("ai_no_tool_call");
        break;
      }
      completed = true;
      break;
    }

    for (const ProviderToolCall& call : calls) {
      CoordinatorToolResult tool_result;
      bool known = true;
      if (call.name == "workspace_open") {
        const auto args = rfl::json::read<WorkspaceOpenArgs>(call.arguments_json);
        if (!args) {
          tool_result = failure("invalid workspace_open arguments");
        } else {
          const std::string& target = args->workspace;
          if (target != "sketch" && target != "house" && target != "part" &&
              target != "render") {
            tool_result = failure("unknown workspace: " + target);
          } else if (workspace_ && !workspace_(target, &tool_result.error)) {
            if (tool_result.error.empty())
              tool_result.error = "workspace switch failed";
          } else {
            workspace = target;
            tool_result.ok = true;
            tool_result.summary = "workspace opened: " + target;
          }
        }
      } else if (call.name == "photo_render") {
        const auto args = rfl::json::read<PhotoRenderArgs>(call.arguments_json);
        if (!args) {
          tool_result = failure("invalid photo_render arguments");
        } else if (!photo_) {
          tool_result = failure("photo renderer is unavailable");
        } else {
          const int width = args->width.value_or(960);
          const int height = args->height.value_or(540);
          const int samples = args->samples.value_or(1024);
          if (width < 320 || width > 4096 || height < 320 || height > 4096 ||
              samples < 1 || samples > 8192) {
            tool_result = failure("invalid photo_render quality");
          } else if (!photo_(width, height, samples, &tool_result.error)) {
            if (tool_result.error.empty())
              tool_result.error = "photo render failed";
          } else {
            tool_result.ok = true;
            tool_result.summary = "final photo rendered";
          }
        }
      } else if (call.name == "materials_assign") {
        const auto args = rfl::json::read<MaterialsArgs>(call.arguments_json);
        if (!args || args->slot.empty() || args->material_id.empty()) {
          tool_result = failure("invalid materials_assign arguments");
        } else if (!materials_) {
          tool_result = failure("materials are unavailable");
        } else if (!materials_(args->slot, args->material_id,
                               &tool_result.error)) {
          if (tool_result.error.empty())
            tool_result.error = "material assignment failed";
        } else {
          tool_result.ok = true;
          tool_result.summary =
              "assigned " + args->material_id + " to " + args->slot;
        }
      } else if (call.name == "house_delegate" ||
                 call.name == "part_delegate") {
        const auto args = rfl::json::read<DelegateArgs>(call.arguments_json);
        if (!args || args->goal.empty()) {
          tool_result = failure("invalid delegate arguments");
        } else {
          const CoordinatorDelegateResult delegated =
              call.name == "house_delegate" ? house_(args->goal, images_)
                                            : part_(args->goal, images_);
          tool_result.ok = delegated.ok;
          tool_result.preview_pending = delegated.preview_pending;
          tool_result.summary = delegated.summary;
          tool_result.error = delegated.error;
          if (!delegated.error.empty()) result.errors.push_back(delegated.error);
        }
      } else {
        known = false;
        tool_result = failure("undeclared tool: " + call.name);
        result.errors.push_back("undeclared tool: " + call.name);
      }

      if (progress_) {
        AgentStep update;
        update.step = step;
        update.tool = call.name;
        update.name = call.name;
        update.arguments = call.arguments_json;
        update.ok = tool_result.ok;
        update.error = tool_result.error;
        progress_(update);
      }

      ProviderMessage tool;
      tool.role = "tool";
      tool.tool_call_id = call.id;
      tool.content = tool_result_json(tool_result);
      history.push_back(std::move(tool));

      if (!known || !tool_result.ok) {
        unresolved_failure = true;
        feedback.push_back(tool_result.error.empty() ? "delegate failed"
                                                       : tool_result.error);
      } else {
        unresolved_failure = false;
        feedback.clear();
      }
    }
  }

  result.ok = completed && !unresolved_failure;
  result.done = completed;
  if (!completed) {
    result.step_limit_reached = true;
    if (result.errors.empty()) result.errors.push_back("coordinator_step_limit");
  }
  return result;
}

}  // namespace sketchcad
