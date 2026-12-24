#include "house/house_ai_agent.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>
#include <optional>
#include <string>
#include <vector>

#include "house/house_ai_judge.h"
#include "house/house_ai_plan.h"
#include "house/house_ai_reference.h"
#include "house/house_ai_review.h"
#include "sketchcad/ai_provider.h"
#include "sketchcad/house_declarative.h"
#include "sketchcad/house_object_library.h"
#include "sketchcad/house_plan.h"

namespace {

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
    if (request.stream_callback) request.stream_callback({"", "thinking"});
    return response;
  }
};

sketchcad::ProviderToolCall make_call(const char* name,
                                      const QJsonObject& arguments,
                                      const std::string& id) {
  return {name,
          QJsonDocument(arguments).toJson(QJsonDocument::Compact).toStdString(),
          id};
}

sketchcad::ProviderResponse response_with_call(
    sketchcad::ProviderToolCall call) {
  sketchcad::ProviderResponse response;
  response.calls.push_back(std::move(call));
  return response;
}

sketchcad::ProviderResponse done_response() {
  sketchcad::ProviderResponse response;
  response.text = "DONE";
  response.done = true;
  return response;
}

sketchcad::ProviderResponse declaration_response(const std::string& text,
                                                 const std::string& id) {
  const QJsonObject arguments{
      {QStringLiteral("declaration"), QString::fromStdString(text)}};
  return response_with_call(make_call("set_house_declaration", arguments, id));
}

// Mirrors the application's validation: the plan JSON must parse and every
// plan object must be valid; a declaration must compile.

sketchcad::ProviderResponse judge_response(int score,
                                           const std::string& geometry,
                                           const std::string& materials,
                                           const char* roof = "off",
                                           const char* openings = "off") {
  const QJsonObject parsed{
      {QStringLiteral("score"), score},
      {QStringLiteral("geometry"), QString::fromStdString(geometry)},
      {QStringLiteral("roof"), QString::fromUtf8(roof)},
      {QStringLiteral("openings"), QString::fromUtf8(openings)},
      {QStringLiteral("materials"), QString::fromStdString(materials)},
      {QStringLiteral("scene"), QStringLiteral("off")},
      {QStringLiteral("issues"), QJsonArray{QStringLiteral("test issue")}},
      {QStringLiteral("next_changes"),
       QJsonArray{QStringLiteral("test change")}}};
  sketchcad::ProviderResponse response;
  response.text =
      QJsonDocument(parsed).toJson(QJsonDocument::Compact).toStdString();
  response.done = true;
  return response;
}
sketchcad::ProviderResponse structural_judge_response(
    int score, int structure_score, const char* structure_issue,
    const char* geometry = "ok", const char* roof = "off",
    const char* openings = "off") {
  const QJsonObject parsed{
      {QStringLiteral("score"), score},
      {QStringLiteral("structure_score"), structure_score},
      {QStringLiteral("geometry"), QString::fromUtf8(geometry)},
      {QStringLiteral("roof"), QString::fromUtf8(roof)},
      {QStringLiteral("openings"), QString::fromUtf8(openings)},
      {QStringLiteral("materials"), QStringLiteral("off")},
      {QStringLiteral("scene"), QStringLiteral("off")},
      {QStringLiteral("issues"), QJsonArray{QStringLiteral("material issue")}},
      {QStringLiteral("next_changes"),
       QJsonArray{QStringLiteral("material change")}},
      {QStringLiteral("structure_issues"),
       QJsonArray{QString::fromUtf8(structure_issue)}},
      {QStringLiteral("structure_next_changes"),
       QJsonArray{QStringLiteral("structure change")}}};
  sketchcad::ProviderResponse response;
  response.text =
      QJsonDocument(parsed).toJson(QJsonDocument::Compact).toStdString();
  response.done = true;
  return response;
}

sketchcad::house_ai::HouseAiApplyResult validate_state(
    const sketchcad::house_ai::HouseAiState& state) {
  using Result = sketchcad::house_ai::HouseAiApplyResult;
  if (!state.declaration.empty()) {
    const auto compiled =
        sketchcad::compile_house_declaration(state.declaration);
    if (!compiled.ok) return Result{false, compiled.error, std::nullopt};
    return Result{true, {}, std::string("data:image/png;base64,AAAA")};
  }
  const auto parsed = sketchcad::parse_house_plan(state.arguments_json);
  if (!parsed.ok) return Result{false, parsed.error, std::nullopt};
  for (const sketchcad::HousePlanObject& object : parsed.plan_objects) {
    if (!sketchcad::valid_house_plan_object(object))
      return Result{false, "ai_plan_object_invalid", std::nullopt};
  }
  if (parsed.has_roof_height && !(parsed.roof_height > 0.0))
    return Result{false, "ai_roof_invalid", std::nullopt};
  return Result{true, {}, std::string("data:image/png;base64,AAAA")};
}

bool request_mentions(const sketchcad::ProviderRequest& request,
                      const std::string& needle) {
  for (const std::string& feedback : request.feedback)
    if (feedback.find(needle) != std::string::npos) return true;
  for (const sketchcad::ProviderMessage& message : request.history)
    if (message.content.find(needle) != std::string::npos) return true;
  return false;
}

bool has_tool_result(const sketchcad::ProviderRequest& request,
                     const std::string& call_id, bool ok,
                     const std::string& error_part) {
  for (const sketchcad::ProviderMessage& message : request.history) {
    if (message.role != "tool" || message.tool_call_id != call_id) continue;
    const QJsonObject content =
        QJsonDocument::fromJson(QByteArray::fromStdString(message.content))
            .object();
    if (content.value(QStringLiteral("ok")).toBool() != ok) return false;
    return error_part.empty() || content.value(QStringLiteral("error"))
                                         .toString()
                                         .toStdString()
                                         .find(error_part) != std::string::npos;
  }
  return false;
}

}  // namespace

class HouseAiAgentTest : public QObject {
  Q_OBJECT
 private slots:

  void resumesFromAnInitialStructuredModel() {
    FakeHouseProvider provider;
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    const std::string declaration =
        "house \"r\"\nunits mm\nfootprint 6000 8000\n"
        "walls height 3000 thickness 250 finish plaster\n";
    sketchcad::house_ai::HouseAiAgent agent(provider, "improve house", {});
    agent.set_apply_provider(validate_state);
    sketchcad::house_ai::HouseAiState initial;
    initial.declaration = declaration;
    agent.set_initial_state(std::move(initial));
    const auto result = agent.run(10);
    QVERIFY(result.ok);
    QCOMPARE(result.declaration, declaration);
  }
  void usesOnlyHouseDeclarationForGableCarport() {
    FakeHouseProvider provider;
    const std::string declaration =
        sketchcad::house_ai::house_decl_reference_text("gable_carport");
    QVERIFY(!declaration.empty());
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
    provider.responses.push_back(
        declaration_response(declaration, "gable_declaration"));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "house from photo", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(20);
    QVERIFY(result.ok);
    QVERIFY(result.declaration.find("gable front") != std::string::npos);
    QVERIFY(result.declaration.find("gable back") != std::string::npos);
    QVERIFY(result.declaration.find("roof_trim") != std::string::npos);
    QVERIFY(result.declaration.find("gutters") != std::string::npos);
    QVERIFY(result.declaration.find("carport left 3600 10000 5000 4") !=
            std::string::npos);

    const QString schema =
        QString::fromStdString(provider.requests.front().tool_schema_json);
    QVERIFY(schema.contains(QStringLiteral("set_house_declaration")));
    QVERIFY(schema.contains(QStringLiteral("house_decl_reference")));
    QVERIFY(schema.contains(QStringLiteral("gable_carport")));
    QVERIFY(schema.contains(QStringLiteral("compact_cottage")));
    QVERIFY(!schema.contains(QStringLiteral("set_house_model")));
    QVERIFY(!schema.contains(QStringLiteral("set_facade_parameters")));
    QVERIFY(!schema.contains(QStringLiteral("model_json")));

    const QString prompt =
        QString::fromStdString(provider.requests.front().system_prompt);
    QVERIFY(prompt.contains(QStringLiteral("House-decl")));
    QVERIFY(prompt.contains(QStringLiteral("set_house_declaration")));
    QVERIFY(prompt.contains(QStringLiteral("carport")));
    QVERIFY(prompt.contains(QStringLiteral("gable")));
    QVERIFY(prompt.contains(QStringLiteral("roof_trim")));
    QVERIFY(prompt.contains(QStringLiteral("gutters")));
    QVERIFY(prompt.contains(QStringLiteral("non-rectilinear")));
    QVERIFY(prompt.contains(
        QStringLiteral("hip roof alone does not require a polygon")));
    QVERIFY(prompt.contains(QStringLiteral("storeys N")));
    QVERIFY(prompt.contains(QStringLiteral("Do not fake storeys")));
    QVERIFY(prompt.contains(QStringLiteral("attic is not a storey")));
    QVERIFY(prompt.contains(QStringLiteral(
        "treat the house as attic even if the title says two-storey")));
    QVERIFY(prompt.contains(QStringLiteral("hip attic keeps storeys 1")));
    QVERIFY(prompt.contains(QStringLiteral("polygon may use porch front")));
    QVERIFY(prompt.contains(QStringLiteral("balcony front")));
    QVERIFY(prompt.contains(QStringLiteral("Repeat porch, stoop and balcony")));
    QVERIFY(prompt.contains(QStringLiteral("finish brick")));
    QVERIFY(prompt.contains(QStringLiteral("finish siding")));
    QVERIFY(prompt.contains(QStringLiteral("columns 2 rows 2")) ||
            prompt.contains(QStringLiteral("columns 2 rows 2")));
    QVERIFY(
        prompt.contains(QStringLiteral("material window_frame wood_honey")));
    QVERIFY(prompt.contains(QStringLiteral("brick_brown")));
    QVERIFY(prompt.contains(QStringLiteral("Structural proportions")));
    QVERIFY(prompt.contains(QStringLiteral("eave-to-ridge")));
    QVERIFY(prompt.contains(QStringLiteral("porch railing")));
    QVERIFY(prompt.contains(QStringLiteral("stack above the eave")));
    QVERIFY(prompt.contains(QStringLiteral("roof_rise + 200..500")));
    QVERIFY(prompt.contains(QStringLiteral(
        "carport or porch does not make the house footprint an L/U polygon")));
    QVERIFY(
        prompt.contains(QStringLiteral("carport continuation (no separate)")));
    QVERIFY(
        prompt.contains(QStringLiteral("An unmentioned gable end stays open")));
    QVERIFY(prompt.contains(
        QStringLiteral("gable wall front closes a plain wall gable")));
    QVERIFY(prompt.contains(
        QStringLiteral("a door behind it must use sill = top")));
    QVERIFY(prompt.contains(QStringLiteral("compact cottages 250-400")));
    QVERIFY(prompt.contains(QStringLiteral("not a default 600/180")));
    QVERIFY(
        prompt.contains(QStringLiteral("do not choose iso for a low image")));
    QVERIFY(
        prompt.contains(QStringLiteral("Horizontal boards = finish siding")));
    QVERIFY(prompt.contains(QStringLiteral("compact_cottage")));
    QVERIFY(prompt.contains(QStringLiteral("narrow tall slits")));
    QVERIFY(prompt.contains(QStringLiteral("roof_brown")));
    QVERIFY(!prompt.contains(QStringLiteral("set_house_model")));
    QVERIFY(!prompt.contains(QStringLiteral("set_facade_parameters")));
    QVERIFY(!prompt.contains(QStringLiteral("house_depth")));

    QVERIFY(provider.requests.size() >= 2);
    const QString observation =
        QString::fromStdString(provider.requests[1].observation_json);
    QVERIFY(observation.contains(QString::fromStdString(declaration)));
    QVERIFY(!observation.contains(QStringLiteral("{\"declaration\"")));
  }

  void structuredHouseModelGeneratesDeclaration() {
    FakeHouseProvider provider;
    const QJsonObject model{
        {QStringLiteral("house"), QStringLiteral("u")},
        {QStringLiteral("quoins"), true},
        {QStringLiteral("footprint"),
         QJsonObject{
             {QStringLiteral("points"),
              QJsonArray{QJsonArray{0, 0}, QJsonArray{4000, 0},
                         QJsonArray{4000, 3000}, QJsonArray{7000, 3000},
                         QJsonArray{7000, 0}, QJsonArray{11000, 0},
                         QJsonArray{11000, 8000}, QJsonArray{0, 8000}}}}},
        {QStringLiteral("walls"),
         QJsonObject{{QStringLiteral("height"), 3000},
                     {QStringLiteral("thickness"), 250},
                     {QStringLiteral("finish"), QStringLiteral("plaster")}}},
        {QStringLiteral("openings"),
         QJsonArray{
             QJsonObject{{QStringLiteral("kind"), QStringLiteral("window")},
                         {QStringLiteral("wall"), 0},
                         {QStringLiteral("offset"), 500},
                         {QStringLiteral("width"), 1200},
                         {QStringLiteral("height"), 1200},
                         {QStringLiteral("sill"), 900}}}},
        {QStringLiteral("roof_segments"),
         QJsonArray{QJsonObject{{QStringLiteral("kind"), QStringLiteral("hip")},
                                {QStringLiteral("x"), 5500},
                                {QStringLiteral("y"), 4000},
                                {QStringLiteral("width"), 11000},
                                {QStringLiteral("depth"), 8000},
                                {QStringLiteral("rise"), 1500},
                                {QStringLiteral("overhang"), 450}}}},
        {QStringLiteral("materials"),
         QJsonObject{
             {QStringLiteral("wall"), QStringLiteral("plaster_beige")}}}};
    provider.responses.push_back(response_with_call(make_call(
        "set_house_model", QJsonObject{{QStringLiteral("model"), model}},
        "model_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "house from photo", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(20);
    QVERIFY(result.ok);
    QVERIFY(result.declaration.find("footprint polygon") != std::string::npos);
    QVERIFY(result.declaration.find("roof_segment hip") != std::string::npos);
    QVERIFY(result.declaration.find("material wall plaster_beige") !=
            std::string::npos);
    QVERIFY(result.declaration.find("quoins") != std::string::npos);
    const QString schema =
        QString::fromStdString(provider.requests.front().tool_schema_json);
    QVERIFY(schema.contains(QStringLiteral("set_house_declaration")));
    QVERIFY(!schema.contains(QStringLiteral("set_house_model")));
  }

  void structuredRectangleModelSupportsPorch() {
    FakeHouseProvider provider;
    const QJsonObject model{
        {QStringLiteral("house"), QStringLiteral("porch")},
        {QStringLiteral("footprint"),
         QJsonObject{{QStringLiteral("width"), 9000},
                     {QStringLiteral("depth"), 8000}}},
        {QStringLiteral("walls"),
         QJsonObject{{QStringLiteral("height"), 3000},
                     {QStringLiteral("thickness"), 250},
                     {QStringLiteral("finish"), QStringLiteral("plaster")}}},
        {QStringLiteral("porch"),
         QJsonObject{{QStringLiteral("side"), QStringLiteral("front")},
                     {QStringLiteral("offset"), 2000},
                     {QStringLiteral("width"), 3000},
                     {QStringLiteral("depth"), 1500},
                     {QStringLiteral("top"), 300},
                     {QStringLiteral("thickness"), 150},
                     {QStringLiteral("column_height"), 2500},
                     {QStringLiteral("steps"), 2},
                     {QStringLiteral("railing"), true}}}};
    provider.responses.push_back(response_with_call(make_call(
        "set_house_model", QJsonObject{{QStringLiteral("model"), model}},
        "porch_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "porch house", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(20);
    QVERIFY(result.ok);
    QVERIFY(result.declaration.find("porch front offset") != std::string::npos);
  }

  void structuredRectangleModelSupportsCarport() {
    FakeHouseProvider provider;
    const QJsonObject model{
        {QStringLiteral("house"), QStringLiteral("carport")},
        {QStringLiteral("footprint"),
         QJsonObject{{QStringLiteral("width"), 12000},
                     {QStringLiteral("depth"), 8000}}},
        {QStringLiteral("walls"),
         QJsonObject{{QStringLiteral("height"), 3000},
                     {QStringLiteral("thickness"), 250},
                     {QStringLiteral("finish"), QStringLiteral("plaster")}}},
        {QStringLiteral("roof"),
         QJsonObject{{QStringLiteral("ridge"), QStringLiteral("y")},
                     {QStringLiteral("rise"), 1500},
                     {QStringLiteral("overhang"), 500}}},
        {QStringLiteral("carport"),
         QJsonObject{{QStringLiteral("width"), 4200},
                     {QStringLiteral("depth"), 9000},
                     {QStringLiteral("centerY"), 4000},
                     {QStringLiteral("columns"), 4},
                     {QStringLiteral("separate"), false}}}};
    provider.responses.push_back(response_with_call(make_call(
        "set_house_model", QJsonObject{{QStringLiteral("model"), model}},
        "carport_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "carport house", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(20);
    QVERIFY2(result.ok,
             result.errors.empty() ? "no error" : result.errors[0].c_str());
    QVERIFY(result.declaration.find("carport left") != std::string::npos);
  }

  void judgeFeedbackComesFromMedianSample() {
    FakeHouseProvider provider;
    const auto judge = [](int score, const char* issue, const char* change) {
      const QJsonObject parsed{
          {QStringLiteral("score"), score},
          {QStringLiteral("geometry"), QStringLiteral("ok")},
          {QStringLiteral("roof"), QStringLiteral("off")},
          {QStringLiteral("openings"), QStringLiteral("off")},
          {QStringLiteral("materials"), QStringLiteral("off")},
          {QStringLiteral("scene"), QStringLiteral("off")},
          {QStringLiteral("issues"), QJsonArray{QString::fromUtf8(issue)}},
          {QStringLiteral("next_changes"),
           QJsonArray{QString::fromUtf8(change)}}};
      sketchcad::ProviderResponse response;
      response.text =
          QJsonDocument(parsed).toJson(QJsonDocument::Compact).toStdString();
      response.done = true;
      return response;
    };
    provider.responses.push_back(judge(80, "eighty issue", "eighty change"));
    provider.responses.push_back(judge(50, "fifty issue", "fifty change"));
    provider.responses.push_back(judge(60, "sixty issue", "sixty change"));
    const auto result = sketchcad::house_ai::judge_house_render(
        provider, "data:image/png;base64,AAAA", "data:image/png;base64,BBBB",
        "house \"x\"", 3);
    QVERIFY(result.ok);
    QCOMPARE(result.score, 60.0);
    const QJsonArray issues =
        result.parsed.value(QStringLiteral("issues")).toArray();
    const QJsonArray changes =
        result.parsed.value(QStringLiteral("next_changes")).toArray();
    QCOMPARE(issues.size(), 1);
    QCOMPARE(changes.size(), 1);
    QCOMPARE(issues.at(0).toString(), QStringLiteral("sixty issue"));
    QCOMPARE(changes.at(0).toString(), QStringLiteral("sixty change"));
  }

  void judgeStructureScoreAndFeedbackUseStructureMedian() {
    FakeHouseProvider provider;
    provider.responses.push_back(
        structural_judge_response(80, 75, "structure seventy-five"));
    provider.responses.push_back(
        structural_judge_response(50, 45, "structure forty-five"));
    provider.responses.push_back(
        structural_judge_response(60, 55, "structure fifty-five"));
    const auto result = sketchcad::house_ai::judge_house_render(
        provider, "data:image/png;base64,AAAA", "data:image/png;base64,BBBB",
        "house \"x\"", 3);
    QVERIFY(result.ok);
    QCOMPARE(result.score, 60.0);
    QCOMPARE(result.structure_score, 55.0);
    QVERIFY(provider.requests.front().system_prompt.find(
                "Carport roof form:") != std::string::npos);
    const QJsonArray issues =
        result.parsed.value(QStringLiteral("structure_issues")).toArray();
    QCOMPARE(issues.size(), 1);
    QCOMPARE(issues.at(0).toString(), QStringLiteral("structure fifty-five"));
  }

  void JudgeForcesGeometryOffForAuditIssues() {
    FakeHouseProvider provider;
    provider.responses.push_back(
        structural_judge_response(90, 90, "visual issue", "ok", "ok", "ok"));
    const std::string declaration = R"(house "audit-bad"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
roof_segment hip x 4500 y 4000 width 1000 depth 1000 rise 1500 overhang 500
)";
    const auto result = sketchcad::house_ai::judge_house_render(
        provider, "data:image/png;base64,AAAA", "data:image/png;base64,BBBB",
        declaration, 1);
    QVERIFY(result.ok);
    QCOMPARE(result.parsed.value(QStringLiteral("geometry")).toString(),
             QStringLiteral("off"));
    QVERIFY(!result.geometry_issues.empty());
    const QJsonArray geometry_issues =
        result.parsed.value(QStringLiteral("geometry_issues")).toArray();
    QVERIFY(!geometry_issues.isEmpty());
    const QJsonArray structure_issues =
        result.parsed.value(QStringLiteral("structure_issues")).toArray();
    QVERIFY(structure_issues.size() >= 2);
  }

  void judgeStreamsSamplesAndTokenDeltas() {
    FakeHouseProvider provider;
    for (int score : {80, 50, 60}) {
      const QJsonObject parsed{
          {QStringLiteral("score"), score},
          {QStringLiteral("geometry"), QStringLiteral("ok")},
          {QStringLiteral("roof"), QStringLiteral("ok")},
          {QStringLiteral("openings"), QStringLiteral("ok")}};
      sketchcad::ProviderResponse response;
      response.text =
          QJsonDocument(parsed).toJson(QJsonDocument::Compact).toStdString();
      response.done = true;
      provider.responses.push_back(response);
    }
    std::vector<std::string> progress;
    std::vector<std::string> tokens;
    const auto result = sketchcad::house_ai::judge_house_render(
        provider, "data:image/png;base64,AAAA", "data:image/png;base64,BBBB",
        "house \"x\"", 3,
        [&](const std::string& line) { progress.push_back(line); },
        [&](std::string content, std::string reasoning) {
          tokens.push_back(content + reasoning);
        });
    QVERIFY(result.ok);
    QCOMPARE(result.score, 60.0);
    auto has = [&](const std::string& prefix) {
      for (const auto& line : progress)
        if (line.rfind(prefix, 0) == 0) return true;
      return false;
    };
    QVERIFY(has("Судья: сэмпл 1/3"));
    QVERIFY(has("Судья: сэмпл 2/3"));
    QVERIFY(has("Судья: сэмпл 3/3"));
    QCOMPARE(tokens.size(), std::size_t(3));
    for (const auto& token : tokens) QCOMPARE(token, std::string("thinking"));
  }

  void reviewerReachesTargetByStructureScore() {
    FakeHouseProvider provider;
    const QJsonObject model{
        {QStringLiteral("house"), QStringLiteral("review")},
        {QStringLiteral("footprint"),
         QJsonObject{{QStringLiteral("width"), 9000},
                     {QStringLiteral("depth"), 8000}}},
        {QStringLiteral("walls"),
         QJsonObject{{QStringLiteral("height"), 3000},
                     {QStringLiteral("thickness"), 250},
                     {QStringLiteral("finish"), QStringLiteral("plaster")}}},
        {QStringLiteral("roof"),
         QJsonObject{{QStringLiteral("ridge"), QStringLiteral("y")},
                     {QStringLiteral("rise"), 1500},
                     {QStringLiteral("overhang"), 500}}}};
    provider.responses.push_back(response_with_call(make_call(
        "set_house_model", QJsonObject{{QStringLiteral("model"), model}},
        "review_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    provider.responses.push_back(
        structural_judge_response(50, 80, "roof form", "ok", "ok", "ok"));
    provider.responses.push_back(
        structural_judge_response(50, 80, "roof form", "ok", "ok", "ok"));
    provider.responses.push_back(
        structural_judge_response(50, 80, "roof form", "ok", "ok", "ok"));
    sketchcad::house_ai::HouseAiReviewer reviewer(
        provider, "review house", {"data:image/png;base64,AAAA"},
        validate_state, 70, 1, 3);
    const auto result = reviewer.run();
    QVERIFY(result.ok);
    QCOMPARE(result.best_score, 80.0);
    QCOMPARE(result.best_round, 1);
    QVERIFY(result.reached_target);
  }

  void reviewerStopsAtTargetScore() {
    FakeHouseProvider provider;
    const QJsonObject model{
        {QStringLiteral("house"), QStringLiteral("review")},
        {QStringLiteral("footprint"),
         QJsonObject{{QStringLiteral("width"), 9000},
                     {QStringLiteral("depth"), 8000}}},
        {QStringLiteral("walls"),
         QJsonObject{{QStringLiteral("height"), 3000},
                     {QStringLiteral("thickness"), 250},
                     {QStringLiteral("finish"), QStringLiteral("plaster")}}},
        {QStringLiteral("roof"),
         QJsonObject{{QStringLiteral("ridge"), QStringLiteral("y")},
                     {QStringLiteral("rise"), 1500},
                     {QStringLiteral("overhang"), 500}}}};
    provider.responses.push_back(response_with_call(make_call(
        "set_house_model", QJsonObject{{QStringLiteral("model"), model}},
        "review_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    provider.responses.push_back(judge_response(80, "ok", "ok", "ok", "ok"));
    provider.responses.push_back(judge_response(80, "ok", "ok", "ok", "ok"));
    provider.responses.push_back(judge_response(80, "ok", "ok", "ok", "ok"));
    std::vector<std::string> progress;
    std::vector<std::string> tokens;
    sketchcad::house_ai::HouseAiReviewer reviewer(
        provider, "review house", {"data:image/png;base64,AAAA"},
        validate_state, 70, 1, 3,
        [&](const std::string& line) { progress.push_back(line); },
        [&](std::string content, std::string reasoning) {
          tokens.push_back(content + reasoning);
        });
    const auto result = reviewer.run();
    QVERIFY(result.ok);
    QCOMPARE(result.best_score, 80.0);
    QCOMPARE(result.best_round, 1);
    QVERIFY(result.reached_target);
    QCOMPARE(result.rounds.size(), 1u);
    auto has = [&](const std::string& prefix) {
      for (const auto& line : progress)
        if (line.rfind(prefix, 0) == 0) return true;
      return false;
    };
    QVERIFY(has("AI: раунд 1/1"));
    QVERIFY(has("Судья: сэмпл 1/3"));
    QVERIFY(!tokens.empty());
  }

  void reviewerContinuesWhileStatusIsOff() {
    FakeHouseProvider provider;
    const QJsonObject model{
        {QStringLiteral("house"), QStringLiteral("review")},
        {QStringLiteral("footprint"),
         QJsonObject{{QStringLiteral("width"), 9000},
                     {QStringLiteral("depth"), 8000}}},
        {QStringLiteral("walls"),
         QJsonObject{{QStringLiteral("height"), 3000},
                     {QStringLiteral("thickness"), 250},
                     {QStringLiteral("finish"), QStringLiteral("plaster")}}},
        {QStringLiteral("roof"),
         QJsonObject{{QStringLiteral("ridge"), QStringLiteral("y")},
                     {QStringLiteral("rise"), 1500},
                     {QStringLiteral("overhang"), 500}}}};
    const auto model_response = response_with_call(make_call(
        "set_house_model", QJsonObject{{QStringLiteral("model"), model}},
        "review_call"));
    provider.responses.push_back(model_response);
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    for (int i = 0; i < 3; ++i)
      provider.responses.push_back(
          structural_judge_response(50, 80, "roof form", "ok", "off", "ok"));
    provider.responses.push_back(model_response);
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    for (int i = 0; i < 3; ++i)
      provider.responses.push_back(
          structural_judge_response(50, 80, "roof form", "ok", "ok", "ok"));
    sketchcad::house_ai::HouseAiReviewer reviewer(
        provider, "review house", {"data:image/png;base64,AAAA"},
        validate_state, 70, 2, 3);
    const auto result = reviewer.run();
    QVERIFY(result.ok);
    QCOMPARE(result.best_score, 80.0);
    QCOMPARE(result.best_round, 1);
    QCOMPARE(result.rounds.size(), 2u);
    QVERIFY(result.reached_target);
  }

  void reviewerKeepsBestRound() {
    FakeHouseProvider provider;
    const QJsonObject model{
        {QStringLiteral("house"), QStringLiteral("review")},
        {QStringLiteral("footprint"),
         QJsonObject{{QStringLiteral("width"), 9000},
                     {QStringLiteral("depth"), 8000}}},
        {QStringLiteral("walls"),
         QJsonObject{{QStringLiteral("height"), 3000},
                     {QStringLiteral("thickness"), 250},
                     {QStringLiteral("finish"), QStringLiteral("plaster")}}},
        {QStringLiteral("roof"),
         QJsonObject{{QStringLiteral("ridge"), QStringLiteral("y")},
                     {QStringLiteral("rise"), 1500},
                     {QStringLiteral("overhang"), 500}}}};
    const auto model_response = response_with_call(make_call(
        "set_house_model", QJsonObject{{QStringLiteral("model"), model}},
        "review_model"));
    provider.responses.push_back(model_response);
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    for (int i = 0; i < 3; ++i)
      provider.responses.push_back(judge_response(60, "ok", "ok"));
    provider.responses.push_back(model_response);
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    for (int i = 0; i < 3; ++i)
      provider.responses.push_back(judge_response(50, "ok", "ok"));
    int apply_calls = 0;
    const auto counting_apply =
        [&apply_calls](const sketchcad::house_ai::HouseAiState& state) {
          ++apply_calls;
          return validate_state(state);
        };
    sketchcad::house_ai::HouseAiReviewer reviewer(
        provider, "review house", {"data:image/png;base64,AAAA"},
        counting_apply, 70, 2, 3);
    const auto result = reviewer.run();
    QVERIFY(result.ok);
    QVERIFY(!result.reached_target);
    QCOMPARE(result.rounds.size(), 2u);
    QCOMPARE(result.best_round, 1);
    QCOMPARE(result.best_score, 60.0);
    QVERIFY(apply_calls >= 3);
    bool saw_house_declaration_goal = false;
    for (const auto& request : provider.requests) {
      QVERIFY(request.goal.find("set_house_model") == std::string::npos);
      if (request.goal.find("set_house_declaration") != std::string::npos)
        saw_house_declaration_goal = true;
    }
    QVERIFY(saw_house_declaration_goal);
  }
  void reviewerKeepsSeededInitial() {
    FakeHouseProvider provider;
    const QJsonObject model{
        {QStringLiteral("house"), QStringLiteral("seed")},
        {QStringLiteral("footprint"),
         QJsonObject{{QStringLiteral("width"), 9000},
                     {QStringLiteral("depth"), 8000}}},
        {QStringLiteral("walls"),
         QJsonObject{{QStringLiteral("height"), 3000},
                     {QStringLiteral("thickness"), 250},
                     {QStringLiteral("finish"), QStringLiteral("plaster")}}},
        {QStringLiteral("roof"),
         QJsonObject{{QStringLiteral("ridge"), QStringLiteral("y")},
                     {QStringLiteral("rise"), 1500},
                     {QStringLiteral("overhang"), 500}}}};
    provider.responses.push_back(
        structural_judge_response(60, 60, "initial issue"));
    provider.responses.push_back(response_with_call(
        make_call("set_house_model",
                  QJsonObject{{QStringLiteral("model"), model}}, "seed_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    provider.responses.push_back(
        structural_judge_response(50, 40, "round issue"));
    sketchcad::house_ai::HouseAiState initial;
    initial.declaration = R"(house "initial"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
)";
    sketchcad::house_ai::HouseAiReviewer reviewer(
        provider, "review house", {"data:image/png;base64,AAAA"},
        validate_state, 70, 1, 1, {}, {}, initial,
        "data:image/png;base64,CCCC");
    const auto result = reviewer.run();
    QVERIFY(result.ok);
    QCOMPARE(result.best_score, 60.0);
    QCOMPARE(result.best_round, 0);
    QCOMPARE(result.rounds.size(), 1u);
    QVERIFY(!result.reached_target);
    QVERIFY(result.best_state.declaration == initial.declaration);
    QVERIFY(provider.requests.size() > 1);
    bool agent_saw_current_render = false;
    for (const auto& image : provider.requests[1].images) {
      if (image == "data:image/png;base64,CCCC")
        agent_saw_current_render = true;
    }
    QVERIFY(agent_saw_current_render);
  }

  void houseDeclarationReferenceToolReturnsExamples() {
    FakeHouseProvider provider;
    provider.responses.push_back(response_with_call(make_call(
        "house_decl_reference",
        QJsonObject{{QStringLiteral("section"), QStringLiteral("examples")}},
        "reference_call")));
    provider.responses.push_back(
        declaration_response("house \"r\"\nunits mm\nfootprint 6000 8000\n"
                             "walls height 3000 thickness 250 finish plaster\n",
                             "declaration_call"));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "house from photo", {});
    agent.set_apply_provider(
        [](const sketchcad::house_ai::HouseAiState& state) {
          return validate_state(state);
        });
    const auto result = agent.run(20);
    QVERIFY(result.ok);
    bool found = false;
    for (const auto& message : provider.requests[1].history) {
      if (message.role == "tool" && message.tool_call_id == "reference_call" &&
          message.content.find("footprint polygon") != std::string::npos &&
          message.content.find("roof_segment hip") != std::string::npos)
        found = true;
    }
    QVERIFY(found);
    const QString schema =
        QString::fromStdString(sketchcad::house_ai::details_tool_schema_json());
    QVERIFY(schema.contains(QStringLiteral("house_decl_reference")));
  }
  void runsSingleValidatedLoopWithAllTools() {
    FakeHouseProvider provider;
    sketchcad::ProviderResponse plan;
    plan.text = "plan";
    plan.calls = {make_call("set_facade_parameters",
                            QJsonObject{{QStringLiteral("wall_width"), 6000.0},
                                        {QStringLiteral("house_depth"), 8000.0},
                                        {QStringLiteral("floor_count"), 1}},
                            "plan_call")};
    provider.responses.push_back(plan);
    provider.responses.push_back(response_with_call(make_call(
        "set_facade_parameters",
        QJsonObject{{QStringLiteral("house_depth"), 9000.0}}, "change_plan")));
    provider.responses.push_back(response_with_call(make_call(
        "place_house_object",
        QJsonObject{{QStringLiteral("type_id"), QStringLiteral("column")},
                    {QStringLiteral("wall"), -1},
                    {QStringLiteral("x"), 1000.0},
                    {QStringLiteral("y"), 300.0},
                    {QStringLiteral("width"), 250.0},
                    {QStringLiteral("depth"), 250.0},
                    {QStringLiteral("height"), 3000.0},
                    {QStringLiteral("sill"), 0.0}},
        "object_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());

    std::vector<std::string> applied;
    sketchcad::house_ai::HouseAiAgent agent(
        provider, "house from photo",
        std::vector<std::string>{"data:image/png;base64,AAAA"});
    agent.set_apply_provider(
        [&applied](const sketchcad::house_ai::HouseAiState& state) {
          const sketchcad::house_ai::HouseAiApplyResult result =
              validate_state(state);
          if (result.ok) applied.push_back(state.arguments_json);
          return result;
        });
    const auto result = agent.run(60);
    QVERIFY(result.ok);
    QVERIFY(result.done);
    QVERIFY(!result.step_limit_reached);
    QCOMPARE(result.steps, 5);
    QCOMPARE(provider.requests.size(), 5u);
    QCOMPARE(applied.size(), 3u);

    const QString schema =
        QString::fromStdString(provider.requests.front().tool_schema_json);
    QVERIFY(schema.contains(QStringLiteral("set_house_declaration")));
    QVERIFY(schema.contains(QStringLiteral("house_decl_reference")));
    QVERIFY(!schema.contains(QStringLiteral("set_house_model")));
    QVERIFY(!schema.contains(QStringLiteral("set_facade_parameters")));
    QVERIFY(!schema.contains(QStringLiteral("place_house_object")));
    QVERIFY(!schema.contains(QStringLiteral("place_house_script_object")));
    const QString prompt =
        QString::fromStdString(provider.requests.front().system_prompt);
    QVERIFY(!prompt.contains(QStringLiteral("exactly once")));
    QVERIFY(!prompt.contains(QStringLiteral("set_house_model")));
    QVERIFY(!prompt.contains(QStringLiteral("set_facade_parameters")));
    QVERIFY(!prompt.contains(QStringLiteral("house_depth")));
    QVERIFY(prompt.contains(QStringLiteral("set_house_declaration")));
    QVERIFY(prompt.contains(QStringLiteral("photo sky partly_cloudy")));
    QVERIFY(prompt.contains(QStringLiteral("render snapshot")));
    QVERIFY(prompt.contains(QStringLiteral("columns 2..8")));
    QVERIFY(prompt.contains(QStringLiteral("param NAME = EXPRESSION")));
    QVERIFY(prompt.contains(QStringLiteral("components section")));
    QVERIFY(prompt.contains(QStringLiteral("component ID VERSION as ALIAS")));
    QVERIFY(prompt.contains(QStringLiteral("component_house")));
    QVERIFY(prompt.contains(QStringLiteral("build_house_from_measurements")));
    QVERIFY(prompt.contains(QStringLiteral("in PARENT use SLOT")));
    QVERIFY(prompt.contains(QStringLiteral("anchor ANCHOR")));
    QVERIFY(prompt.contains(QStringLiteral("bind NAME EXPR")));
    QVERIFY(prompt.contains(QStringLiteral("material SLOT MATERIAL")));
    QVERIFY(prompt.contains(QStringLiteral("Preserve every already-correct")));
    QVERIFY(prompt.contains(QStringLiteral("footprint polygon")));
    QVERIFY(prompt.contains(QStringLiteral("wall N")));
    QVERIFY(prompt.contains(QStringLiteral("roof_segment")));
    QVERIFY(prompt.contains(QStringLiteral("lean-to")));
    QVERIFY(prompt.contains(QStringLiteral("stoop front")));
    QVERIFY(prompt.contains(QStringLiteral("stoop wall N")));
    QVERIFY(prompt.contains(QStringLiteral("scene tree")));
    QVERIFY(prompt.contains(QStringLiteral("scene fence")));
    QVERIFY(prompt.contains(QStringLiteral("gable")));
    QVERIFY(prompt.contains(QStringLiteral("roof_trim")));
    QVERIFY(prompt.contains(QStringLiteral("gutters")));
    QVERIFY(prompt.contains(QStringLiteral("carport")));
    QVERIFY(prompt.contains(
        QStringLiteral("There is no door slot: use wood_frame")));
    QCOMPARE(provider.requests.front().images.size(), 1u);
    QCOMPARE(provider.requests[1].images.size(), 3u);
    for (const auto& request : provider.requests) {
      const QString request_schema =
          QString::fromStdString(request.tool_schema_json);
      QVERIFY(request_schema.contains(QStringLiteral("set_house_declaration")));
      QVERIFY(!request_schema.contains(QStringLiteral("set_house_model")));
      QVERIFY(!request_schema.contains(
          QStringLiteral("place_house_script_object")));
    }

    const QJsonObject final_json =
        QJsonDocument::fromJson(
            QByteArray::fromStdString(result.arguments_json))
            .object();
    QCOMPARE(final_json.value(QStringLiteral("house_depth")).toDouble(),
             9000.0);
    QCOMPARE(final_json.value(QStringLiteral("plan_objects")).toArray().size(),
             1);
  }

  void rejectsInvalidStepAndFeedsErrorBack() {
    FakeHouseProvider provider;
    provider.responses.push_back(response_with_call(
        make_call("set_facade_parameters",
                  QJsonObject{{QStringLiteral("wall_width"), 6000.0},
                              {QStringLiteral("house_depth"), 8000.0},
                              {QStringLiteral("floor_count"), 1}},
                  "plan_call")));
    sketchcad::ProviderResponse invalid;
    invalid.calls = {
        make_call("set_facade_parameters",
                  QJsonObject{{QStringLiteral("roof_height"), -100.0}},
                  "bad_roof"),
        make_call("set_facade_parameters",
                  QJsonObject{{QStringLiteral("wall_width"), 7777.0}},
                  "skipped_change")};
    provider.responses.push_back(invalid);
    provider.responses.push_back(response_with_call(make_call(
        "set_facade_parameters",
        QJsonObject{{QStringLiteral("roof_height"), 2500.0}}, "fixed_roof")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());

    bool rejected = false;
    int applies = 0;
    sketchcad::house_ai::HouseAiAgent agent(provider, "house", {});
    agent.set_apply_provider(
        [&rejected, &applies](const sketchcad::house_ai::HouseAiState& state) {
          ++applies;
          auto result = validate_state(state);
          if (!result.ok) rejected = true;
          return result;
        });
    const auto result = agent.run(60);
    QVERIFY(result.ok);
    QCOMPARE(provider.requests.size(), 5u);
    QCOMPARE(result.steps, 5);
    QVERIFY(rejected);
    QVERIFY(applies >= 3);
    QVERIFY(request_mentions(provider.requests[2], "ai_roof_invalid"));
    QVERIFY(has_tool_result(provider.requests[2], "bad_roof", false,
                            "ai_roof_invalid"));
    QVERIFY(has_tool_result(provider.requests[2], "skipped_change", false,
                            "not executed"));

    const QJsonObject final_json =
        QJsonDocument::fromJson(
            QByteArray::fromStdString(result.arguments_json))
            .object();
    QCOMPARE(final_json.value(QStringLiteral("roof_height")).toDouble(),
             2500.0);
    QCOMPARE(final_json.value(QStringLiteral("wall_width")).toDouble(), 6000.0);
  }

  void runsMoreThanSixSteps() {
    FakeHouseProvider provider;
    for (int i = 0; i < 8; ++i) {
      provider.responses.push_back(response_with_call(make_call(
          "set_facade_parameters",
          QJsonObject{{QStringLiteral("house_depth"), 8100.0 + i * 100.0}},
          "plan_" + std::to_string(i))));
    }
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "house", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(60);
    QVERIFY(result.ok);
    QVERIFY(result.done);
    QCOMPARE(result.steps, 10);
    QCOMPARE(provider.requests.size(), 10u);
    const QJsonObject final_json =
        QJsonDocument::fromJson(
            QByteArray::fromStdString(result.arguments_json))
            .object();
    QCOMPARE(final_json.value(QStringLiteral("house_depth")).toDouble(),
             8800.0);
  }

  void reportsStepLimit() {
    FakeHouseProvider provider;
    for (int i = 0; i < 5; ++i) {
      provider.responses.push_back(response_with_call(make_call(
          "set_facade_parameters",
          QJsonObject{{QStringLiteral("house_depth"), 8100.0 + i * 100.0}},
          "plan_" + std::to_string(i))));
    }
    sketchcad::house_ai::HouseAiAgent agent(provider, "house", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(3);
    QVERIFY(!result.ok);
    QVERIFY(!result.done);
    QVERIFY(result.step_limit_reached);
    QCOMPARE(result.steps, 3);
    QCOMPARE(provider.requests.size(), 3u);
    QVERIFY(!result.errors.empty());
  }

  void feedsDeclarationCompileErrorBack() {
    const std::string valid_a =
        "house \"simple\"\nunits mm\nfootprint 9000 10000\n"
        "walls height 5600 thickness 250 finish plaster\n"
        "roof gable ridge x rise 2600 overhang 500 center 0 thickness 180\n"
        "gable left\ngable right\n"
        "photo sky clear\nphoto light golden\nphoto grass olive\n"
        "photo trees 4\nphoto fence off\nphoto garden on\n"
        "photo environment garden\n";
    const std::string valid_b =
        "house \"simple\"\nunits mm\nfootprint 8000 9000\n"
        "walls height 5600 thickness 250 finish plaster\n"
        "roof gable ridge x rise 2600 overhang 500 center 0 thickness 180\n"
        "gable left\ngable right\n"
        "photo sky clear\nphoto light golden\nphoto grass olive\n"
        "photo trees 4\nphoto fence off\nphoto garden on\n"
        "photo environment garden\n";
    FakeHouseProvider provider;
    provider.responses.push_back(
        declaration_response("house \"broken\"\n", "broken_decl"));
    provider.responses.push_back(declaration_response(valid_a, "decl_a"));
    provider.responses.push_back(response_with_call(
        make_call("set_facade_parameters",
                  QJsonObject{{QStringLiteral("wall_width"), 4000.0},
                              {QStringLiteral("house_depth"), 8000.0}},
                  "plan_after_decl")));
    provider.responses.push_back(declaration_response(valid_b, "decl_b"));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());

    int declarations_applied = 0;
    sketchcad::house_ai::HouseAiAgent agent(provider, "script house", {});
    agent.set_apply_provider(
        [&declarations_applied](
            const sketchcad::house_ai::HouseAiState& state) {
          if (!state.declaration.empty()) ++declarations_applied;
          return validate_state(state);
        });
    const auto result = agent.run(60);
    QVERIFY(result.ok);
    QCOMPARE(result.steps, 6);
    QCOMPARE(provider.requests.size(), 6u);
    QCOMPARE(declarations_applied, 2);
    QVERIFY(request_mentions(provider.requests[1], "footprint"));
    QVERIFY(has_tool_result(provider.requests[3], "plan_after_decl", false,
                            "declaration_active"));
    QVERIFY(result.declaration.find("footprint 8000 9000") !=
            std::string::npos);
    QVERIFY(result.arguments_json.empty());
    const QString schema =
        QString::fromStdString(provider.requests.front().tool_schema_json);
    QVERIFY(schema.contains(QStringLiteral("set_house_declaration")));
    QVERIFY(!schema.contains(QStringLiteral("set_house_model")));
  }

  void placesHouseScriptObject() {
    FakeHouseProvider provider;
    provider.responses.push_back(response_with_call(
        make_call("set_facade_parameters",
                  QJsonObject{{QStringLiteral("wall_width"), 6000.0},
                              {QStringLiteral("house_depth"), 8000.0},
                              {QStringLiteral("floor_count"), 1}},
                  "plan_call")));
    const QJsonObject args{
        {QStringLiteral("script"), QStringLiteral("cube([1000,1000,1000]);")},
        {QStringLiteral("x"), 3000.0},
        {QStringLiteral("y"), 4000.0},
        {QStringLiteral("width"), 1000.0},
        {QStringLiteral("depth"), 1000.0},
        {QStringLiteral("height"), 1000.0},
        {QStringLiteral("sill"), 0.0}};
    provider.responses.push_back(response_with_call(
        make_call("place_house_script_object", args, "script_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "custom object", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(60);
    QVERIFY(result.ok);
    const QJsonObject final_json =
        QJsonDocument::fromJson(
            QByteArray::fromStdString(result.arguments_json))
            .object();
    const QJsonArray objects =
        final_json.value(QStringLiteral("plan_objects")).toArray();
    QCOMPARE(objects.size(), 1);
    QCOMPARE(
        objects.at(0).toObject().value(QStringLiteral("type_id")).toString(),
        QStringLiteral("script_object"));
    QVERIFY(objects.at(0)
                .toObject()
                .value(QStringLiteral("script"))
                .toString()
                .contains("cube"));
    QVERIFY(provider.requests.front().tool_schema_json.find(
                "place_house_script_object") == std::string::npos);
  }

  void placesHouseWallScriptObject() {
    FakeHouseProvider provider;
    provider.responses.push_back(response_with_call(
        make_call("set_facade_parameters",
                  QJsonObject{{QStringLiteral("wall_width"), 6000.0},
                              {QStringLiteral("house_depth"), 8000.0},
                              {QStringLiteral("floor_count"), 1}},
                  "plan_call")));
    const QJsonObject args{
        {QStringLiteral("script"), QStringLiteral("cube([1000,1000,100]);")},
        {QStringLiteral("placement"), QStringLiteral("wall")},
        {QStringLiteral("wall"), 0},
        {QStringLiteral("offset"), 1000.0},
        {QStringLiteral("width"), 1000.0},
        {QStringLiteral("height"), 1000.0},
        {QStringLiteral("sill"), 500.0}};
    provider.responses.push_back(response_with_call(
        make_call("place_house_script_object", args, "script_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "wall bracket", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(60);
    QVERIFY(result.ok);
    const QJsonObject final_json =
        QJsonDocument::fromJson(
            QByteArray::fromStdString(result.arguments_json))
            .object();
    const QJsonArray objects =
        final_json.value(QStringLiteral("plan_objects")).toArray();
    QCOMPARE(objects.size(), 1);
    const QJsonObject object = objects.at(0).toObject();
    QCOMPARE(object.value(QStringLiteral("type_id")).toString(),
             QStringLiteral("script_wall_object"));
    QCOMPARE(object.value(QStringLiteral("wall")).toInt(), 0);
    QCOMPARE(object.value(QStringLiteral("offset")).toDouble(), 1000.0);
  }

  void placesMultiSolidHouseScriptObject() {
    FakeHouseProvider provider;
    provider.responses.push_back(response_with_call(
        make_call("set_facade_parameters",
                  QJsonObject{{QStringLiteral("wall_width"), 6000.0},
                              {QStringLiteral("house_depth"), 8000.0},
                              {QStringLiteral("floor_count"), 1}},
                  "plan_call")));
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
    provider.responses.push_back(response_with_call(
        make_call("place_house_script_object", args, "script_call")));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "two blocks", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(60);
    QVERIFY(result.ok);
    const QJsonObject final_json =
        QJsonDocument::fromJson(
            QByteArray::fromStdString(result.arguments_json))
            .object();
    QCOMPARE(final_json.value(QStringLiteral("plan_objects")).toArray().size(),
             1);
  }

  void savesMeasurementsForNextStep() {
    FakeHouseProvider provider;
    QJsonObject roof;
    roof[QStringLiteral("kind")] = QStringLiteral("gable");
    QJsonObject measurements;
    measurements[QStringLiteral("width")] = 5000.0;
    measurements[QStringLiteral("depth")] = 6000.0;
    measurements[QStringLiteral("storeys")] = 1.0;
    measurements[QStringLiteral("wall_height")] = 3000.0;
    measurements[QStringLiteral("roof")] = roof;
    provider.responses.push_back(response_with_call(
        make_call("set_house_measurements", measurements, "m1")));
    provider.responses.push_back(declaration_response(
        "house \"measured\"\nunits mm\nfootprint 5000 6000\n"
        "walls height 3000 thickness 250 finish plaster\n",
        "d1"));
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "measure photo", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(10);
    QVERIFY2(result.ok, qPrintable(QString::fromStdString(
                           result.errors.empty() ? "" : result.errors.front())));
    QCOMPARE(result.measurements_json,
             QJsonDocument(measurements)
                 .toJson(QJsonDocument::Compact)
                 .toStdString());
    QVERIFY(provider.requests.size() >= 3u);
    QVERIFY(provider.requests[1].observation_json.find("5000") !=
            std::string::npos);
    QVERIFY(provider.requests[0].tool_schema_json.find(
                "set_house_measurements") != std::string::npos);
  }

  void buildsFromMeasurements() {
    FakeHouseProvider provider;
    QJsonObject roof;
    roof[QStringLiteral("kind")] = QStringLiteral("gable");
    QJsonObject measurements;
    measurements[QStringLiteral("width")] = 5000.0;
    measurements[QStringLiteral("depth")] = 6000.0;
    measurements[QStringLiteral("storeys")] = 1.0;
    measurements[QStringLiteral("wall_height")] = 3000.0;
    measurements[QStringLiteral("roof")] = roof;
    provider.responses.push_back(response_with_call(
        make_call("set_house_measurements", measurements, "m1")));
    provider.responses.push_back(response_with_call(
        make_call("build_house_from_measurements", QJsonObject{}, "b1")));
    provider.responses.push_back(done_response());
    sketchcad::house_ai::HouseAiAgent agent(provider, "measure and build", {});
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(10);
    QVERIFY2(result.ok, qPrintable(QString::fromStdString(
                           result.errors.empty() ? "" : result.errors.front())));
    QVERIFY(result.declaration.find("component roof.gable_y") !=
            std::string::npos);
    QCOMPARE(result.measurements_json,
             QJsonDocument(measurements)
                 .toJson(QJsonDocument::Compact)
                 .toStdString());
    bool requested = false;
    for (const auto& request : provider.requests) {
      if (request.tool_schema_json.find("build_house_from_measurements") !=
          std::string::npos)
        requested = true;
    }
    QVERIFY(requested);
  }

  void usesHouseDeclarationTool() {
    FakeHouseProvider provider;
    const std::string declaration =
        "house \"simple\"\nunits mm\nfootprint 9000 10000\n"
        "walls height 5600 thickness 250 finish plaster\n"
        "roof gable ridge x rise 2600 overhang 500 center 0 thickness 180\n"
        "gable left\ngable right\n"
        "photo sky clear\nphoto light golden\nphoto grass olive\n"
        "photo trees 4\nphoto fence off\nphoto garden on\n"
        "photo environment garden\n";
    provider.responses.push_back(declaration_response(declaration, "decl"));
    provider.responses.push_back(done_response());
    provider.responses.push_back(done_response());
    int progress = 0;
    sketchcad::house_ai::HouseAiAgent agent(
        provider, "simple house", {},
        [&progress](const sketchcad::AgentStep&) { ++progress; });
    agent.set_apply_provider(validate_state);
    const auto result = agent.run(60);
    QVERIFY(result.ok);
    QVERIFY(result.declaration.find("roof gable ridge x") != std::string::npos);
    QVERIFY(result.arguments_json.empty());
    QVERIFY(result.declaration.find("photo sky clear") != std::string::npos);
    QCOMPARE(provider.requests.size(), 3u);
    QVERIFY(provider.requests.front().tool_schema_json.find(
                "set_house_declaration") != std::string::npos);
    QVERIFY(provider.requests.front().tool_schema_json.find(
                "set_house_model") == std::string::npos);
    QVERIFY(progress >= 1);
  }
};

QTEST_MAIN(HouseAiAgentTest)
#include "house_ai_agent_test.moc"
