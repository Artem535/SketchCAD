#include "house/house_ai_agent.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

#include <vector>

#include "sketchcad/ai_provider.h"
#include "sketchcad/house_plan.h"

class FakeHouseProvider final : public sketchcad::AiProvider {
 public:
  std::vector<sketchcad::ProviderRequest> requests;
  std::vector<sketchcad::ProviderResponse> responses;
  sketchcad::ProviderResponse complete(
      const sketchcad::ProviderRequest& request) override {
    requests.push_back(request);
    if (responses.empty()) return {};
    auto response = responses.front();
    responses.erase(responses.begin());
    if (request.stream_callback)
      request.stream_callback({"", "thinking"});
    return response;
  }
};

class HouseAiAgentTest : public QObject {
  Q_OBJECT
 private slots:
  void runsPlanImageDetailsObjectsAndFinishes() {
    FakeHouseProvider provider;
    sketchcad::ProviderResponse plan;
    plan.text = QStringLiteral("plan").toStdString();
    plan.calls = {sketchcad::ProviderToolCall{
        sketchcad::kHousePlanTool,
        R"({"wall_width":6000,"house_depth":8000,"floor_count":1})",
        "plan_call"}};
    provider.responses.push_back(plan);

    sketchcad::ProviderResponse object;
    object.calls = {sketchcad::ProviderToolCall{
        "place_house_object",
        R"({"type_id":"column","wall":-1,"x":1000,"y":300,"width":250,"depth":250,"height":3000,"sill":0})",
        "object_call"}};
    provider.responses.push_back(object);

    sketchcad::ProviderResponse done;
    done.text = QStringLiteral("DONE").toStdString();
    done.done = true;
    provider.responses.push_back(done);

    std::vector<std::string> images{"data:image/png;base64,AAAA"};
    int progress = 0;
    int tokens = 0;
    sketchcad::house_ai::HouseAiAgent agent(
        provider, "house from photo", images,
        [&progress](const sketchcad::AgentStep&) { ++progress; },
        [&tokens](std::string, std::string) { ++tokens; });
    agent.set_snapshot_provider(
        [](const std::string&) -> std::optional<std::string> {
          return std::string("data:image/png;base64,SNAPSHOT");
        });
    const auto result = agent.run(3);
    QVERIFY(result.ok);
    QVERIFY(result.done);
    QCOMPARE(provider.requests.size(), 3u);
    QVERIFY(provider.requests[0].images.size() == 1);
    QVERIFY(provider.requests[1].images.size() == 3);
    QVERIFY(provider.requests[1].images[1].find("data:image/png;base64,") == 0);
    QVERIFY(provider.requests[1].tool_schema_json.find("place_house_object") !=
            std::string::npos);
    QVERIFY(provider.requests[2].history.size() >= 4);
    const QJsonObject final_json = QJsonDocument::fromJson(
        QByteArray::fromStdString(result.arguments_json)).object();
    QVERIFY(final_json.value("plan_objects").isArray());
    QVERIFY(final_json.value("plan_objects").toArray().size() == 1);
    QVERIFY(progress >= 2);
    QVERIFY(tokens >= 3);
  }
};

QTEST_MAIN(HouseAiAgentTest)
#include "house_ai_agent_test.moc"
