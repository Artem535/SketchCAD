#include "house/house_ai_agent.h"

#include <QJsonArray>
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

    void placesHouseScriptObject() {
      FakeHouseProvider provider;
      sketchcad::ProviderResponse plan;
      plan.calls = {sketchcad::ProviderToolCall{
          sketchcad::kHousePlanTool,
          R"({"wall_width":6000,"house_depth":8000,"floor_count":1})",
          "plan_call"}};
      provider.responses.push_back(plan);
      sketchcad::ProviderResponse script;
      const QJsonObject args{{QStringLiteral("script"),
                              QStringLiteral("cube([1000,1000,1000]);")},
                             {QStringLiteral("x"), 3000.0},
                             {QStringLiteral("y"), 4000.0},
                             {QStringLiteral("width"), 1000.0},
                             {QStringLiteral("depth"), 1000.0},
                             {QStringLiteral("height"), 1000.0},
                             {QStringLiteral("sill"), 0.0}};
      script.calls = {sketchcad::ProviderToolCall{
          "place_house_script_object",
          QJsonDocument(args).toJson(QJsonDocument::Compact).toStdString(),
          "script_call"}};
      provider.responses.push_back(script);
      sketchcad::ProviderResponse done;
      done.text = QStringLiteral("DONE").toStdString();
      done.done = true;
      provider.responses.push_back(done);
      sketchcad::house_ai::HouseAiAgent agent(provider, "custom object", {});
      const auto result = agent.run(3);
      QVERIFY(result.ok);
      const QJsonObject final_json = QJsonDocument::fromJson(
          QByteArray::fromStdString(result.arguments_json)).object();
      const QJsonArray objects =
          final_json.value("plan_objects").toArray();
      QCOMPARE(objects.size(), 1);
      QCOMPARE(objects.at(0).toObject().value("type_id").toString(),
               QStringLiteral("script_object"));
      QVERIFY(objects.at(0).toObject().value("script").toString().contains(
          "cube"));
      QVERIFY(provider.requests[1].tool_schema_json.find(
                  "place_house_script_object") != std::string::npos);
    }

    void placesHouseWallScriptObject() {
      FakeHouseProvider provider;
      sketchcad::ProviderResponse plan;
      plan.calls = {sketchcad::ProviderToolCall{
          sketchcad::kHousePlanTool,
          R"({"wall_width":6000,"house_depth":8000,"floor_count":1})",
          "plan_call"}};
      provider.responses.push_back(plan);
      sketchcad::ProviderResponse script;
      const QJsonObject args{
          {QStringLiteral("script"),
           QStringLiteral("cube([1000,1000,100]);")},
          {QStringLiteral("placement"), QStringLiteral("wall")},
          {QStringLiteral("wall"), 0},
          {QStringLiteral("offset"), 1000.0},
          {QStringLiteral("width"), 1000.0},
          {QStringLiteral("height"), 1000.0},
          {QStringLiteral("sill"), 500.0}};
      script.calls = {sketchcad::ProviderToolCall{
          "place_house_script_object",
          QJsonDocument(args).toJson(QJsonDocument::Compact).toStdString(),
          "script_call"}};
      provider.responses.push_back(script);
      sketchcad::ProviderResponse done;
      done.text = QStringLiteral("DONE").toStdString();
      done.done = true;
      provider.responses.push_back(done);
      sketchcad::house_ai::HouseAiAgent agent(provider, "wall bracket", {});
      const auto result = agent.run(3);
      QVERIFY(result.ok);
      const QJsonObject final_json = QJsonDocument::fromJson(
          QByteArray::fromStdString(result.arguments_json)).object();
      const QJsonArray objects = final_json.value("plan_objects").toArray();
      QCOMPARE(objects.size(), 1);
      const QJsonObject object = objects.at(0).toObject();
      QCOMPARE(object.value("type_id").toString(),
               QStringLiteral("script_wall_object"));
      QCOMPARE(object.value("wall").toInt(), 0);
      QCOMPARE(object.value("offset").toDouble(), 1000.0);
    }

    void placesMultiSolidHouseScriptObject() {
      FakeHouseProvider provider;
      sketchcad::ProviderResponse plan;
      plan.calls = {sketchcad::ProviderToolCall{
          sketchcad::kHousePlanTool,
          R"({"wall_width":6000,"house_depth":8000,"floor_count":1})",
          "plan_call"}};
      provider.responses.push_back(plan);
      sketchcad::ProviderResponse script;
      const QJsonObject args{
          {QStringLiteral("script"),
           QStringLiteral("cube([1000,1000,1000]);"
                          " translate([1000,0,0]) cube([1000,1000,1000]);")},
          {QStringLiteral("placement"), QStringLiteral("floor")},
          {QStringLiteral("x"), 3000.0},
          {QStringLiteral("y"), 4000.0},
          {QStringLiteral("width"), 2000.0},
          {QStringLiteral("depth"), 1000.0},
          {QStringLiteral("height"), 1000.0}};
      script.calls = {sketchcad::ProviderToolCall{
          "place_house_script_object",
          QJsonDocument(args).toJson(QJsonDocument::Compact).toStdString(),
          "script_call"}};
      provider.responses.push_back(script);
      sketchcad::ProviderResponse done;
      done.text = QStringLiteral("DONE").toStdString();
      done.done = true;
      provider.responses.push_back(done);
      sketchcad::house_ai::HouseAiAgent agent(provider, "two blocks", {});
      const auto result = agent.run(3);
      QVERIFY(result.ok);
      const QJsonObject final_json = QJsonDocument::fromJson(
          QByteArray::fromStdString(result.arguments_json)).object();
      QCOMPARE(final_json.value("plan_objects").toArray().size(), 1);
    }

    void usesHouseDeclarationTool() {
      FakeHouseProvider provider;
      sketchcad::ProviderResponse plan;
      plan.text = QStringLiteral("script-plan").toStdString();
      const std::string declaration =
          "house \"simple\"\nunits mm\nfootprint 9000 10000\n"
          "walls height 5600 thickness 250 finish plaster\n"
          "roof gable ridge x rise 2600 overhang 500 center 0 thickness 180\n"
          "gable left\ngable right\n";
      const QJsonObject declaration_args{
          {QStringLiteral("declaration"),
           QString::fromStdString(declaration)}};
      plan.calls = {sketchcad::ProviderToolCall{
          "set_house_declaration",
          QJsonDocument(declaration_args).toJson(QJsonDocument::Compact)
              .toStdString(),
          "declaration_call"}};
      provider.responses.push_back(plan);
      int progress = 0;
      sketchcad::house_ai::HouseAiAgent agent(
          provider, "simple house", {}, [&progress](const sketchcad::AgentStep&) {
            ++progress;
          });
      const auto result = agent.run(3);
      QVERIFY(result.ok);
      QVERIFY(result.declaration.find("roof gable ridge x") != std::string::npos);
      QCOMPARE(provider.requests.size(), 1u);
      QVERIFY(provider.requests[0].tool_schema_json.find(
                  "set_house_declaration") != std::string::npos);
      QVERIFY(progress >= 1);
    }
};

QTEST_MAIN(HouseAiAgentTest)
#include "house_ai_agent_test.moc"
