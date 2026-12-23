#include "sketchcad/openai_provider.h"

#include "sketchcad/house_plan.h"

#include <gtest/gtest.h>

#include <map>
#include <string>

namespace sketchcad {
namespace {

class FakeTransport final : public HttpTransport {
 public:
  HttpResponse post(const std::string& request_url,
                    const std::map<std::string, std::string>& request_headers,
                    const std::string& request_body) override {
    ++calls;
    url = request_url;
    headers = request_headers;
    body = request_body;
    return response;
  }

  HttpResponse response;
  int calls = 0;
  std::string url;
  std::map<std::string, std::string> headers;
  std::string body;
};

ProviderRequest request() {
  return {"Build a plate with one hole", R"({"features":[]})",
          R"({"tools":[]})", {"previous error"}};
}

std::string tool_call_response() {
  return R"({"choices":[{"message":{"content":"planning","tool_calls":[)"
         R"({"id":"1","type":"function","function":{"name":"sketch_create","arguments":"{\"name\":\"S1\",\"plane\":\"xy\"}"}},)"
         R"({"id":"2","type":"function","function":{"name":"sketch_rectangle","arguments":"{\"sketch\":\"S1\",\"x\":0,\"y\":0,\"width\":60,\"height\":40}"}})"
         R"(]},"finish_reason":"tool_calls"}]})";
}

std::string stop_response() {
  return R"({"choices":[{"message":{"content":"model complete"},"finish_reason":"stop"}]})";
}

TEST(OpenAiCompatibleProvider, BuildsRequestAndParsesMultipleToolCalls) {
  FakeTransport transport;
  transport.response = {200, tool_call_response(), {}};
  OpenAiCompatibleConfig config{"sk-test-secret", "deepseek-chat",
                        "https://api.deepseek.com", ""};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_FALSE(response.done);
  EXPECT_EQ(response.text, "planning");
  ASSERT_EQ(response.calls.size(), 2u);
  EXPECT_EQ(response.calls[0].name, "sketch_create");
  EXPECT_EQ(response.calls[1].name, "sketch_rectangle");
  EXPECT_NE(response.calls[1].arguments_json.find("\"width\":60"),
            std::string::npos);

  EXPECT_EQ(transport.url, "https://api.deepseek.com/chat/completions");
  EXPECT_EQ(transport.headers.at("Authorization"), "Bearer sk-test-secret");
  EXPECT_NE(transport.body.find("\"model\":\"deepseek-chat\""),
            std::string::npos);
  EXPECT_NE(transport.body.find("Build a plate with one hole"),
            std::string::npos);
  EXPECT_NE(transport.body.find("previous error"), std::string::npos);
  EXPECT_NE(transport.body.find("\"tools\""), std::string::npos);
  EXPECT_NE(transport.body.find("\"parameters\""), std::string::npos);
  // The plate goal retrieves the plate few-shot example.
  EXPECT_NE(transport.body.find("Example: plate"), std::string::npos);
  EXPECT_EQ(transport.body.find("sk-test-secret"), std::string::npos);
}

TEST(OpenAiCompatibleProvider, UsesRequestLocalToolSchemaAndSystemPrompt) {
  FakeTransport transport;
  transport.response = {200, stop_response(), {}};
  OpenAiCompatibleConfig config{"key", "model", "https://gateway.example/v1",
                                ""};
  OpenAiCompatibleProvider provider(config, transport);
  ProviderRequest custom = request();
  custom.tool_schema_json = sketchcad::house_plan_schema_json();
  custom.system_prompt = "You are SketchCAD's facade planner.";
  const auto response = provider.complete(custom);
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_NE(transport.body.find("set_facade_parameters"), std::string::npos);
  EXPECT_NE(transport.body.find("facade planner"), std::string::npos);
  EXPECT_EQ(transport.body.find("sketch_create"), std::string::npos);
  EXPECT_NE(transport.body.find("\"wall_width\""), std::string::npos);
}

TEST(OpenAiCompatibleProvider, ReplaysAssistantReasoningAndSkipsEmptyHistory) {
  FakeTransport transport;
  transport.response = {200, stop_response(), {}};
  OpenAiCompatibleConfig config{"key", "thinking-model",
                                "https://gateway.example/v1", "high"};
  OpenAiCompatibleProvider provider(config, transport);
  auto input = request();
  input.history = {
      {"assistant", "", {}, {}, "internal plan"},
      {"assistant", "", {}, {}, ""},
  };
  const auto response = provider.complete(input);
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_NE(transport.body.find("\"reasoning_content\":\"internal plan\""),
            std::string::npos);
  std::size_t assistant_count = 0;
  for (std::size_t pos = transport.body.find("\"role\":\"assistant\"");
       pos != std::string::npos;
       pos = transport.body.find("\"role\":\"assistant\"",
                                 pos + 25))
    ++assistant_count;
  EXPECT_EQ(assistant_count, 1u);
}

TEST(OpenAiCompatibleProvider, PromptExplainsDrawingAndExactDimensions) {
  FakeTransport transport;
  transport.response = {200, stop_response(), {}};
  OpenAiCompatibleConfig config{"key", "deepseek-chat",
                                "https://api.deepseek.com", ""};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_NE(transport.body.find("Drawing context"), std::string::npos);
  EXPECT_NE(transport.body.find("observation.dimensions"), std::string::npos);
  EXPECT_NE(transport.body.find("not for measuring pixels"),
            std::string::npos);
  EXPECT_NE(transport.body.find("sketch_fill"), std::string::npos);
  EXPECT_NE(transport.body.find("mounting circle"), std::string::npos);
  EXPECT_NE(transport.body.find("bounding boxes"), std::string::npos);
}

TEST(OpenAiCompatibleProvider, UsesConfiguredBaseUrlAndModel) {
  FakeTransport transport;
  transport.response = {200, stop_response(), {}};
  OpenAiCompatibleConfig config{"key", "gpt-4o-mini",
                                "https://gateway.example/v1", ""};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_EQ(transport.url,
            "https://gateway.example/v1/chat/completions");
  EXPECT_NE(transport.body.find("\"model\":\"gpt-4o-mini\""),
            std::string::npos);
}

TEST(OpenAiCompatibleProvider, SendsImageContentPartAndKeepsKeyOut) {
  FakeTransport transport;
  transport.response = {200, stop_response(), {}};
  OpenAiCompatibleConfig config{"sk-test-secret", "vision-model",
                                "https://gateway.example/v1", ""};
  OpenAiCompatibleProvider provider(config, transport);
  auto input = request();
  input.images = {"data:image/png;base64,AAAA"};
  const auto response = provider.complete(input);
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_NE(transport.body.find("\"type\":\"text\""), std::string::npos);
  EXPECT_NE(transport.body.find("\"type\":\"image_url\""),
            std::string::npos);
  EXPECT_NE(transport.body.find("data:image/png;base64,AAAA"),
            std::string::npos);
  EXPECT_NE(transport.body.find("\"content\":"), std::string::npos);
  EXPECT_EQ(transport.body.find("sk-test-secret"), std::string::npos);
}

TEST(OpenAiCompatibleProvider, StopWithoutCallsCompletes) {
  FakeTransport transport;
  transport.response = {200, stop_response(), {}};
  OpenAiCompatibleConfig config{"key", "deepseek-chat", "https://api.deepseek.com", ""};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_TRUE(response.done);
  EXPECT_TRUE(response.calls.empty());
  EXPECT_EQ(response.text, "model complete");
}

TEST(OpenAiCompatibleProvider, ApiErrorDoesNotLeakKey) {
  FakeTransport transport;
  transport.response = {
      401, R"({"error":{"message":"Authentication Fails"}})", {}};
  OpenAiCompatibleConfig config{"sk-secret-key", "deepseek-chat",
                        "https://api.deepseek.com", ""};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  EXPECT_FALSE(response.error.empty());
  EXPECT_NE(response.error.find("401"), std::string::npos);
  EXPECT_NE(response.error.find("Authentication"), std::string::npos);
  EXPECT_EQ(response.error.find("sk-secret-key"), std::string::npos);
}

TEST(OpenAiCompatibleProvider, RejectsMalformedAndEmptyResponses) {
  OpenAiCompatibleConfig config{"key", "deepseek-chat", "https://api.deepseek.com", ""};
  for (const auto& body : {std::string("{"), std::string(R"({"choices":[]})"),
                           std::string(R"({"error":{"message":"bad"}})")}) {
    FakeTransport transport;
    transport.response = {200, body, {}};
    OpenAiCompatibleProvider provider(config, transport);
    const auto response = provider.complete(request());
    EXPECT_FALSE(response.error.empty()) << body;
  }
}

TEST(OpenAiCompatibleProvider, MissingKeyDoesNotCallTransport) {
  FakeTransport transport;
  OpenAiCompatibleConfig config{"", "deepseek-chat", "https://api.deepseek.com", ""};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  EXPECT_FALSE(response.error.empty());
  EXPECT_EQ(transport.calls, 0);
}

TEST(OpenAiCompatibleProvider, TransportErrorPropagates) {
  FakeTransport transport;
  transport.response = {0, {}, "network unavailable"};
  OpenAiCompatibleConfig config{"key", "deepseek-chat", "https://api.deepseek.com", ""};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  EXPECT_EQ(response.error, "network unavailable");
}


TEST(OpenAiCompatibleProvider, SendsReasoningEffortAndParsesReasoningContent) {
  FakeTransport transport;
  transport.response = {
      200,
      R"({"choices":[{"message":{"content":"done","reasoning_content":"I will split the box first."},"finish_reason":"stop"}]})",
      {}};
  OpenAiCompatibleConfig config{"key", "thinking-model",
                                "https://gateway.example/v1", "high"};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_EQ(response.reasoning, "I will split the box first.");
  EXPECT_NE(transport.body.find("\"reasoning_effort\":\"high\""),
            std::string::npos);
}

TEST(OpenAiCompatibleProvider, TreatsOffReasoningEffortAsDisabled) {
  FakeTransport transport;
  transport.response = {200, stop_response(), {}};
  OpenAiCompatibleConfig config{"key", "deepseek-chat",
                                "https://api.deepseek.com", "off"};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_EQ(transport.body.find("\"reasoning_effort\""), std::string::npos);
}

TEST(OpenAiCompatibleProvider, OmitsReasoningEffortWhenDisabled) {
  FakeTransport transport;
  transport.response = {200, stop_response(), {}};
  OpenAiCompatibleConfig config{"key", "deepseek-chat",
                                "https://api.deepseek.com", ""};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_EQ(transport.body.find("\"reasoning_effort\":\"high\""),
            std::string::npos);
}


TEST(OpenAiCompatibleProvider, ParsesStreamingContentReasoningAndToolCalls) {
  FakeTransport transport;
  transport.response = {
      200,
      "data: {\"choices\":[{\"delta\":{\"reasoning_content\":\"plan\"}}]}\n\n"
      "data: {\"choices\":[{\"delta\":{\"content\":\"building\"}}]}\n\n"
      "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"id\":\"1\",\"function\":{\"name\":\"sketch_create\",\"arguments\":\"{\\\"name\\\":\\\"S1\\\"\"}}]}}]}\n\n"
      "data: {\"choices\":[{\"delta\":{\"tool_calls\":[{\"index\":0,\"function\":{\"arguments\":\",\\\"plane\\\":\\\"xy\\\"}\"}}]},\"finish_reason\":\"tool_calls\"}]}\n\n"
      "data: [DONE]\n\n",
      {}};
  OpenAiCompatibleConfig config{"key", "thinking-model",
                                "https://gateway.example/v1", "high", true};
  OpenAiCompatibleProvider provider(config, transport);
  const auto response = provider.complete(request());
  ASSERT_TRUE(response.error.empty()) << response.error;
  EXPECT_EQ(response.text, "building");
  EXPECT_EQ(response.reasoning, "plan");
  ASSERT_EQ(response.calls.size(), 1u);
  EXPECT_EQ(response.calls[0].name, "sketch_create");
  EXPECT_NE(response.calls[0].arguments_json.find("\"plane\":\"xy\""),
            std::string::npos);
  EXPECT_FALSE(response.done);
  EXPECT_NE(transport.body.find("\"stream\":true"), std::string::npos);
}

}  // namespace
}  // namespace sketchcad
