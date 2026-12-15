#include "sketchcad/ai_provider.h"

#include <gtest/gtest.h>

#include "sketchcad/sketch_profile.h"

#include <algorithm>
#include <locale>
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

ProviderResponse plate_response() {
  ProviderResponse response;
  response.done = true;
  response.text = "plate complete";
  response.calls = {
      {"sketch_create", R"({"name":"S1","plane":"xy"})"},
      {"sketch_rectangle",
       R"({"sketch":"S1","x":0,"y":0,"width":60,"height":40})"},
      {"feature_extrude", R"({"sketch":"S1","height":16,"name":"B1"})"},
      {"sketch_create_on_body",
       R"({"name":"S2","body":"B1","face":"top"})"},
      {"sketch_circle", R"({"sketch":"S2","x":0,"y":0,"radius":6})"},
      {"feature_cut_through", R"({"sketch":"S2","name":"C1"})"},
  };
  return response;
}

ProviderResponse cube_response() {
  ProviderResponse response = plate_response();
  response.text = "cube complete";
  response.calls = {
      {"sketch_create", R"({"name":"S1","plane":"xy"})"},
      {"sketch_rectangle",
       R"({"sketch":"S1","x":0,"y":0,"width":30,"height":30})"},
      {"feature_extrude", R"({"sketch":"S1","height":30,"name":"B1"})"},
      {"feature_fillet_all", R"({"radius":3,"name":"F1"})"},
      {"sketch_create_on_body",
       R"({"name":"S2","body":"F1","face":"right"})"},
      {"sketch_circle", R"({"sketch":"S2","x":0,"y":0,"radius":6})"},
      {"feature_cut_through", R"({"sketch":"S2","name":"C1"})"},
      {"sketch_create_on_body",
       R"({"name":"S3","body":"C1","face":"top"})"},
      {"sketch_circle", R"({"sketch":"S3","x":0,"y":0,"radius":4})"},
      {"feature_cut_depth", R"({"sketch":"S3","depth":1,"name":"C2"})"},
  };
  return response;
}

ModelSession base_with_top_sketch() {
  ModelSession session;
  EXPECT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  EXPECT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 60, 40}).ok);
  EXPECT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 16}).ok);
  EXPECT_TRUE(session.apply(CreateSketchTool{
      "S2", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  EXPECT_TRUE(session.apply(AddCircleTool{"S2", 0, 0, 6}).ok);
  return session;
}

TEST(AiProvider, SchemaJsonContainsAllTools) {
  const auto schema = tool_schema_json();
  for (const auto* name : {"sketch_create", "sketch_create_on_body",
                           "sketch_rectangle", "sketch_circle",
                           "sketch_line", "sketch_polyline", "sketch_arc",
                           "feature_extrude", "feature_cut_through",
                           "feature_cut_depth", "feature_fillet_all",
                           "feature_fillet_edges", "set_parameter",
                           "sketch_honeycomb"})
    EXPECT_NE(schema.find(name), std::string::npos) << name;
  EXPECT_NE(schema.find("\"required\""), std::string::npos);
}

TEST(AiProvider, ParsesEveryToolCall) {
  auto plane = parse_tool_call(
      "sketch_create", R"({"name":"S1","plane":"xy"})");
  ASSERT_TRUE(plane.ok) << plane.error;
  const auto* sketch = std::get_if<CreateSketchTool>(&*plane.tool);
  ASSERT_TRUE(sketch);
  EXPECT_EQ(sketch->name, "S1");
  EXPECT_EQ(sketch->support.kind, SketchSupportRef::Kind::kPlane);
  EXPECT_EQ(sketch->support.datum, SketchPlane::kXy);

  auto body = parse_tool_call(
      "sketch_create_on_body",
      R"({"name":"S2","body":"B1","face":"right"})");
  ASSERT_TRUE(body.ok) << body.error;
  const auto* body_sketch = std::get_if<CreateSketchTool>(&*body.tool);
  ASSERT_TRUE(body_sketch);
  EXPECT_EQ(body_sketch->support.kind, SketchSupportRef::Kind::kBody);
  EXPECT_EQ(body_sketch->support.body, "B1");
  EXPECT_EQ(body_sketch->support.face, BodyFace::kRight);

  auto rectangle = parse_tool_call(
      "sketch_rectangle",
      R"({"sketch":"S1","x":1,"y":2,"width":3,"height":4})");
  ASSERT_TRUE(rectangle.ok) << rectangle.error;
  const auto* rect = std::get_if<AddRectangleTool>(&*rectangle.tool);
  ASSERT_TRUE(rect);
  EXPECT_EQ(rect->sketch, "S1");
  EXPECT_DOUBLE_EQ(rect->width, 3);

  auto circle = parse_tool_call(
      "sketch_circle", R"({"sketch":"S1","x":1,"y":2,"radius":3})");
  ASSERT_TRUE(circle.ok) << circle.error;
  EXPECT_TRUE(std::holds_alternative<AddCircleTool>(*circle.tool));

  auto line = parse_tool_call(
      "sketch_line",
      R"({"sketch":"S1","x1":0,"y1":0,"x2":10,"y2":5})");
  ASSERT_TRUE(line.ok) << line.error;
  const auto* segment = std::get_if<AddLineTool>(&*line.tool);
  ASSERT_TRUE(segment);
  EXPECT_DOUBLE_EQ(segment->x2, 10);
  EXPECT_DOUBLE_EQ(segment->y2, 5);

  auto polyline = parse_tool_call(
      "sketch_polyline",
      R"({"sketch":"S1","points":[[0,0],[10,0],[5,5]],"closed":true})");
  ASSERT_TRUE(polyline.ok) << polyline.error;
  const auto* poly = std::get_if<AddPolylineTool>(&*polyline.tool);
  ASSERT_TRUE(poly);
  EXPECT_TRUE(poly->closed);
  ASSERT_EQ(poly->points.size(), 3u);
  EXPECT_DOUBLE_EQ(poly->points[2][1], 5);

  auto open_polyline = parse_tool_call(
      "sketch_polyline", R"({"sketch":"S1","points":[[0,0],[10,0]]})");
  ASSERT_TRUE(open_polyline.ok) << open_polyline.error;
  EXPECT_FALSE(std::get<AddPolylineTool>(*open_polyline.tool).closed);

  auto arc = parse_tool_call(
      "sketch_arc",
      R"({"sketch":"S1","x":0,"y":0,"radius":5,"start_degrees":0,"sweep_degrees":90})");
  ASSERT_TRUE(arc.ok) << arc.error;
  const auto* curved = std::get_if<AddArcTool>(&*arc.tool);
  ASSERT_TRUE(curved);
  EXPECT_DOUBLE_EQ(curved->radius, 5);
  EXPECT_DOUBLE_EQ(curved->sweep_degrees, 90);

  auto extrude = parse_tool_call(
      "feature_extrude", R"({"sketch":"S1","height":10,"name":"B1"})");
  ASSERT_TRUE(extrude.ok) << extrude.error;
  const auto* extrusion = std::get_if<ExtrudeTool>(&*extrude.tool);
  ASSERT_TRUE(extrusion);
  EXPECT_EQ(extrusion->name, "B1");
  EXPECT_DOUBLE_EQ(extrusion->height.millimetres(), 10);
  EXPECT_FALSE(extrusion->inward);

  auto inward = parse_tool_call(
      "feature_extrude", R"({"sketch":"S1","height":10,"inward":true})");
  ASSERT_TRUE(inward.ok) << inward.error;
  const auto* inward_extrusion = std::get_if<ExtrudeTool>(&*inward.tool);
  ASSERT_TRUE(inward_extrusion);
  EXPECT_TRUE(inward_extrusion->inward);

  auto anonymous = parse_tool_call("feature_extrude",
                                   R"({"sketch":"S1","height":10})");
  ASSERT_TRUE(anonymous.ok) << anonymous.error;
  EXPECT_TRUE(std::get<ExtrudeTool>(*anonymous.tool).name.empty());

  auto through = parse_tool_call("feature_cut_through",
                                 R"({"sketch":"S2","name":"C1"})");
  ASSERT_TRUE(through.ok) << through.error;
  EXPECT_TRUE(std::holds_alternative<CutThroughTool>(*through.tool));

  auto depth = parse_tool_call(
      "feature_cut_depth", R"({"sketch":"S2","depth":2,"name":"C2"})");
  ASSERT_TRUE(depth.ok) << depth.error;
  const auto* bounded = std::get_if<CutDepthTool>(&*depth.tool);
  ASSERT_TRUE(bounded);
  EXPECT_DOUBLE_EQ(bounded->depth.millimetres(), 2);

  auto fillet_all =
      parse_tool_call("feature_fillet_all", R"({"radius":2,"name":"F1"})");
  ASSERT_TRUE(fillet_all.ok) << fillet_all.error;
  EXPECT_TRUE(std::holds_alternative<FilletAllTool>(*fillet_all.tool));

  auto fillet_edges = parse_tool_call(
      "feature_fillet_edges",
      R"({"radius":2,"name":"F2","edges":[[0,0,0,0,0,1]]})");
  ASSERT_TRUE(fillet_edges.ok) << fillet_edges.error;
  const auto* selected = std::get_if<FilletEdgesTool>(&*fillet_edges.tool);
  ASSERT_TRUE(selected);
  ASSERT_EQ(selected->edges.size(), 1u);
  EXPECT_DOUBLE_EQ(selected->edges.front()[5], 1);
}


TEST(AiProvider, ParsesSetParameterAndFormulaLengths) {
  auto parameter =
      parse_tool_call("set_parameter", R"({"name":"h","expression":"8"})");
  ASSERT_TRUE(parameter.ok) << parameter.error;
  const auto* set = std::get_if<SetParameterTool>(&*parameter.tool);
  ASSERT_TRUE(set);
  EXPECT_EQ(set->name, "h");
  EXPECT_EQ(set->expression, "8");

  auto formula = parse_tool_call(
      "feature_extrude", R"({"sketch":"S1","height":"h*2"})");
  ASSERT_TRUE(formula.ok) << formula.error;
  const auto* extrude = std::get_if<ExtrudeTool>(&*formula.tool);
  ASSERT_TRUE(extrude);
  EXPECT_TRUE(extrude->height.is_expression());
  EXPECT_EQ(extrude->height.expression(), "h*2");

  auto literal =
      parse_tool_call("feature_extrude", R"({"sketch":"S1","height":16})");
  ASSERT_TRUE(literal.ok) << literal.error;
  EXPECT_FALSE(std::get<ExtrudeTool>(*literal.tool).height.is_expression());

  auto depth = parse_tool_call(
      "feature_cut_depth", R"({"sketch":"S2","depth":"h/2"})");
  ASSERT_TRUE(depth.ok) << depth.error;
  EXPECT_TRUE(std::get<CutDepthTool>(*depth.tool).depth.is_expression());

  const auto schema = tool_schema_json();
  EXPECT_NE(schema.find("\"set_parameter\""), std::string::npos);
}

TEST(AiProvider, RejectsMalformedCalls) {
  for (const auto& [name, json] : std::vector<std::pair<std::string, std::string>>{
           {"unknown", R"({})"},
           {"feature_extrude", R"({)"},
           {"feature_extrude", R"({"height":10})"},
           {"feature_extrude", R"({"sketch":"S1","height":""})"},
           {"feature_extrude", R"({"sketch":"S1","height":"   "})"},
           {"set_parameter", R"({"name":1,"expression":"2"})"},
           {"set_parameter", R"({"name":"h"})"},
           {"sketch_rectangle",
            R"({"sketch":"S1","x":0,"y":0,"width":-1,"height":4})"},
           {"sketch_line", R"({"sketch":"S1","x1":1,"y1":1,"x2":1,"y2":1})"},
           {"sketch_line", R"({"sketch":"S1","x1":0,"y1":0,"x2":10})"},
           {"sketch_polyline", R"({"sketch":"S1","points":[[0,0]],"closed":false})"},
           {"sketch_polyline",
            R"({"sketch":"S1","points":[[0,0],[1,1]],"closed":true})"},
           {"sketch_polyline",
            R"({"sketch":"S1","points":[[0,0],[1,"1"]],"closed":false})"},
           {"sketch_arc",
            R"({"sketch":"S1","x":0,"y":0,"radius":5,"start_degrees":0,"sweep_degrees":0})"},
           {"sketch_arc",
            R"({"sketch":"S1","x":0,"y":0,"radius":-5,"start_degrees":0,"sweep_degrees":90})"},
           {"feature_fillet_edges",
            R"({"radius":2,"edges":[[0,0,0,0,0]]})"},
           {"feature_extrude",
            R"({"sketch":"S1","height":10,"unexpected":1})"}}) {
    const auto parsed = parse_tool_call(name, json);
    EXPECT_FALSE(parsed.ok) << name << " " << json;
    EXPECT_FALSE(parsed.error.empty());
    EXPECT_FALSE(parsed.tool);
  }
}

TEST(AiProvider, ObservationJsonUsesDotUnderCommaLocale) {
  struct Comma : std::numpunct<char> {
    char do_decimal_point() const override { return ','; }
  };
  struct Restore {
    std::locale saved = std::locale();
    ~Restore() { std::locale::global(saved); }
  } restore;
  std::locale::global(std::locale(std::locale(), new Comma));
  ModelSession session;
  const GeometryObservation geometry{1.5, {0, 0, 0, 1.5, 2.0, 3.0}, 1};
  const auto json = observation_json(session.observe(geometry));
  EXPECT_NE(json.find("\"volume\":1.5"), std::string::npos) << json;
  EXPECT_EQ(json.find("1,5"), std::string::npos) << json;
}

TEST(AiProvider, ObservationJsonIncludesExactDimensions) {
  ModelSession session;
  const GeometryObservation geometry{96000.0, {0, 0, 0, 80, 60, 20}, 1};
  const auto json = observation_json(session.observe(geometry));
  EXPECT_NE(json.find("\"dimensions\""), std::string::npos) << json;
  EXPECT_NE(json.find("\"overall_x\""), std::string::npos) << json;
  EXPECT_NE(json.find("\"value\":80"), std::string::npos) << json;
}

TEST(AiProvider, InitialGeometrySeedsTheFirstRequestDimensions) {
  ProviderResponse done;
  done.done = true;
  done.text = "done";
  ScriptedProvider provider({done});
  ModelSession session;
  ASSERT_TRUE(session.apply(ScriptImportTool{"cube([80,60,20]);", 0}).ok);
  AiModelAgent agent(provider, session);
  agent.set_initial_geometry(
      GeometryObservation{96000.0, {0, 0, 0, 80, 60, 20}, 1});
  const auto result = agent.run("inspect", 2);
  ASSERT_TRUE(result.ok) << result.text;
  ASSERT_EQ(provider.requests.size(), 1u);
  const auto& observation = provider.requests[0].observation_json;
  EXPECT_NE(observation.find("\"overall_x\""), std::string::npos)
      << observation;
  EXPECT_NE(observation.find("\"value\":80"), std::string::npos)
      << observation;
}

TEST(AiProvider, AgentAttachesDrawingBeforeShadedRender) {
  ProviderResponse first;
  first.calls = {
      {"solid_primitive",
       R"({"shape":"ellipsoid","x":0,"y":0,"z":10,"rx":5,"ry":4,"rz":3})"}};
  ProviderResponse done;
  done.done = true;
  done.text = "done";
  ScriptedProvider provider({first, done});
  ModelSession session;
  AiModelAgent agent(provider, session);
  agent.set_drawing_provider([]() -> std::optional<std::string> {
    return std::string("data:image/png;base64,DRAW");
  });
  agent.set_snapshot_provider([]() -> std::optional<std::string> {
    return std::string("data:image/png;base64,RENDER");
  });
  const auto result = agent.run("build an ellipsoid", 4);
  ASSERT_TRUE(result.ok) << result.text;
  ASSERT_EQ(provider.requests.size(), 2u);
  for (const auto& request : provider.requests) {
    ASSERT_EQ(request.images.size(), 2u);
    EXPECT_EQ(request.images[0], "data:image/png;base64,DRAW");
    EXPECT_EQ(request.images[1], "data:image/png;base64,RENDER");
  }
}

TEST(AiProvider, AgentBuildsPlateFromOneMockResponse) {
  ScriptedProvider provider({plate_response()});
  ModelSession session;
  AiModelAgent agent(provider, session);
  const auto result = agent.run("plate 60x40x16 with a top hole");
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_TRUE(result.done);
  EXPECT_EQ(result.steps, 1);
  EXPECT_EQ(session.definition().features.size(), 4u);
  ASSERT_EQ(provider.requests.size(), 1u);
  EXPECT_EQ(provider.requests.front().goal,
            "plate 60x40x16 with a top hole");
  EXPECT_NE(provider.requests.front().tool_schema_json.find("feature_cut_depth"),
            std::string::npos);
  EXPECT_NE(provider.requests.front().observation_json.find("features"),
            std::string::npos);
  EXPECT_NE(provider.requests.front().observation_json.find("structurally_valid"),
            std::string::npos);
}

TEST(AiProvider, ProgressReportsEachToolStep) {
  ScriptedProvider provider({plate_response()});
  ModelSession session;
  std::vector<AgentStep> steps;
  AiModelAgent agent(provider, session, {},
                     [&](const AgentStep& step) { steps.push_back(step); });
  const auto result = agent.run("plate", 4);
  ASSERT_TRUE(result.ok) << result.text;
  ASSERT_EQ(steps.size(), 6u);
  for (const auto& step : steps) {
    EXPECT_FALSE(step.tool.empty());
    EXPECT_TRUE(step.ok) << step.error;
  }
  EXPECT_EQ(steps.back().tool, "feature_cut_through");
  EXPECT_EQ(steps.back().name, "C1");
}



TEST(AiProvider, ParsesMirrorAndPattern) {
  const auto mirror = parse_tool_call("solid_mirror", R"({"axis":"x"})");
  ASSERT_TRUE(mirror.ok) << mirror.error;
  EXPECT_EQ(std::get<MirrorTool>(*mirror.tool).axis, PrimitiveAxis::kX);
  const auto fallback = parse_tool_call("solid_mirror", "{}");
  ASSERT_TRUE(fallback.ok) << fallback.error;
  EXPECT_EQ(std::get<MirrorTool>(*fallback.tool).axis, PrimitiveAxis::kX);
  const auto pattern = parse_tool_call(
      "solid_pattern", R"({"count_x":2,"count_y":2,"step_x":12,"step_y":8})");
  ASSERT_TRUE(pattern.ok) << pattern.error;
  const auto& value = std::get<PatternTool>(*pattern.tool);
  EXPECT_EQ(value.count_x, 2);
  EXPECT_EQ(value.count_y, 2);
  EXPECT_DOUBLE_EQ(value.step_x, 12);
  EXPECT_DOUBLE_EQ(value.step_y, 8);
  EXPECT_FALSE(
      parse_tool_call("solid_pattern", R"({"count_x":0,"step_x":1})").ok);
  EXPECT_FALSE(
      parse_tool_call("solid_mirror", R"({"axis":"w"})").ok);
}

TEST(AiProvider, ParsesPrimitiveRotation) {
  const auto parsed = parse_tool_call(
      "solid_primitive",
      R"({"shape":"ellipsoid","x":0,"y":-12,"z":24,"rx":8,"ry":4,"rz":8,
          "rot_x":0,"rot_y":30,"rot_z":-15})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto& tool = std::get<AddEllipsoidTool>(*parsed.tool);
  EXPECT_DOUBLE_EQ(tool.rotation[0], 0);
  EXPECT_DOUBLE_EQ(tool.rotation[1], 30);
  EXPECT_DOUBLE_EQ(tool.rotation[2], -15);
  const auto bad = parse_tool_call(
      "solid_primitive",
      R"({"shape":"ellipsoid","x":0,"y":0,"z":0,"rx":8,"ry":4,"rz":8,
          "rot_y":4000})");
  EXPECT_FALSE(bad.ok);
  EXPECT_NE(bad.error.find("rotation"), std::string::npos);
}

TEST(AiProvider, AgentAttachesTheCurrentModelSnapshot) {
  ProviderResponse first;
  first.calls = {
      {"solid_primitive",
       R"({"shape":"ellipsoid","x":0,"y":0,"z":10,"rx":5,"ry":4,"rz":3})"}};
  ProviderResponse done;
  done.done = true;
  done.text = "done";
  ScriptedProvider provider({first, done});
  ModelSession session;
  AiModelAgent agent(provider, session);
  int snapshots = 0;
  agent.set_snapshot_provider([&]() -> std::optional<std::string> {
    if (snapshots++ == 0) return std::nullopt;  // no body before step 1
    return std::string("data:image/png;base64,current");
  });
  const auto result = agent.run("build an ellipsoid", 4);
  EXPECT_TRUE(result.ok);
  ASSERT_GE(provider.requests.size(), 2u);
  EXPECT_TRUE(provider.requests[0].images.empty());
  ASSERT_FALSE(provider.requests[1].images.empty());
  EXPECT_EQ(provider.requests[1].images.back(),
            "data:image/png;base64,current");
}

TEST(AiProvider, AgentBuildsCubeFromOneMockResponse) {
  ScriptedProvider provider({cube_response()});
  ModelSession session;
  AiModelAgent agent(provider, session);
  const auto result = agent.run("rounded cube with a side hole", 4);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_EQ(result.steps, 1);
  EXPECT_EQ(session.definition().features.size(), 7u);
  EXPECT_TRUE(std::holds_alternative<PartBoundedCut>(
      session.definition().features.back().operation));
}

TEST(AiProvider, AgentFeedsBackAnInvalidStepAndRetries) {
  ProviderResponse bad;
  bad.calls = {{"feature_cut_depth", R"({"sketch":"S2","depth":0})"}};
  ProviderResponse good;
  good.done = true;
  good.text = "repaired";
  good.calls = {{"feature_cut_depth",
                 R"({"sketch":"S2","depth":2,"name":"C1"})"}};
  ScriptedProvider provider({bad, good});
  ModelSession session = base_with_top_sketch();
  AiModelAgent agent(provider, session);
  const auto result = agent.run("cut a 2 mm pocket", 3);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_EQ(result.steps, 2);
  EXPECT_EQ(result.errors.size(), 1u);
  ASSERT_EQ(provider.requests.size(), 2u);
  ASSERT_EQ(provider.requests[1].feedback.size(), 1u);
  EXPECT_NE(provider.requests[1].feedback.front().find("depth"),
            std::string::npos);
  ASSERT_TRUE(session.find("C1"));
  EXPECT_EQ(session.definition().features.size(), 4u);
}

TEST(AiProvider, AgentRollsBackRejectedGeometryAndRetries) {
  ProviderResponse first;
  first.calls = {
      {"sketch_create", R"({"name":"S1","plane":"xy"})"},
      {"sketch_rectangle",
       R"({"sketch":"S1","x":0,"y":0,"width":60,"height":40})"},
      {"feature_extrude", R"({"sketch":"S1","height":16,"name":"B1"})"}};
  ProviderResponse second;
  second.done = true;
  second.calls = {
      {"feature_extrude", R"({"sketch":"S1","height":16,"name":"B1"})"}};
  ScriptedProvider provider({first, second});
  ModelSession session;
  int rejected = 0;
  const auto validator = [&](const PartDefinition& part) -> GeometryCheck {
    if (part.features.size() >= 2 && rejected++ == 0)
      return {false, "simulated bad solid", std::nullopt};
    return {true, {}, GeometryObservation{100.0, {0, 0, 0, 60, 40, 16}, 1}};
  };
  AiModelAgent agent(provider, session, validator);
  const auto result = agent.run("plate", 3);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_EQ(result.steps, 2);
  EXPECT_EQ(result.errors.size(), 1u);
  EXPECT_EQ(session.definition().features.size(), 2u);
  ASSERT_EQ(provider.requests.size(), 2u);
  EXPECT_NE(provider.requests[1].observation_json.find("volume"),
            std::string::npos);
  ASSERT_TRUE(result.observation.geometry);
  EXPECT_DOUBLE_EQ(result.observation.geometry->volume, 100.0);
}

TEST(AiProvider, AgentStopsAtStepLimit) {
  ProviderResponse bad;
  bad.calls = {{"feature_cut_depth", R"({"sketch":"S2","depth":0})"}};
  ScriptedProvider provider({bad, bad, bad});
  ModelSession session = base_with_top_sketch();
  AiModelAgent agent(provider, session);
  const auto result = agent.run("impossible pocket", 2);
  EXPECT_FALSE(result.ok);
  EXPECT_FALSE(result.done);
  EXPECT_TRUE(result.step_limit_reached);
  EXPECT_EQ(result.steps, 2);
  EXPECT_EQ(result.errors.size(), 2u);
  EXPECT_EQ(session.definition().features.size(), 3u);
}


TEST(AiProvider, SchemaJsonContainsScriptImport) {
  const std::string schema = tool_schema_json();
  EXPECT_NE(schema.find("\"script_import\""), std::string::npos);
}

TEST(AiProvider, TextSchemaExposesAnOptionalBody) {
  const std::string schema = tool_schema_json();
  const auto text = schema.find("\"feature_text\"");
  ASSERT_NE(text, std::string::npos);
  EXPECT_NE(schema.find("\"body\"", text), std::string::npos);
}

TEST(AiProvider, ParsesScriptImport) {
  const auto parsed = parse_tool_call(
      "script_import",
      R"({"script":"cube([10, 10, 10]);","solid":1})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* tool = std::get_if<ScriptImportTool>(&*parsed.tool);
  ASSERT_TRUE(tool);
  EXPECT_EQ(tool->script, "cube([10, 10, 10]);");
  EXPECT_EQ(tool->solid, 1);
}

TEST(AiProvider, ScriptImportDefaultsToTheFirstSolid) {
  const auto parsed =
      parse_tool_call("script_import", R"({"script":"cube([10,10,10]);"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* tool = std::get_if<ScriptImportTool>(&*parsed.tool);
  ASSERT_TRUE(tool);
  EXPECT_EQ(tool->solid, 0);
}

TEST(AiProvider, RejectsInvalidScriptImports) {
  EXPECT_FALSE(parse_tool_call("script_import", R"({"script":""})").ok);
  EXPECT_FALSE(parse_tool_call(
                   "script_import", R"({"script":"cube([1,2,3);"})")
                   .ok);
  EXPECT_FALSE(parse_tool_call(
                   "script_import",
                   R"({"script":"cube([1,2,3]);","solid":-1})")
                   .ok);
}


TEST(AiProvider, AgentImportsAScriptAndCutsIt) {
  ProviderResponse response;
  response.done = true;
  response.text = "script enclosure";
  response.calls = {
      {"script_import", R"({"script":"cube([20, 20, 10]);","solid":0})"},
      {"sketch_create_on_body",
       R"({"name":"S2","body":"S1","face":"top"})"},
      {"sketch_rectangle",
       R"({"sketch":"S2","x":0,"y":0,"width":5,"height":5})"},
      {"feature_cut_depth",
       R"({"sketch":"S2","depth":2,"name":"C1"})"},
  };
  ScriptedProvider provider({response});
  ModelSession session;
  int checks = 0;
  const auto validator = [&](const PartDefinition&) {
    ++checks;
    return GeometryCheck{true, {}, GeometryObservation{
                                    1000.0, {0, 0, 0, 20, 20, 10}, 1}};
  };
  AiModelAgent agent(provider, session, validator);
  const auto result = agent.run("script enclosure", 4);
  ASSERT_TRUE(result.ok) << result.text;
  const auto& definition = session.definition();
  ASSERT_EQ(definition.features.size(), std::size_t(3));
  EXPECT_TRUE(std::holds_alternative<PartScriptBody>(
      definition.features.front().operation));
  EXPECT_TRUE(std::holds_alternative<PartBoundedCut>(
      definition.features.back().operation));
  EXPECT_EQ(checks, 4);
  EXPECT_NE(provider.requests.front().tool_schema_json.find("script_import"),
            std::string::npos);
}


TEST(AiProvider, ParsesScriptImportAllBodies) {
  const auto parsed = parse_tool_call(
      "script_import",
      R"({"script":"cube([10,10,10]); translate([20,0,0]) cube([5,5,5]);","all":true,"count":2})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* tool = std::get_if<ScriptImportTool>(&*parsed.tool);
  ASSERT_TRUE(tool);
  EXPECT_TRUE(tool->all);
  EXPECT_EQ(tool->count, 2);
}

TEST(AiProvider, ScriptImportAllRequiresCount) {
  EXPECT_FALSE(parse_tool_call(
                   "script_import",
                   R"({"script":"cube([10,10,10]);","all":true})")
                   .ok);
  EXPECT_FALSE(parse_tool_call(
                   "script_import",
                   R"({"script":"cube([10,10,10]);","all":true,"count":0})")
                   .ok);
}


TEST(AiProvider, AgentImportsTheWholePrintedLayout) {
  ProviderResponse response;
  response.done = true;
  response.text = "layout complete";
  response.calls = {
      {"script_import",
       R"({"script":"cube([10,10,10]); translate([20,0,0]) cube([5,5,5]);","all":true,"count":2})"},
  };
  ScriptedProvider provider({response});
  ModelSession session;
  int checks = 0;
  const auto validator = [&](const PartDefinition& part) -> GeometryCheck {
    ++checks;
    const auto bodies = std::count_if(
        part.features.begin(), part.features.end(), [](const PartFeature& f) {
          return std::holds_alternative<PartScriptBody>(f.operation);
        });
    return GeometryCheck{true, {}, GeometryObservation{
                                    1125.0, {0, 0, 0, 25, 10, 10},
                                    int(bodies)}};
  };
  AiModelAgent agent(provider, session, validator);
  const auto result = agent.run("printed speaker enclosure", 2);
  ASSERT_TRUE(result.ok) << result.text;
  const auto& definition = session.definition();
  ASSERT_EQ(definition.features.size(), std::size_t(2));
  EXPECT_TRUE(std::holds_alternative<PartScriptBody>(
      definition.features[0].operation));
  EXPECT_TRUE(std::holds_alternative<PartScriptBody>(
      definition.features[1].operation));
  EXPECT_EQ(checks, 1);
}


TEST(AiProvider, AgentImportsActualScriptBodiesIgnoringModelSelection) {
  ProviderResponse response;
  response.done = true;
  response.text = "layout complete";
  response.calls = {
      {"script_import",
       R"({"script":"cube([10,10,10]); translate([20,0,0]) cube([5,5,5]);","all":true,"count":5})"},
  };
  ScriptedProvider provider({response});
  ModelSession session;
  const auto validator = [](const PartDefinition& part) -> GeometryCheck {
    const auto bodies = std::count_if(
        part.features.begin(), part.features.end(), [](const PartFeature& f) {
          return std::holds_alternative<PartScriptBody>(f.operation);
        });
    return GeometryCheck{
        true, {},
        GeometryObservation{1125.0, {0, 0, 0, 25, 10, 10}, int(bodies)}};
  };
  AiModelAgent agent(provider, session, validator);
  agent.set_script_body_counter(
      [](const std::string&) { return ScriptBodyCount{2, {}}; });
  const auto result = agent.run("printed layout", 2);
  ASSERT_TRUE(result.ok) << result.text;
  const auto& definition = session.definition();
  ASSERT_EQ(definition.features.size(), std::size_t(2));
  const auto* first =
      std::get_if<PartScriptBody>(&definition.features[0].operation);
  const auto* second =
      std::get_if<PartScriptBody>(&definition.features[1].operation);
  ASSERT_TRUE(first);
  ASSERT_TRUE(second);
  EXPECT_EQ(first->solid, 0);
  EXPECT_EQ(second->solid, 1);
}


TEST(AiProvider, AgentImportsSingleSolidWhenModelPassedSecondIndex) {
  ProviderResponse response;
  response.done = true;
  response.text = "bracket";
  response.calls = {
      {"script_import", R"({"script":"cube([10,10,10]);","solid":1})"},
  };
  ScriptedProvider provider({response});
  ModelSession session;
  const auto validator = [](const PartDefinition&) -> GeometryCheck {
    return GeometryCheck{
        true, {}, GeometryObservation{1000.0, {0, 0, 0, 10, 10, 10}, 1}};
  };
  AiModelAgent agent(provider, session, validator);
  agent.set_script_body_counter(
      [](const std::string&) { return ScriptBodyCount{1, {}}; });
  const auto result = agent.run("bracket from a hand sketch", 2);
  ASSERT_TRUE(result.ok) << result.text;
  ASSERT_EQ(session.definition().features.size(), std::size_t(1));
  const auto* script = std::get_if<PartScriptBody>(
      &session.definition().features.front().operation);
  ASSERT_TRUE(script);
  EXPECT_EQ(script->solid, 0);
}


TEST(AiProvider, AgentRejectsScriptBuildFailureBeforeSessionChange) {
  ProviderResponse response;
  response.done = true;
  response.calls = {
      {"script_import", R"({"script":"difference(){cube([1,1,1]); cube([2,2,2]);}"})"},
  };
  ScriptedProvider provider({response});
  ModelSession session;
  AiModelAgent agent(provider, session);
  agent.set_script_body_counter([](const std::string&) {
    return ScriptBodyCount{0, "script produced no solids"};
  });
  const auto result = agent.run("empty cut", 1);
  EXPECT_FALSE(result.ok);
  EXPECT_TRUE(session.definition().features.empty());
  ASSERT_FALSE(result.errors.empty());
  EXPECT_NE(result.errors.front().find("script produced no solids"),
            std::string::npos);
}


TEST(AiProvider, AgentFollowsABriefAndImportsADifferentEnclosure) {
  ProviderResponse response;
  response.done = true;
  response.text =
      "DESIGN BRIEF\n1. Requirements: 140x100x60 box.\n"
      "2. Parts: box + lid.\n3. Interfaces: 4 bosses, cable hole.\n"
      "4. Print: open top, lid flat.\n5. Verify: 2 solids.";
  response.calls = {
      {"script_import",
       R"({"script":"cube([140,100,60]); translate([160,0,0]) cube([140,100,4]);","all":true,"count":2})"},
  };
  ScriptedProvider provider({response});
  ModelSession session;
  const auto validator = [](const PartDefinition& part) -> GeometryCheck {
    return GeometryCheck{true, {}, GeometryObservation{
                                    100.0, {0, 0, 0, 300, 100, 60},
                                    int(part.features.size())}};
  };
  AiModelAgent agent(provider, session, validator);
  const auto result = agent.run("printed electronics enclosure", 2);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_NE(result.text.find("DESIGN BRIEF"), std::string::npos);
  EXPECT_EQ(session.definition().features.size(), std::size_t(2));
  ASSERT_EQ(provider.requests.size(), 1u);
  EXPECT_NE(provider.requests.front().tool_schema_json.find("script_import"),
            std::string::npos);
}


TEST(AiProvider, ParsesScriptRevise) {
  const auto parsed = parse_tool_call(
      "script_revise",
      R"({"script":"cube([20,20,20]);","all":true,"count":1})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* tool = std::get_if<ScriptReviseTool>(&*parsed.tool);
  ASSERT_TRUE(tool);
  EXPECT_TRUE(tool->all);
  EXPECT_EQ(tool->count, 1);
}

TEST(AiProvider, AgentRevisesASeededScript) {
  ModelSession seed;
  ASSERT_TRUE(seed.apply(ScriptImportTool{"cube([10,10,10]);", 0}).ok);
  ModelSession chat;
  chat.seed(seed.definition());
  ProviderResponse response;
  response.done = true;
  response.text = "DESIGN BRIEF: enlarge the cube to 20 mm";
  response.calls = {
      {"script_revise",
       R"({"script":"cube([20,20,20]);","all":true,"count":1})"},
  };
  ScriptedProvider provider({response});
  const auto validator = [](const PartDefinition&) -> GeometryCheck {
    return GeometryCheck{true, {}, GeometryObservation{
                                    8000.0, {0, 0, 0, 20, 20, 20}, 1}};
  };
  AiModelAgent agent(provider, chat, validator);
  const auto result = agent.run("make it 20 mm", 2);
  ASSERT_TRUE(result.ok) << result.text;
  const auto& definition = chat.definition();
  ASSERT_EQ(definition.features.size(), std::size_t(1));
  const auto* script =
      std::get_if<PartScriptBody>(&definition.features.front().operation);
  ASSERT_TRUE(script);
  EXPECT_EQ(script->script, "cube([20,20,20]);");
}


TEST(AiProvider, TwoTurnChatReplacesTheScript) {
  ProviderResponse first;
  first.done = true;
  first.text = "created";
  first.calls = {
      {"script_import",
       R"({"script":"cube([10,10,10]);","all":true,"count":1})"},
  };
  ProviderResponse second;
  second.done = true;
  second.text = "moved the terminal to the centre";
  second.calls = {
      {"script_revise",
       R"({"script":"cube([20,20,20]);","all":true,"count":1})"},
  };
  ScriptedProvider provider({first, second});
  ModelSession chat;
  const auto validator = [](const PartDefinition&) -> GeometryCheck {
    return GeometryCheck{true, {}, GeometryObservation{
                                    1000.0, {0, 0, 0, 20, 20, 20}, 1}};
  };
  AiModelAgent agent(provider, chat, validator);
  ASSERT_TRUE(agent.run("make a 10 mm cube", 2).ok);
  ASSERT_EQ(chat.definition().features.size(), std::size_t(1));
  const auto revised = agent.run("make it 20 mm", 2);
  ASSERT_TRUE(revised.ok) << revised.text;
  const auto* script = std::get_if<PartScriptBody>(
      &chat.definition().features.front().operation);
  ASSERT_TRUE(script);
  EXPECT_EQ(script->script, "cube([20,20,20]);");
  EXPECT_EQ(provider.requests.size(), 2u);
}


TEST(AiProvider, AssistantHistoryKeepsReasoningBetweenRequests) {
  ProviderResponse first;
  first.done = false;
  first.text = "building";
  first.reasoning = "internal plan";
  first.calls = {
      {"script_import",
       R"({"script":"cube([10,10,10]);","all":true,"count":1})"},
  };
  ProviderResponse second;
  second.done = true;
  second.text = "DONE";
  ScriptedProvider provider({first, second});
  ModelSession session;
  AiModelAgent agent(provider, session);
  (void)agent.run("make a 10 mm cube", 3);
  ASSERT_GE(provider.requests.size(), 2u);
  ASSERT_FALSE(provider.requests[1].history.empty());
  const auto& assistant = provider.requests[1].history.front();
  EXPECT_EQ(assistant.role, "assistant");
  EXPECT_EQ(assistant.reasoning, "internal plan");
}

TEST(AiProvider, AgentValidatesWithASnapshot) {
  ProviderResponse build;
  build.done = true;
  build.text = "DESIGN BRIEF: a 10 mm cube";
  build.calls = {
      {"script_import",
       R"({"script":"cube([10,10,10]);","all":true,"count":1})"},
  };
  ProviderResponse stage_ack;
  stage_ack.done = true;
  stage_ack.text = "stage looks good";
  ProviderResponse validation;
  validation.done = true;
  validation.text = "DONE";
  ScriptedProvider provider({build, stage_ack, validation});
  ModelSession session;
  const auto validator = [](const PartDefinition&) -> GeometryCheck {
    return GeometryCheck{true, {}, GeometryObservation{
                                    1000.0, {0, 0, 0, 10, 10, 10}, 1}};
  };
  AiModelAgent agent(provider, session, validator);
  agent.set_snapshot_provider([] { return std::string("data:image/png;base64,AA=="); });
  agent.set_visual_validation(true);
  const auto result = agent.run("make a 10 mm cube", 4);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_EQ(provider.requests.size(), 3u);
  ASSERT_EQ(provider.requests[1].images.size(), 1u);
  EXPECT_EQ(provider.requests[1].images.front(),
            "data:image/png;base64,AA==");
  ASSERT_FALSE(provider.requests[1].feedback.empty());
  EXPECT_NE(provider.requests[1].feedback.front().find("STEP VALIDATION"),
            std::string::npos);
  ASSERT_FALSE(provider.requests[2].feedback.empty());
  EXPECT_NE(provider.requests[2].feedback.front().find("VALIDATION"),
            std::string::npos);
  EXPECT_EQ(result.text, "stage looks good");
  EXPECT_NE(result.notes.find("DONE"), std::string::npos);
}


TEST(AiProvider, AgentAcceptsAValidScriptRetryBeforeVisualValidation) {
  ProviderResponse bad;
  bad.calls = {{"script_import", R"({"script":"cube([1,2,3);"})"}};
  ProviderResponse build;
  build.done = true;
  build.text = "DESIGN BRIEF: a 10 mm cube";
  build.calls = {{"script_import", R"({"script":"cube([10,10,10]);"})"}};
  ProviderResponse stage;
  stage.done = true;
  stage.text = "stage looks good";
  ProviderResponse validation;
  validation.done = true;
  validation.text = "DONE";
  ScriptedProvider provider({bad, build, stage, validation});
  ModelSession session;
  const auto validator = [](const PartDefinition&) -> GeometryCheck {
    return GeometryCheck{
        true, {},
        GeometryObservation{1000.0, {0, 0, 0, 10, 10, 10}, 1}};
  };
  AiModelAgent agent(provider, session, validator);
  agent.set_snapshot_provider(
      [] { return std::string("data:image/png;base64,AA=="); });
  agent.set_visual_validation(true);
  const auto result = agent.run("make a 10 mm cube", 5);
  ASSERT_TRUE(result.ok) << result.text;
  EXPECT_EQ(provider.requests.size(), 4u);
  ASSERT_EQ(session.definition().features.size(), std::size_t(1));
  EXPECT_TRUE(std::holds_alternative<PartScriptBody>(
      session.definition().features.front().operation));
  EXPECT_EQ(result.errors.size(), std::size_t(1));
}


TEST(AiProvider, ParsesAndAppliesHelixTool) {
  auto parsed = parse_tool_call(
      "solid_helix",
      R"({"radius":10,"pitch":12,"height":60,"width":8,"thickness":3,"right_handed":false})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* helix = std::get_if<HelixTool>(&*parsed.tool);
  ASSERT_TRUE(helix);
  EXPECT_DOUBLE_EQ(helix->radius, 10.0);
  EXPECT_DOUBLE_EQ(helix->thickness, 3.0);
  EXPECT_FALSE(helix->right_handed);
  ModelSession session;
  const auto applied = session.apply(*parsed.tool);
  ASSERT_TRUE(applied.ok) << applied.error;
  ASSERT_EQ(session.definition().features.size(), std::size_t(1));
  EXPECT_TRUE(std::holds_alternative<PartHelixSweep>(
      session.definition().features.front().operation));
}


TEST(AiProvider, ParsesAndAppliesSketchPattern) {
  auto parsed = parse_tool_call(
      "sketch_pattern",
      R"({"sketch":"S1","count_x":2,"step_x":20,"count_y":2,"step_y":10})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* pattern = std::get_if<SketchPatternTool>(&*parsed.tool);
  ASSERT_TRUE(pattern);
  EXPECT_EQ(pattern->count_x, 2);
  EXPECT_DOUBLE_EQ(pattern->step_y, 10.0);
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{"S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session
                  .apply(AddRectangleTool{"S1", 0, 0, 10, 5})
                  .ok);
  const auto applied = session.apply(*parsed.tool);
  ASSERT_TRUE(applied.ok) << applied.error;
  ASSERT_EQ(session.definition().features.size(), std::size_t(2));
  const auto* pattern_feature = std::get_if<PartSketchPattern>(
      &session.definition().features.back().operation);
  ASSERT_TRUE(pattern_feature);
  EXPECT_EQ(pattern_feature->source, 1u);
  EXPECT_EQ(pattern_feature->seeds.size(), std::size_t(8));
}


TEST(AiProvider, CutsWithParametricPatternFeature) {
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", -40, -30, 80, 60}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 20}).ok);
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "Holes", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  ASSERT_TRUE(session.apply(AddCircleTool{"Holes", -20, -10, 4}).ok);
  const auto pattern =
      session.apply(SketchPatternTool{"Holes", 3, 2, 20, 20});
  ASSERT_TRUE(pattern.ok) << pattern.error;
  ASSERT_TRUE(pattern.name == "SP1");
  const auto cut = session.apply(CutThroughTool{pattern.name, "VentCut"});
  ASSERT_TRUE(cut.ok) << cut.error;
  const auto pattern_id = session.find(pattern.name);
  ASSERT_TRUE(pattern_id);
  const auto& features = session.definition().features;
  ASSERT_EQ(features.size(), std::size_t(5));
  const auto* through = std::get_if<PartThroughCut>(
      &features.back().operation);
  ASSERT_TRUE(through);
  EXPECT_EQ(through->sketch, *pattern_id);
  EXPECT_TRUE(valid_part_definition(session.definition()));
}

TEST(AiProvider, ParsesAndAppliesDiamondFill) {
  auto parsed = parse_tool_call(
      "sketch_fill",
      R"({"sketch":"Boundary","step_x":20,"step_y":20,"width":8,"height":8,"margin":2})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* fill = std::get_if<SketchFillTool>(&*parsed.tool);
  ASSERT_TRUE(fill);
  EXPECT_EQ(fill->sketch, "Boundary");
  EXPECT_DOUBLE_EQ(fill->margin, 2.0);
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", -40, -30, 80, 60}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 20}).ok);
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "Boundary", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"Boundary", -40, -30, 80, 60}).ok);
  const auto applied = session.apply(*parsed.tool);
  ASSERT_TRUE(applied.ok) << applied.error;
  ASSERT_EQ(applied.name, "Fill1");
  const auto& fill_sketch =
      std::get<PartSketch>(session.definition().features.back().operation);
  const auto profiles = analyze_profiles(fill_sketch.sketch);
  ASSERT_TRUE(profiles.ready_for_extrude());
  EXPECT_EQ(profiles.faces.size(), std::size_t(9));
  ASSERT_TRUE(session.apply(CutThroughTool{"Fill1", "VentCut"}).ok);
  EXPECT_TRUE(valid_part_definition(session.definition()));
}

TEST(AiProvider, ParsesAndAppliesHoneycombFill) {
  auto parsed = parse_tool_call(
      "sketch_honeycomb",
      R"({"sketch":"Boundary","cell":6,"wall":2,"margin":0.5,"flat_top":false})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* honey = std::get_if<HoneycombTool>(&*parsed.tool);
  ASSERT_TRUE(honey);
  EXPECT_EQ(honey->sketch, "Boundary");
  EXPECT_DOUBLE_EQ(honey->cell, 6.0);
  EXPECT_DOUBLE_EQ(honey->wall, 2.0);
  EXPECT_DOUBLE_EQ(honey->margin, 0.5);
  EXPECT_FALSE(honey->flat_top);
  auto defaults = parse_tool_call(
      "sketch_honeycomb", R"({"sketch":"Boundary","cell":6,"wall":2})");
  ASSERT_TRUE(defaults.ok) << defaults.error;
  const auto* default_honey = std::get_if<HoneycombTool>(&*defaults.tool);
  ASSERT_TRUE(default_honey);
  EXPECT_DOUBLE_EQ(default_honey->margin, 2.0);
  EXPECT_FALSE(default_honey->flat_top);
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", -40, -30, 80, 60}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "B1", 20}).ok);
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "Boundary", SketchSupportRef::body_face("B1", BodyFace::kTop)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"Boundary", -40, -30, 80, 60}).ok);
  const auto applied = session.apply(*parsed.tool);
  ASSERT_TRUE(applied.ok) << applied.error;
  ASSERT_EQ(applied.name, "Honeycomb1");
  const auto& fill_sketch =
      std::get<PartSketch>(session.definition().features.back().operation);
  const auto profiles = analyze_profiles(fill_sketch.sketch);
  ASSERT_TRUE(profiles.ready_for_extrude());
  EXPECT_EQ(profiles.faces.size(), std::size_t(67));
  ASSERT_TRUE(session.apply(CutThroughTool{"Honeycomb1", "VentCut"}).ok);
  EXPECT_TRUE(valid_part_definition(session.definition()));
}

TEST(AiProvider, ParsesSketchImportTool) {
  auto parsed = parse_tool_call(
      "sketch_import",
      R"({"sketch":"S1","path":"/tmp/logo.svg","format":"svg"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* tool = std::get_if<SketchImportTool>(&*parsed.tool);
  ASSERT_TRUE(tool);
  EXPECT_EQ(tool->sketch, "S1");
  EXPECT_EQ(tool->path, "/tmp/logo.svg");
  EXPECT_EQ(tool->format, "svg");
}

}  // namespace
}  // namespace sketchcad

namespace sketchcad {
namespace {
TEST(AiProvider, ParsesAndAppliesClearance) {
  auto parsed = parse_tool_call("set_clearance", R"({"millimetres":0.4})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* clearance = std::get_if<SetClearanceTool>(&*parsed.tool);
  ASSERT_TRUE(clearance);
  EXPECT_DOUBLE_EQ(clearance->millimetres, 0.4);
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 20, 20}).ok);
  ASSERT_TRUE(session.apply(*parsed.tool).ok);
  EXPECT_DOUBLE_EQ(session.definition().clearance, 0.4);
}




TEST(AiProvider, ParsesAndAppliesBlockText) {
  auto parsed = parse_tool_call(
      "feature_text", R"({"text":"PASTA","height":8,"depth":1})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* text = std::get_if<TextTool>(&*parsed.tool);
  ASSERT_TRUE(text);
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 40, 20}).ok);
  ASSERT_TRUE(session.apply(ExtrudeTool{"S1", "", Length(10)}).ok);
  const auto applied = session.apply(*parsed.tool);
  ASSERT_TRUE(applied.ok) << applied.error;
  EXPECT_EQ(session.definition().features.size(), std::size_t(4));
  EXPECT_TRUE(sketchcad::valid_part_definition(session.definition()));
}


TEST(AiProvider, ParsesRaisedTextFlag) {
  auto parsed = parse_tool_call(
      "feature_text",
      R"({"text":"PASTA","height":8,"depth":1,"raised":true})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* text = std::get_if<TextTool>(&*parsed.tool);
  ASSERT_TRUE(text);
  EXPECT_TRUE(text->raised);
}


TEST(AiProvider, TextTargetsANamedBody) {
  const std::string script =
      "cube([40,30,20]); translate([50,0,0]) cube([40,30,20]);";
  ModelSession session;
  ASSERT_TRUE(session.apply(ScriptImportTool{script, 0, true, 2}).ok);
  const auto s1 = session.find("S1");
  const auto s2 = session.find("S2");
  ASSERT_TRUE(s1);
  ASSERT_TRUE(s2);
  auto parsed = parse_tool_call(
      "feature_text",
      R"({"text":"AIR","height":6,"depth":1,"face":"front","body":"S1"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* text = std::get_if<TextTool>(&*parsed.tool);
  ASSERT_TRUE(text);
  EXPECT_EQ(text->body, "S1");
  const auto applied = session.apply(*parsed.tool);
  ASSERT_TRUE(applied.ok) << applied.error;
  const auto& features = session.definition().features;
  ASSERT_EQ(features.size(), std::size_t(4));
  const auto* sketch = std::get_if<PartSketchText>(
      &features[2].operation);
  ASSERT_TRUE(sketch);
  EXPECT_EQ(sketch->body, *s1);
  const auto* cut = std::get_if<PartBoundedCut>(&features[3].operation);
  ASSERT_TRUE(cut);
  EXPECT_EQ(cut->body, *s1);
  EXPECT_TRUE(valid_part_definition(session.definition()));
}

TEST(AiProvider, RejectsUnknownTextBody) {
  ModelSession session;
  ASSERT_TRUE(session.apply(ScriptImportTool{"cube([20, 20, 10]);", 0}).ok);
  const auto parsed = parse_tool_call(
      "feature_text",
      R"({"text":"AIR","height":6,"depth":1,"body":"S9"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto applied = session.apply(*parsed.tool);
  ASSERT_FALSE(applied.ok);
  EXPECT_EQ(applied.error, "unknown text body");
  EXPECT_EQ(session.definition().features.size(), std::size_t(1));
}

TEST(AiProvider, ParsesAndAppliesBodyBoolean) {
  auto parsed = parse_tool_call(
      "solid_boolean",
      R"({"operation":"union","body_a":"A","body_b":"B"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* boolean = std::get_if<BooleanTool>(&*parsed.tool);
  ASSERT_TRUE(boolean);
  EXPECT_FALSE(boolean->cut);
  ModelSession session;
  const std::string script =
      "cube([10,10,10]); translate([5,0,0]) cube([10,10,10]);";
  ASSERT_TRUE(session.apply(ScriptImportTool{script, 0, true, 2}).ok);
  const auto applied =
      session.apply(BooleanTool{"S1", "S2", false});
  ASSERT_TRUE(applied.ok) << applied.error;
  EXPECT_EQ(session.definition().features.size(), std::size_t(3));
  EXPECT_TRUE(sketchcad::valid_part_definition(session.definition()));
}


TEST(AiProvider, ParsesHelixWithProfileSketch) {
  auto parsed = parse_tool_call(
      "solid_helix",
      R"({"radius":10,"pitch":12,"height":60,"profile":"S1"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  const auto* helix = std::get_if<HelixTool>(&*parsed.tool);
  ASSERT_TRUE(helix);
  EXPECT_EQ(helix->profile, "S1");
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", -1, -1, 2, 2}).ok);
  const auto applied = session.apply(*parsed.tool);
  ASSERT_TRUE(applied.ok) << applied.error;
  EXPECT_EQ(session.definition().features.size(), std::size_t(2));
}


TEST(AiProvider, ParsesAndAppliesSketchMirrorFeature) {
  auto parsed = parse_tool_call(
      "sketch_mirror", R"({"sketch":"S1","axis":"y"})");
  ASSERT_TRUE(parsed.ok) << parsed.error;
  ModelSession session;
  ASSERT_TRUE(session.apply(CreateSketchTool{
      "S1", SketchSupportRef::plane(SketchPlane::kXy)}).ok);
  ASSERT_TRUE(session.apply(AddRectangleTool{"S1", 0, 0, 10, 5}).ok);
  const auto applied = session.apply(*parsed.tool);
  ASSERT_TRUE(applied.ok) << applied.error;
  const auto* mirror = std::get_if<PartSketchMirror>(
      &session.definition().features.back().operation);
  ASSERT_TRUE(mirror);
  EXPECT_FALSE(mirror->mirror_x);
}


}  // namespace
}  // namespace sketchcad

namespace sketchcad {
namespace {
TEST(AiProvider, ObservationIncludesSketchGeometryAndDimensions) {
  Sketch sketch;
  const auto center = sketch.create_point({0, 0});
  ASSERT_TRUE(center);
  const auto circle = sketch.create_circle(*center, 5);
  ASSERT_TRUE(circle);
  ASSERT_TRUE(sketch.add_dimension(ConstraintKind::kRadius, *circle, 0, 5.0));
  PartDefinition part{{{1, PartSketch{sketch,
                                      SketchSupport::plane(SketchPlane::kXy)}}}};
  const auto observation = observe_model(part);
  ASSERT_EQ(observation.sketches.size(), std::size_t(1));
  EXPECT_NE(observation.sketches.front().data.find("entities:"),
            std::string::npos);
  EXPECT_NE(observation.sketches.front().data.find("radius"),
            std::string::npos);
  EXPECT_NE(observation.sketches.front().data.find("value=5"), std::string::npos);
}
}  // namespace
}  // namespace sketchcad
