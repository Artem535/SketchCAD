#include "sketchcad/agent_coordinator.h"

#include <gtest/gtest.h>

#include <string>
#include <utility>
#include <vector>

namespace sketchcad {
namespace {

class ScriptedProvider final : public AiProvider {
 public:
  explicit ScriptedProvider(std::vector<ProviderResponse> responses)
      : responses_(std::move(responses)) {}
  ProviderResponse complete(const ProviderRequest& request) override {
    requests.push_back(request);
    if (responses_.empty()) return {};
    auto response = std::move(responses_.front());
    responses_.erase(responses_.begin());
    return response;
  }
  std::vector<ProviderRequest> requests;

 private:
  std::vector<ProviderResponse> responses_;
};

ProviderResponse delegate_response(const std::string& name,
                                   const std::string& goal) {
  ProviderResponse response;
  response.calls = {{name, "{\"goal\":\"" + goal + "\"}"}};
  return response;
}

ProviderResponse final_response(const std::string& text) {
  ProviderResponse response;
  response.done = true;
  response.text = text;
  return response;
}

TEST(AgentCoordinatorTest, DeclaresOnlyHighLevelTools) {
  const std::string schema = AgentCoordinator::tool_schema_json();
  EXPECT_NE(schema.find("workspace_open"), std::string::npos);
  EXPECT_NE(schema.find("house_delegate"), std::string::npos);
  EXPECT_NE(schema.find("part_delegate"), std::string::npos);
  EXPECT_NE(schema.find("materials_assign"), std::string::npos);
  EXPECT_NE(schema.find("photo_render"), std::string::npos);
  EXPECT_EQ(schema.find("set_facade_parameters"), std::string::npos);
  EXPECT_EQ(schema.find("set_house_declaration"), std::string::npos);
  EXPECT_EQ(schema.find("sketch_create"), std::string::npos);
  EXPECT_EQ(schema.find("feature_extrude"), std::string::npos);
}


TEST(AgentCoordinatorTest, StepLimitReportsExplicitError) {
  ProviderResponse call;
  call.calls = {{"workspace_open", "{\"workspace\":\"house\"}"}};
  ScriptedProvider provider({call, call, call});
  AgentCoordinator coordinator(
      provider, "build a house", {},
      [](const std::string&, std::string*) { return true; },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      });
  const CoordinatorResult result = coordinator.run(2);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(result.step_limit_reached);
  ASSERT_FALSE(result.errors.empty());
  EXPECT_EQ(result.errors.front(), "coordinator_step_limit");
}
TEST(AgentCoordinatorTest, DelegatesHouseRequestAndReportsResult) {
  ScriptedProvider provider({delegate_response("house_delegate", "build house"),
                             final_response("House is ready")});
  std::vector<std::string> delegated;
  CoordinatorDelegateResult house_result;
  house_result.ok = true;
  house_result.summary = "house applied";
  CoordinatorResult result = AgentCoordinator(
      provider, "build a house", {"reference-image"},
      [](const std::string&, std::string*) { return true; },
      [&](const std::string& goal, const std::vector<std::string>&) {
        delegated.push_back("house:" + goal);
        return house_result;
      },
      [&](const std::string& goal, const std::vector<std::string>&) {
        delegated.push_back("part:" + goal);
        return CoordinatorDelegateResult{true, false, "part applied", {}};
      }).run();
  EXPECT_TRUE(result.ok);
  ASSERT_EQ(delegated.size(), 1u);
  EXPECT_EQ(delegated[0], "house:build house");
  EXPECT_EQ(result.text, "House is ready");
  ASSERT_GE(provider.requests.size(), 2u);
  EXPECT_NE(provider.requests[0].system_prompt.find("coordinator"),
            std::string::npos);
  EXPECT_NE(provider.requests[0].system_prompt.find(
                "An attached open carport, porch or terrace is not a polygon "
                "plan"),
            std::string::npos);
  EXPECT_NE(provider.requests[0].system_prompt.find(
                "carport continuation (no separate)"),
            std::string::npos);
  bool found_result = false;
  for (const auto& message : provider.requests[1].history) {
    if (message.role == "tool" &&
        message.content.find("house applied") != std::string::npos)
      found_result = true;
  }
  EXPECT_TRUE(found_result);
}

TEST(AgentCoordinatorTest, PassesImagesToDelegate) {
  ScriptedProvider provider({delegate_response("part_delegate", "make bracket"),
                             final_response("Bracket ready")});
  std::vector<std::string> received;
  AgentCoordinator(
      provider, "make a bracket", {"image-a", "image-b"},
      [](const std::string&, std::string*) { return true; },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      },
      [&](const std::string&, const std::vector<std::string>& images) {
        received = images;
        return CoordinatorDelegateResult{true, false, "preview ready", {}};
      }).run();
  EXPECT_EQ(received, (std::vector<std::string>{"image-a", "image-b"}));
}

TEST(AgentCoordinatorTest, OpensWorkspaceBeforeDelegating) {
  ProviderResponse calls;
  calls.calls = {{"workspace_open", "{\"workspace\":\"part\"}"},
                 {"part_delegate", "{\"goal\":\"make bracket\"}"}};
  ScriptedProvider provider({calls, final_response("Done")});
  std::vector<std::string> order;
  AgentCoordinator(
      provider, "make a bracket", {},
      [&](const std::string& workspace, std::string*) {
        order.push_back("workspace:" + workspace);
        return true;
      },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      },
      [&](const std::string& goal, const std::vector<std::string>&) {
        order.push_back("part:" + goal);
        return CoordinatorDelegateResult{true, false, "preview ready", {}};
      }).run();
  EXPECT_EQ(order, (std::vector<std::string>{"workspace:part", "part:make bracket"}));
}

TEST(AgentCoordinatorTest, ChainsHouseAndPartDelegates) {
  ScriptedProvider provider(
      {delegate_response("house_delegate", "build house"),
       delegate_response("part_delegate", "make bracket"),
       final_response("Both are ready")});
  std::vector<std::string> order;
  AgentCoordinator(
      provider, "build house and bracket", {},
      [](const std::string&, std::string*) { return true; },
      [&](const std::string&, const std::vector<std::string>&) {
        order.push_back("house");
        return CoordinatorDelegateResult{true, false, "house applied", {}};
      },
      [&](const std::string&, const std::vector<std::string>&) {
        order.push_back("part");
        return CoordinatorDelegateResult{true, true, "part preview", {}};
      }).run();
  EXPECT_EQ(order, (std::vector<std::string>{"house", "part"}));
}

TEST(AgentCoordinatorTest, RejectsLowLevelTools) {
  ProviderResponse bad;
  bad.calls = {{"set_facade_parameters", "{\"width\":9000}"}};
  ScriptedProvider provider({bad, final_response("Could not use that")});
  bool delegated = false;
  CoordinatorResult result = AgentCoordinator(
      provider, "change facade", {},
      [](const std::string&, std::string*) { return true; },
      [&](const std::string&, const std::vector<std::string>&) {
        delegated = true;
        return CoordinatorDelegateResult{true, false, "house", {}};
      },
      [&](const std::string&, const std::vector<std::string>&) {
        delegated = true;
        return CoordinatorDelegateResult{true, false, "part", {}};
      }).run();
  EXPECT_FALSE(delegated);
  EXPECT_TRUE(result.done);
  EXPECT_FALSE(result.errors.empty());
  EXPECT_NE(result.errors[0].find("undeclared"), std::string::npos);
}


TEST(AgentCoordinatorTest, SendsPreviousConversationToProvider) {
  ScriptedProvider provider({final_response("Continue")});
  std::vector<ProviderMessage> history;
  ProviderMessage user;
  user.role = "user";
  user.content = "build a house";
  history.push_back(user);
  ProviderMessage assistant;
  assistant.role = "assistant";
  assistant.content = "house is ready";
  history.push_back(assistant);
  AgentCoordinator coordinator(
      provider, "make the roof red", {},
      [](const std::string&, std::string*) { return true; },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      });
  coordinator.set_history(std::move(history));
  const auto result = coordinator.run();
  ASSERT_FALSE(provider.requests.empty());
  ASSERT_EQ(provider.requests[0].history.size(), 2u);
  EXPECT_EQ(provider.requests[0].history[0].content, "build a house");
  EXPECT_EQ(provider.requests[0].history[1].content, "house is ready");
}

TEST(AgentCoordinatorTest, AssignsMaterialThroughHighLevelTool) {
  ProviderResponse call;
  call.calls = {{"materials_assign",
                 R"({"slot":"wall","material_id":"white_paint"})"}};
  ScriptedProvider provider({call, final_response("Material assigned")});
  std::string slot;
  std::string material;
  AgentCoordinator coordinator(
      provider, "make the walls white", {},
      [](const std::string&, std::string*) { return true; },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      });
  coordinator.set_materials_provider(
      [&](const std::string& target_slot, const std::string& target_material,
          std::string*) {
        slot = target_slot;
        material = target_material;
        return true;
      });
  const auto result = coordinator.run();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(slot, "wall");
  EXPECT_EQ(material, "white_paint");
}


TEST(AgentCoordinatorTest, RendersPhotoThroughHighLevelTool) {
  ProviderResponse call;
  call.calls = {{"photo_render",
                 R"({"width":960,"height":540,"samples":512})"}};
  ScriptedProvider provider({call, final_response("Photo is ready")});
  int width = 0;
  int height = 0;
  int samples = 0;
  AgentCoordinator coordinator(
      provider, "render the final photo", {},
      [](const std::string&, std::string*) { return true; },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      });
  coordinator.set_photo_provider(
      [&](int w, int h, int s, std::string*) {
        width = w;
        height = h;
        samples = s;
        return true;
      });
  const auto result = coordinator.run();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(width, 960);
  EXPECT_EQ(height, 540);
  EXPECT_EQ(samples, 512);
  EXPECT_NE(result.text.find("Photo is ready"), std::string::npos);
}


class StreamingProvider final : public AiProvider {
 public:
  ProviderResponse complete(const ProviderRequest& request) override {
    if (request.stream_callback) {
      request.stream_callback({"часть ", ""});
      request.stream_callback({"ответа", ""});
    }
    ProviderResponse response;
    response.done = true;
    response.text = "часть ответа";
    return response;
  }
};

TEST(AgentCoordinatorTest, StreamsProviderTokens) {
  StreamingProvider provider;
  std::string streamed;
  AgentCoordinator coordinator(
      provider, "stream", {},
      [](const std::string&, std::string*) { return true; },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      });
  coordinator.set_token_callback(
      [&](std::string content, std::string) { streamed += content; });
  const auto result = coordinator.run();
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(streamed, "часть ответа");
}


TEST(AgentCoordinatorTest, RecoversAfterDelegateFailure) {
  ScriptedProvider provider(
      {delegate_response("house_delegate", "build house"),
       delegate_response("house_delegate", "fix house"),
       final_response("House is fixed")});
  int attempts = 0;
  AgentCoordinator coordinator(
      provider, "build house", {},
      [](const std::string&, std::string*) { return true; },
      [&](const std::string&, const std::vector<std::string>&) {
        ++attempts;
        if (attempts == 1)
          return CoordinatorDelegateResult{false, false, {}, "house_failed"};
        return CoordinatorDelegateResult{true, false, "house applied", {}};
      },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      });
  const auto result = coordinator.run();
  EXPECT_TRUE(result.done);
  EXPECT_TRUE(result.ok);
  EXPECT_EQ(attempts, 2);
  EXPECT_FALSE(result.errors.empty());
}

TEST(AgentCoordinatorTest, ReturnsDelegateFailureToCoordinator) {
  ScriptedProvider provider({delegate_response("house_delegate", "build"),
                             final_response("Failed")});
  CoordinatorResult result = AgentCoordinator(
      provider, "build", {},
      [](const std::string&, std::string*) { return true; },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{false, false, {}, "house_failed"};
      },
      [](const std::string&, const std::vector<std::string>&) {
        return CoordinatorDelegateResult{};
      }).run();
  ASSERT_GE(provider.requests.size(), 2u);
  bool found_error = false;
  for (const auto& message : provider.requests[1].history) {
    if (message.role == "tool" &&
        message.content.find("house_failed") != std::string::npos)
      found_error = true;
  }
  EXPECT_TRUE(found_error);
  EXPECT_FALSE(result.ok);
}

}  // namespace
}  // namespace sketchcad
