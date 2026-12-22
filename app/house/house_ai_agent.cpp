#include "house/house_ai_agent.h"

#include <QByteArray>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QString>

#include <algorithm>
#include <optional>
#include <utility>

#include "house/house_ai_plan.h"
#include "house/house_ai_reference.h"
#include "house/house_model_writer.h"
#include "sketchcad/house_declarative.h"
#include "sketchcad/house_object_library.h"
#include "sketchcad/house_plan.h"
#include "sketchcad/script_model.h"
#include "sketchcad/script_rebuild.h"

namespace sketchcad::house_ai {
namespace {


constexpr const char* kHouseDeclRules = R"(
House-decl authoring rules (follow exactly):
1. Shape: a rectangular house uses footprint W D. A U, L or composite plan uses footprint polygon x0 y0 x1 y1 ... with rectilinear closed edges; never substitute a rectangular footprint.
2. Openings on a polygon use window wall N <offset> <width> <height> <sill> and door wall N ... (N is the 0-based index in the declared outline order). Side forms are for rectangular plans only. Example: window wall 0 500 1200 1200 900; door wall 4 500 1000 2100 0.
3. Roof on a polygon: use roof_segment hip|gable|lean-to x X y Y width W depth D rise R overhang O [thickness T]. One segment per volume; never use roof/roof_trim/gable/carport on a polygon.
4. Materials: emit material <slot> <material_id> lines for every visible surface. Valid slots: wall, roof, panel, plinth, slab, trim, window_frame, glass, wood_frame, accent. Valid material ids: plaster_beige, brick_red, roof_gray, wood_honey, stone_beige, paving_gray, white_paint, glass_clear. Use only these ids. There is no door slot: use wood_frame. colors are only fallback.
5. Quoins/pilasters are supported with "quoins" (optional "quoins size 400"). Plinth and chimney are supported on polygon; use height/coordinates in plan mm. For a rectangular plan a covered front porch is supported with porch {side:"front",offset,width,depth,top,thickness,column_height,steps,railing}; a left-side carport is supported with carport {width,depth,centerY,columns,separate,rise,overhang,thickness} and requires roof. Carport includes columns and (for an attached carport) stone column bases. Not supported: covered porch on a polygon, and per-door arbitrary color. State these as assumptions; do not invent commands or claim them.
6. Add scene tree/shrub/boulder/path/fence/garden only when visible; scene coordinates are plan millimetres.
7. A declaration replaces the whole house. Preserve every already-correct field and fix only the field named by an error; do not rewrite a matching house.
8. When syntax or proportions are uncertain, call house_decl_reference with section overview/examples/roofs/openings/materials/limitations/scene; it returns reference text and does not change the house.
U example:
house "u"
units mm
footprint polygon 0 0 4000 0 4000 3000 7000 3000 7000 0 11000 0 11000 8000 0 8000
walls height 3000 thickness 250 finish plaster
window wall 0 500 1200 1200 900
window wall 2 500 1200 1200 900
door wall 4 500 1000 2100 0
stoop wall 4 offset 500 width 2000 depth 1200 top 300 thickness 150 steps 3
roof_segment hip x 5500 y 4000 width 11000 depth 8000 rise 1500 overhang 450
material wall plaster_beige
material roof roof_gray
)";

constexpr const char* kDeclarationPrompt =
    "Call set_house_model with {\"model\":{...}} to create or revise a house; "
    "set_house_declaration is deprecated and is not offered. The code generates "
    "house-decl from the structured model. The syntax below is reference only; "
    "do not emit raw house-decl. A structured model replaces the whole house. "
    "Use it when the user asks for a "
    "declarative/script house or when the whole house is simpler to state "
    "directly. house-decl is line-based: house \"name\"; units mm; "
    "footprint W D or footprint polygon x0 y0 x1 y1 ... (rectilinear closed "
    "outline for U/L plans; every edge axis-aligned); walls height H "
    "thickness T finish plaster; "
    "roof gable ridge x|y rise R overhang OH center C thickness T; "
    "gable left|right|front|back; window side offset width height sill "
    "columns C rows R layers L (columns 2..8, rows 1..8, layers 1..3) or "
    "window wall N 500 1200 1200 900 for a polygon edge (N is 0-based in "
    "declared outline order; the four values are offset width height sill); "
    "door side offset width height sill or door wall N 500 1000 2100 0; "
    "stoop front offset O width W depth D "
    "top T thickness T steps N or stoop wall N offset O width W depth D top T "
    "thickness T steps N (uncovered steps; polygon requires wall N); "
    "roof_segment hip x X y Y width W depth D rise R overhang O; "
    "roof_segment gable ridge x|y x X y Y width W depth D rise R overhang O "
    "thickness T; roof_segment lean-to x X y Y width W depth D rise R "
    "overhang O thickness T (explicit roof segments for polygon/complex "
    "plans; do not "
    "combine with roof); carport left width depth centerY columns; "
    "colors wall #rrggbb roof #rrggbb trim #rrggbb panel #rrggbb plinth "
    "#rrggbb; plinth H; gutters; chimney x y width depth height capWidth "
    "capHeight; view iso|iso_left. Example: house \"simple\"\nunits mm\n"
    "footprint 9000 10000\nwalls height 5600 thickness 250 finish plaster\n"
    "roof gable ridge x rise 2600 overhang 500 center 0 thickness 180\n"
    "gable left\ngable right\n. Photo/scene commands (optional, the reference "
    "image decides them): photo sky partly_cloudy|clear; photo light "
    "daylight|golden|overcast; photo grass mixed|lush|olive|dry|dark; photo "
    "trees 0..8; photo fence on|off; photo garden on|off; photo environment "
    "garden|none. Explicit hero objects (plan millimetres; rotation in "
    "degrees): scene tree x X y Y [scale S] [rotation R]; scene shrub x X y Y "
    "[scale S] [rotation R]; scene boulder x X y Y [scale S] [rotation R]; "
    "scene path x X y Y width W depth D [rotation R]; scene fence x X y Y "
    "width W [rotation R]; scene garden x X y Y width W depth D [rotation R]. "
    "Use scene objects for the trees, shrubs, paths, fence segments, beds and "
    "boulders visible in the reference; keep photo grass/sky/light/trees for "
    "the background. Add them after the house commands when the scene is visible "
    "in the reference; if unsure omit them and list assumptions. When a "
    "photo render is available, the latest image is the actual photo render; "
    "compare it with the reference and revise the house/photo commands. "
    "Otherwise it is the 3D preview. Do not call other tools together with "
    "set_house_model. A structured model replaces the whole house: preserve "
    "every already-correct dimension, window, roof, carport column, color and "
    "photo command unless the user explicitly asks to change it. Do not "
    "rewrite a matching house just to make a new snapshot; fix only the "
    "field named by a concrete error or request. On footprint polygon, use "
    "window/door/stoop wall N, do not use side forms, and build the roof from "
    "roof_segment hip/gable/lean-to pieces (roof/porch/carport/gable/chimney/paving/"
    "plinth are not supported on polygon yet); state that limitation rather "
    "than claiming an unsupported roof.";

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

constexpr const char* kAgentPrompt =
    "Work step by step. All provided tools are available from the first "
    "step. Use set_facade_parameters only for a rectangular plan or focused "
    "facade/plan fields: provided fields replace previous values and omitted fields are "
    "kept. Use place_house_object for typed library objects, "
    "place_house_script_object for custom scripted geometry, and "
    "set_house_model for a complete structured house replacement. After a "
    "successful model only another set_house_model is accepted, because it "
    "replaces the whole house. Each tool call is validated by the app; an "
    "error is returned in the tool result and must be fixed before you "
    "continue. Attached images are the user's reference first, then the "
    "current schematic plan when available, then the latest 3D snapshot. Do "
    "not stop after the plan: compare the latest snapshot with the request "
    "and add the missing details. When the house is complete and the last "
    "snapshot matches the request, reply with a short summary and no tool "
    "calls (DONE). Prefer set_house_model with the structured JSON model for "
    "every house/revision; it generates house-decl in code. After a structured "
    "model is active do not call place_house_object, place_house_script_object "
    "or set_facade_parameters; revise with set_house_model only and state "
    "unsupported details as assumptions. Call "
    "house_decl_reference section model_json for a JSON example. Call "
    "house_decl_reference when syntax, fields or roof proportions are "
    "uncertain; it returns examples/rules without changing the house. "
    "For a U/L/composite plan never use set_facade_parameters: "
    "it only represents a rectangular outline; use set_house_model with "
    "footprint.points, wall-index openings, roof_segments and scene. "
    "Treat the last accepted house as the baseline: for a rectangular plan "
    "use set_facade_parameters for focused field changes and only use "
    "set_house_model when a replacement is really needed; for a polygon "
    "plan keep using set_house_model. Never "
    "replace an already matching house with optional restyling. If an error "
    "names one field, fix that field and preserve everything else.";

constexpr const char* kHouseDeclScriptPrompt = R"(
House-decl is the only house design tool: call set_house_declaration with {"declaration":"<complete house-decl>"}. The code compiles and renders it; a declaration replaces the whole house, so revise the whole declaration while preserving correct fields. Never call set_house_model, set_facade_parameters, place_house_object, place_house_script_object or set_house_plan; they are not offered.
House-decl is line-based and starts with: house "name"; units mm.
Footprint: footprint W D for a rectangle, or footprint polygon x0 y0 x1 y1 ... for a rectilinear U/L/composite plan. Walls: walls height H thickness T finish plaster. Openings: window side offset width height sill [columns C rows R layers L frame F] or window wall N offset width height sill for polygon (N is the 0-based outline edge); door side|wall N offset width height sill. Polygon requires window/door/stoop wall N; side forms are for rectangles.
Roof: roof gable ridge x|y rise R overhang O center C thickness T; gable left|right|front|back. Polygon/complex plans use roof_segment hip|gable|lean-to x X y Y width W depth D rise R overhang O [thickness T]; never mix roof and roof_segment and never use roof/porch/carport on a polygon.
Details: stoop front offset O width W depth D top T thickness T steps N, or stoop wall N ... on polygon. porch front offset O width W depth D top T thickness T column_height C steps N [railing] and carport left width depth centerY columns [separate] [rise R] [overhang O] [thickness T] are for rectangles; carport requires roof and includes its columns and stone bases. plinth H; quoins [size S]; chimney x y width depth height capWidth capHeight; gutters; colors wall #rrggbb roof #rrggbb trim #rrggbb panel #rrggbb plinth #rrggbb; view iso|iso_left|front|photo_left.
Materials: material <slot> <material_id>. Slots: wall, roof, panel, plinth, slab, trim, window_frame, glass, wood_frame, accent. Valid ids: plaster_beige, brick_red, roof_gray, wood_honey, stone_beige, paving_gray, white_paint, glass_clear. colors are fallback only; use valid ids.
Scene: photo sky partly_cloudy|clear; photo light daylight|golden|overcast; photo grass mixed|lush|olive|dry|dark; photo trees 0..8; photo fence on|off; photo garden on|off; photo environment garden|none; and scene tree/shrub/boulder/path/fence/garden with plan-mm coordinates for visible objects.
When syntax or proportions are uncertain call house_decl_reference section overview/examples/roofs/openings/materials/limitations/scene; it returns reference text and does not change the house. Preserve every already-correct field and fix only the concrete error/request. Attached images are the reference, current plan when available, and latest actual render snapshot. Compare the latest snapshot with the reference, revise the declaration, and reply DONE with a short summary when complete.
)";

constexpr const char* kStructuredModelPrompt = R"(
Structured house model rules (the only house design tool is set_house_model):
1. Call set_house_model with {"model":{...}}. The app generates house-decl in code; never emit raw house-decl. house_decl_reference is read-only (use section model_json when needed).
2. footprint is {width,depth} for a rectangle or {points:[[x,y],...]} for a rectilinear U/L/composite plan. Use footprint polygon points for U/L; never substitute a rectangle.
3. walls: {height,thickness,finish}. Openings: {kind:"window"|"door", side|wall, offset,width,height,sill}; polygon openings use wall N (0-based outline edge); rectangle side forms are allowed. Window fields include columns 2..8, rows 1..8, layers 1..3, frame, curtain. Stoops: {side|wall, offset,width,depth,top,thickness,steps}; stoop front for a rectangle, stoop wall N for a polygon.
4. Roof: rectangle uses roof {ridge:"x"|"y",rise,overhang,center,thickness}; polygon uses roof_segments [{kind:"hip"|"gable"|"lean-to", x,y,width,depth,rise,overhang,thickness,ridge}]. One segment per volume; do not combine roof and roof_segments.
5. Materials: materials map slot -> catalog id. Slots: wall, roof, panel, plinth, slab, trim, window_frame, glass, wood_frame, accent. Valid ids: plaster_beige, brick_red, roof_gray, wood_honey, stone_beige, paving_gray, white_paint, glass_clear. There is no door slot: use wood_frame. colors are fallback only.
6. Optional details: plinth (height), chimney {x,y,width,depth,height,capWidth,capHeight}, quoins:true, porch {side:"front",offset,width,depth,top,thickness,column_height,steps,railing} and carport {width,depth,centerY,columns,separate,rise,overhang,thickness} for rectangular plans only (carport requires roof). Not supported: covered porch on a polygon, arbitrary per-door color. State assumptions instead of inventing commands.
7. photo: {sky:"partly_cloudy"|"clear", light, grass, trees, fence, garden, environment} (photo sky partly_cloudy|clear); scene: [{kind:"tree"|"shrub"|"boulder"|"path"|"fence"|"garden",...}] for visible objects. Use scene tree, scene fence and other visible scene entries; scene coordinates are plan millimetres.
8. A structured model replaces the whole house. Preserve every already-correct field; fix only the field named by an error or the request. Do not rewrite a matching house.
9. If an error or missing field is unclear, call house_decl_reference section model_json; it returns examples and does not change the house.
10. Do not call set_house_declaration, set_facade_parameters, place_house_object, place_house_script_object, set_house_plan or any other design tool; they are not offered. Only set_house_model designs or changes the house.
11. Attached images are the user reference, then the current schematic plan when available, then the latest actual render snapshot. Compare the latest snapshot with the request, revise with set_house_model, and reply DONE with a short summary when complete.
)";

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

bool state_empty(const HouseAiState& state) {
  return state.arguments_json.empty() && state.declaration.empty();
}

std::string state_observation(const HouseAiState& state) {
  if (!state.declaration.empty()) {
    const QJsonObject root{{QStringLiteral("declaration"),
                            QString::fromStdString(state.declaration)}};
    return QJsonDocument(root).toJson(QJsonDocument::Compact).toStdString();
  }
  return state.arguments_json.empty() ? std::string("{}")
                                      : state.arguments_json;
}

bool validate_plan_json(const std::string& arguments_json,
                        std::string* error) {
  const HousePlanParse parsed = parse_house_plan(arguments_json);
  if (!parsed.ok) {
    *error = parsed.error;
    return false;
  }
  for (const HousePlanObject& object : parsed.plan_objects) {
    if (!valid_house_plan_object(object)) {
      *error = "ai_plan_object_invalid";
      return false;
    }
  }
  return true;
}

std::optional<QJsonObject> current_plan_object(const HouseAiState& state,
                                               std::string* error) {
  if (state.arguments_json.empty()) return QJsonObject{};
  QJsonParseError parse_error;
  const QJsonDocument document = QJsonDocument::fromJson(
      QByteArray::fromStdString(state.arguments_json), &parse_error);
  if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
    *error = "invalid_plan_state";
    return std::nullopt;
  }
  return document.object();
}

bool make_script_object(const QJsonObject& input, QJsonObject* output,
                        std::string* error) {
  const QString script =
      input.value(QStringLiteral("script")).toString();
  const QString placement =
      input.value(QStringLiteral("placement")).toString();
  const bool wall_placement =
      placement == QStringLiteral("wall") ||
      (placement.isEmpty() && input.value(QStringLiteral("wall")).isDouble());
  const bool floor_placement =
      placement == QStringLiteral("floor") ||
      (placement.isEmpty() &&
       !input.value(QStringLiteral("wall")).isDouble());
  const bool valid_placement =
      (floor_placement && input.value(QStringLiteral("x")).isDouble() &&
       input.value(QStringLiteral("y")).isDouble() &&
       input.value(QStringLiteral("width")).toDouble() > 0.0 &&
       input.value(QStringLiteral("depth")).toDouble() > 0.0 &&
       input.value(QStringLiteral("height")).toDouble() > 0.0) ||
      (wall_placement && input.value(QStringLiteral("wall")).isDouble() &&
       input.value(QStringLiteral("wall")).toInt() >= 0 &&
       input.value(QStringLiteral("offset")).isDouble() &&
       input.value(QStringLiteral("offset")).toDouble() >= 0.0 &&
       input.value(QStringLiteral("width")).toDouble() > 0.0 &&
       input.value(QStringLiteral("height")).toDouble() > 0.0);
  if (script.trimmed().isEmpty() || !valid_placement) {
    *error = "invalid_script_object_placement";
    return false;
  }
  bool script_ok = false;
  std::string script_message = "script did not build";
  const auto parsed = parse_script(script.toStdString());
  if (const auto* failure = std::get_if<ScriptFailure>(&parsed)) {
    script_message = failure->message;
  } else {
    const auto built =
        build_script_model(std::get<ScriptProgram>(parsed));
    if (const auto* failure = std::get_if<ScriptFailure>(&built)) {
      script_message = failure->message;
    } else if (std::get<ScriptBuild>(built).solids.empty()) {
      script_message = "script produced no solids";
    } else {
      script_ok = true;
    }
  }
  if (!script_ok) {
    *error = "script_object_invalid: " + script_message;
    return false;
  }
  QJsonObject object = input;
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
  *output = object;
  return true;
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

HouseAiAgentResult HouseAiAgent::run(int max_steps) {
  HouseAiAgentResult result;
  max_steps = std::max(1, max_steps);
  HouseAiState state = initial_state_;
  std::vector<sketchcad::ProviderMessage> history;
  std::vector<std::string> feedback;
  std::optional<std::string> last_snapshot;
  bool unresolved_failure = false;
  bool completed = false;
  bool validation_sent = false;
  int tool_step = 0;

  const auto accept_state =
      [this](const HouseAiState& candidate,
             std::optional<std::string>* snapshot, std::string* error,
             bool* provider_attempted) -> bool {
    *provider_attempted = false;
    if (apply_provider_) {
      *provider_attempted = true;
      const HouseAiApplyResult applied = apply_provider_(candidate);
      if (!applied.ok) {
        *error = applied.error.empty() ? "house_apply_failed" : applied.error;
        return false;
      }
      *snapshot = applied.snapshot;
      return true;
    }
    if (!candidate.declaration.empty()) {
      const auto compiled =
          compile_house_declaration(candidate.declaration);
      if (!compiled.ok) {
        *error = compiled.error;
        return false;
      }
      return true;
    }
    return validate_plan_json(candidate.arguments_json, error);
  };

  for (int step = 0; step < max_steps; ++step) {
    std::vector<std::string> request_images = images_;
    if (!state.arguments_json.empty()) {
      QJsonParseError plan_error;
      const QJsonDocument plan_document = QJsonDocument::fromJson(
          QByteArray::fromStdString(state.arguments_json), &plan_error);
      if (plan_error.error == QJsonParseError::NoError &&
          plan_document.isObject()) {
        const QString plan_image =
            plan_image_data_url(plan_document.object(), 768);
        if (!plan_image.isEmpty())
          request_images.push_back(plan_image.toStdString());
      }
    }
    if (last_snapshot && !last_snapshot->empty())
      request_images.push_back(*last_snapshot);

    sketchcad::ProviderRequest request{
        goal_, state_observation(state), details_tool_schema_json(), feedback,
        history, request_images};
    request.system_prompt =
        std::string(sketchcad::house_agent_system_prompt()) + "\n" +
        kStructuredModelPrompt;
    if (token_callback_) {
      request.stream_callback = [this](
          const sketchcad::ProviderStreamEvent& event) {
        token_callback_(event.content, event.reasoning);
      };
    }
    const sketchcad::ProviderResponse response = provider_.complete(request);
    ++result.steps;
    if (!response.text.empty()) {
      if (!result.text.empty()) result.text += "\n\n";
      result.text += response.text;
    }
    if (!response.error.empty()) {
      result.errors.push_back(response.error);
      break;
    }

    std::vector<sketchcad::ProviderToolCall> calls = response.calls;
    for (std::size_t i = 0; i < calls.size(); ++i) {
      if (calls[i].id.empty())
        calls[i].id =
            "call_step_" + std::to_string(step) + "_" + std::to_string(i);
    }
    sketchcad::ProviderMessage assistant;
    assistant.role = "assistant";
    assistant.content = response.text;
    assistant.reasoning = response.reasoning;
    assistant.tool_calls = calls;
    history.push_back(std::move(assistant));

    if (calls.empty()) {
      if (state_empty(state)) {
        result.errors.push_back("ai_no_tool_call");
        break;
      }
      if (!validation_sent) {
        validation_sent = true;
        feedback.clear();
        feedback.push_back(
            "VALIDATION: the attached images show the current house. Compare "
            "them with the request and the current state. If the house "
            "matches, reply with a short DONE and no tool calls. If it does "
            "not, list the defects and fix them with tools; do not rebuild "
            "the house from scratch.");
        continue;
      }
      completed = true;
      break;
    }

    bool failed = false;
    for (std::size_t i = 0; i < calls.size(); ++i) {
      const sketchcad::ProviderToolCall& call = calls[i];
      ++tool_step;
      bool ok = false;
      std::string error;
      bool state_changed = false;
      bool provider_attempted = false;
      std::string reference_text;
      HouseAiState candidate = state;
      std::optional<std::string> candidate_snapshot;

      if (call.name == sketchcad::kHousePlanTool) {
        if (!state.declaration.empty()) {
          error =
              "declaration_active: call set_house_model to revise the "
              "structured model";
        } else {
          QJsonParseError parse_error;
          const QJsonDocument document = QJsonDocument::fromJson(
              QByteArray::fromStdString(call.arguments_json), &parse_error);
          if (parse_error.error != QJsonParseError::NoError ||
              !document.isObject()) {
            error = "invalid_detail_json";
          } else if (auto current =
                         current_plan_object(state, &error)) {
            candidate.arguments_json =
                QJsonDocument(merge_detail_json(*current, document.object()))
                    .toJson(QJsonDocument::Compact)
                    .toStdString();
            candidate.declaration.clear();
            if (accept_state(candidate, &candidate_snapshot, &error,
                             &provider_attempted)) {
              ok = true;
              state_changed = true;
            }
          }
        }
      } else if (call.name == kHousePlanObjectTool) {
        if (!state.declaration.empty()) {
          error =
              "declaration_active: call set_house_model to revise the "
              "structured model";
        } else {
          QJsonParseError parse_error;
          const QJsonDocument document = QJsonDocument::fromJson(
              QByteArray::fromStdString(call.arguments_json), &parse_error);
          if (parse_error.error != QJsonParseError::NoError ||
              !document.isObject()) {
            error = "invalid_plan_object";
          } else if (!document.object().contains(QStringLiteral("type_id")) ||
                     !document.object().contains(QStringLiteral("wall"))) {
            error = "invalid_plan_object";
          } else if (auto current = current_plan_object(state, &error)) {
            QJsonArray objects =
                current->value(QStringLiteral("plan_objects")).toArray();
            objects.append(document.object());
            current->insert(QStringLiteral("plan_objects"), objects);
            candidate.arguments_json =
                QJsonDocument(*current).toJson(QJsonDocument::Compact).toStdString();
            candidate.declaration.clear();
            if (accept_state(candidate, &candidate_snapshot, &error,
                             &provider_attempted)) {
              ok = true;
              state_changed = true;
            }
          }
        }
      } else if (call.name == kHouseScriptObjectTool) {
        if (!state.declaration.empty()) {
          error =
              "declaration_active: call set_house_model to revise the "
              "structured model";
        } else {
          QJsonParseError parse_error;
          const QJsonDocument document = QJsonDocument::fromJson(
              QByteArray::fromStdString(call.arguments_json), &parse_error);
          if (parse_error.error != QJsonParseError::NoError ||
              !document.isObject()) {
            error = "invalid_script_object_placement";
          } else if (auto current = current_plan_object(state, &error)) {
            QJsonObject object;
            if (make_script_object(document.object(), &object, &error)) {
              QJsonArray objects =
                  current->value(QStringLiteral("plan_objects")).toArray();
              objects.append(object);
              current->insert(QStringLiteral("plan_objects"), objects);
              candidate.arguments_json = QJsonDocument(*current)
                                             .toJson(QJsonDocument::Compact)
                                             .toStdString();
              candidate.declaration.clear();
              if (accept_state(candidate, &candidate_snapshot, &error,
                               &provider_attempted)) {
                ok = true;
                state_changed = true;
              }
            }
          }
        }
      } else if (call.name == kHouseModelTool) {
        QJsonParseError parse_error;
        const QJsonDocument document = QJsonDocument::fromJson(
            QByteArray::fromStdString(call.arguments_json), &parse_error);
        if (parse_error.error != QJsonParseError::NoError ||
            !document.isObject() ||
            !document.object().value(QStringLiteral("model")).isObject()) {
          error = "invalid_house_model";
        } else {
          std::string declaration;
          std::string model_error;
          if (!house_model_to_declaration(
                  document.object().value(QStringLiteral("model")).toObject(),
                  &declaration, &model_error)) {
            error = "house_model_invalid: " + model_error;
          } else {
            const auto compiled =
                compile_house_declaration(declaration);
            if (!compiled.ok) {
              error = "house_model_compile_failed: " + compiled.error;
            } else {
              candidate = HouseAiState{};
              candidate.declaration = declaration;
              if (accept_state(candidate, &candidate_snapshot, &error,
                               &provider_attempted)) {
                ok = true;
                state_changed = true;
              }
            }
          }
        }
      } else if (call.name == kHouseReferenceTool) {
        QJsonParseError parse_error;
        const QJsonDocument document = QJsonDocument::fromJson(
            QByteArray::fromStdString(call.arguments_json), &parse_error);
        std::string section = "overview";
        if (parse_error.error == QJsonParseError::NoError &&
            document.isObject()) {
          const QString requested = document.object()
                                        .value(QStringLiteral("section"))
                                        .toString();
          if (!requested.isEmpty()) section = requested.toStdString();
        }
        if (!valid_house_decl_reference_section(section)) {
          error = "unknown_house_reference_section";
        } else {
          reference_text = house_decl_reference_text(section);
          ok = true;
        }
      } else if (call.name == kHouseDeclarationTool) {
        QJsonParseError parse_error;
        const QJsonDocument document = QJsonDocument::fromJson(
            QByteArray::fromStdString(call.arguments_json), &parse_error);
        const QString declaration =
            parse_error.error == QJsonParseError::NoError &&
                    document.isObject()
                ? document.object()
                      .value(QStringLiteral("declaration"))
                      .toString()
                : QString();
        if (declaration.trimmed().isEmpty()) {
          error = "invalid_house_declaration";
        } else {
          const auto compiled =
              compile_house_declaration(declaration.toStdString());
          if (!compiled.ok) {
            error = "house_declaration_compile_failed: " + compiled.error;
          } else {
            candidate = HouseAiState{};
            candidate.declaration = declaration.toStdString();
            if (accept_state(candidate, &candidate_snapshot, &error,
                             &provider_attempted)) {
              ok = true;
              state_changed = true;
            }
          }
        }
      } else {
        error = "unknown_tool";
      }

      if (ok && state_changed) {
        state = candidate;
        if (apply_provider_) last_snapshot = candidate_snapshot;
      } else if (!ok && provider_attempted && !state_empty(state) &&
                 apply_provider_) {
        // The controller may have partially changed before rejecting an
        // invalid candidate. Re-apply the last accepted state so visual
        // feedback and the next step use it.
        (void)apply_provider_(state);
      }

      QJsonObject tool_content{{QStringLiteral("ok"), ok}};
      if (!reference_text.empty()) {
        tool_content.insert(QStringLiteral("reference"),
                            QString::fromStdString(reference_text));
      }
      if (!ok) {
        tool_content.insert(QStringLiteral("error"),
                            QString::fromStdString(error));
        result.errors.push_back(error);
        feedback.push_back(error);
      }
      report(progress_, tool_step, call.name, call.arguments_json, ok, error);
      history.push_back({"tool",
                         QJsonDocument(tool_content)
                             .toJson(QJsonDocument::Compact)
                             .toStdString(),
                         {},
                         call.id,
                         {}});
      if (!ok) {
        failed = true;
        for (std::size_t j = i + 1; j < calls.size(); ++j) {
          ++tool_step;
          const std::string skipped = "not executed after previous failure";
          report(progress_, tool_step, calls[j].name,
                 calls[j].arguments_json, false, skipped);
          const QJsonObject skipped_content{
              {QStringLiteral("ok"), false},
              {QStringLiteral("error"), QString::fromStdString(skipped)}};
          history.push_back({"tool",
                             QJsonDocument(skipped_content)
                                 .toJson(QJsonDocument::Compact)
                                 .toStdString(),
                             {},
                             calls[j].id,
                             {}});
        }
        break;
      }
    }
    if (failed) {
      unresolved_failure = true;
      if (step + 1 >= max_steps) break;
    } else {
      unresolved_failure = false;
      feedback.clear();
    }
  }

  result.step_limit_reached = !completed && result.steps >= max_steps;
  if (result.step_limit_reached)
    result.errors.push_back("ai_step_limit_reached");
  result.done = completed;
  result.ok = completed && !unresolved_failure && !state_empty(state);
  if (result.ok) {
    if (!state.declaration.empty())
      result.declaration = state.declaration;
    else
      result.arguments_json = state.arguments_json;
  } else {
    result.arguments_json.clear();
    result.declaration.clear();
  }
  return result;
}

}  // namespace sketchcad::house_ai
