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
#include "house/house_measurement.h"
#include "house/house_ai_reference.h"
#include "house/house_model_writer.h"
#include "sketchcad/house_declarative.h"
#include "sketchcad/house_object_library.h"
#include "sketchcad/house_plan.h"
#include "sketchcad/script_model.h"
#include "sketchcad/script_rebuild.h"

namespace sketchcad::house_ai {
namespace {

constexpr const char* kHouseDeclAuthoringPrompt = R"(
House-decl is the only house authoring language and set_house_declaration is the only design tool. Call set_house_declaration with {"declaration":"<complete house-decl>"}. The app compiles the declaration; a successful declaration replaces the whole house. If compilation fails, fix the reported line and resend the complete declaration. house_decl_reference is read-only; call its overview, examples, roofs, openings, materials, limitations, scene, carport, gable_carport, compact_cottage, component_house or components section; for component-only houses use the component_only section; for the gable-carport component reference use component_carport when syntax or proportions are uncertain; for an L-shaped plan use component_l and house.shell_l; for a user-confirmed sketch contour use house.shell_polygon and never change its vertices; if the current house already has house.shell_polygon, preserve its exact parameters—the app rejects changes to the confirmed contour. Use component ID VERSION as ALIAS [in PARENT use SLOT] [anchor ANCHOR] [at X Y Z] [rot RX RY RZ] [set NAME EXPR] [bind NAME EXPR] [material SLOT MATERIAL]... to add a library component to a house; footprint and walls are required only for legacy plans. A house-only declaration has no footprint/walls and builds entirely from components (use house.shell for walls); see component_only. Before authoring, call set_house_measurements with estimated plan width/depth, storeys, wall height, roof kind/rise/overhang, facade and opening counts; treat values without a trusted scale as assumptions. You may call build_house_from_measurements to start from a deterministic component-roof baseline, then refine it with set_house_declaration. Prefer matching file components from the components reference for roof/facade details, and use their IDs/parameters in component lines; do not invent component IDs. In component-only houses: if the photo shows an L-shaped footprint (a recessed wing/corner), use house.shell_l with notch_width/notch_depth and the component_l reference; never approximate an L-shaped house with a rectangle or house.shell. Place gable.panel at the wall center and wall height with rot 0 (its origin is the base center); add a glazing.panel at the same at/rot/size for every window.standard (window components are frame-only); do not add scene.* components to a photo house — they are schematic placeholders and currently look like oversized boxes. Add site.paving only where the reference photo visibly shows paving: one driveway under a carport if present, or the visible front walkway/path; never invent a front_path or extra slabs. The component_carport reference has one driveway under the carport. site.* and porch.* origins are centered, so place them by their X/Y center. roof.gable_carport height is the main roof rise; its carport slope drop is computed, and carport columns must stop at the roof underside, not the eave top. Only the provided tools exist; do not invent tools or return a JSON house schema.

House-decl is line-oriented:
- house "name"; units mm; view iso|iso_left|photo_left. For a low three-quarter image use view photo_left; do not choose iso for a low image (it hides overhang and porch defects).
- Parameters and arithmetic: add top-level `param NAME = EXPRESSION` lines (+, -, *, /, parentheses, references to other parameters; forward references are allowed). Any numeric argument may be a literal, a parameter name, or an expression; wrap an expression containing spaces in parentheses, for example `footprint (width + 0) (depth - 0)`. Integer arguments (storeys, floor index, steps, columns, rows, layers) require an integer result. Use parameters instead of recomputing dependent sizes by hand.
- footprint W D, or footprint polygon x0 y0 x1 y1 ... for closed U/L/composite or non-rectilinear/chamfered plans; vertices are in wall-index order. Never substitute a rectangle or L-shape for a non-rectangular plan.
- walls height H thickness T finish brick|panel|plaster|stone|wood|siding (finish brick, finish panel, finish plaster, finish stone, finish wood, finish siding). Choose finish from the reference: brick/panel for masonry, siding for horizontal boards, wood for timber, plaster for smooth render. Horizontal boards = finish siding even when the colour is brown; do not use finish brick for a brown board wall. material wall sets the slot colour but does not replace finish.
- storeys N (1..10) stacks N floors at wall height H. For a smaller upper floor on a rectangular house add floor INDEX footprint W D (INDEX 2..N; the rectangle is centred in the house footprint). window/door sill is measured from ground: use sill 900 for the ground floor and e.g. sill 3900 for the next floor. roof/gable/roof_trim/gutters/chimney go on the top floor; plinth/stoop/porch stay on the ground. Do not fake storeys with one tall wall. The main gable roof, its trim and gable panel follow the top-floor footprint; use roof_segment when the upper roof differs.
- An attic is not a storey: for one storey plus attic use storeys 1 (or omit storeys), a tall gable roof, `gable wall left|right|front|back`, and windows with sill above the eave (e.g. sill 3300 at walls height 3000). Do not use storeys 2 for an attic. When the catalog brief says 1 storey plus attic, treat the house as attic even if the title says two-storey. Hip attics with dormers: use a hip roof_segment plus `dormer front offset width depth rise sill` for each dormer; a hip attic keeps storeys 1 with a tall hip (rise at least 2000) plus dormer lines and/or windows with sill above the eave; without them it reads as one storey. Do not fake attics as a full second floor.
- window side offset width height sill [columns C rows R layers L frame F] or window wall N offset width height sill (polygon, N is the 0-based wall index in the declared outline). columns 2..8, rows 1..8, layers 1..3, frame 10..200; curtain is optional. Match the mullion grid: use columns 2 rows 2 for a 2x2 divided light; a single vertical bar means rows 1, not every reference.
- door side offset width height sill or door wall N offset width height sill.
- stoop front offset O width W depth D top T thickness T steps N, or stoop wall N offset O width W depth D top T thickness T steps N.
- roof gable ridge x|y rise R overhang O center C thickness T. A hip roof alone does not require a polygon: a rectangular plan can keep footprint W D, side forms and porch with roof_segment hip|gable|lean-to x X y Y width W depth D rise R overhang O [thickness T]. On a polygon or composite plan use the same roof_segment; never mix roof and roof_segment.
- gable left|right|front|back adds the gable face; gable front adds the front wooden gable panel, gable wall front closes a plain wall gable. A gable roof has two gable ends; close both. An unmentioned gable end stays open: for ridge y close the front with gable wall front (wall material) or gable front (only when the reference shows a wooden panel) and close the back with gable back; for ridge x use gable left/right. roof_trim adds fascia and soffit; gutters adds gutters and downspouts. roof_trim requires a main roof with ridge y; gutters require a roof and do not combine with a separate carport.
- carport left width depth centerY columns. Without separate the carport continues the same main roof slope: it requires the main roof with ridge y and must not have its own rise, overhang or thickness. With separate it is an independent lean-to and accepts rise R overhang O thickness T. Use separate only when the reference clearly shows a separate roof; the typical photo reference uses a continuation. An attached carport or porch does not make the house footprint an L/U polygon: keep footprint W D and use the carport/porch commands. Use the carport continuation (no separate) for the standard gable-carport reference; use separate only when the reference clearly shows a distinct lower roof plane.
- porch front offset O width W depth D top T thickness T column_height C steps N [steps_side left|right|center] [steps_width W] [railing] [roof gable|shed|hip|none] [roof_rise R] [roof_overhang O] for a rectangle; a polygon may use porch front only when its wall 0 is a full-width horizontal front wall at y=0. Choose roof from the reference: gable=pediment, shed=one-slope, hip=low hipped, none=open under the main roof. Default gable. Repeat porch, stoop and balcony lines when the reference has more than one; each line creates its own element. When top > 0 the porch is raised: a door behind it must use sill = top and column_height must clear the door; paving margin thickness for a rectangle.
- balcony front offset O width W depth D top T thickness T [railing] [columns 2] for an upper floor; top is absolute from ground and selects the storey. It creates a deck, optional railing and two optional support columns from the ground; no roof/steps.
- Structural proportions matter more than materials. Read them from the reference: windows are typically wider than tall (1200-1800 wide, 1100-1600 tall); avoid narrow tall slits, use columns 1 unless the window is at least 1500 wide, and match the opening count. Roof rise is eave-to-ridge, about 0.18-0.35 of the span for a 20-35 degree pitch, with overhang 250-600 (compact cottages 250-400), thickness 120-180; match the reference pitch and eave. A compact cottage uses footprint about 4500-5500 x 5000-6000 and walls 2500-2800; read overhang and thickness from the reference, not a default 600/180 (a deep overhang casts a heavy shadow). Chimney height is the stack above the eave (not total building height): a chimney that rises above the ridge needs height = roof_rise + 200..500; use a smaller height only when the reference chimney ends on the slope. The cap is added on top and is not part of that height. Add porch railing along the open porch edges (leave a gap at the steps) and balcony railing when the reference has them; if the balcony sits over the porch, align it with the porch.
- plinth H; quoins [size S]; chimney x y width depth height capWidth capHeight; colors wall roof trim panel plinth. Materials use material <slot> <id> with slots wall, roof, panel, plinth, slab, trim, window_frame, glass, wood_frame, accent. Valid ids: plaster_beige, brick_red, brick_brown, roof_gray, roof_brown, wood_honey, stone_beige, paving_gray, white_paint, glass_clear. There is no door slot: use wood_frame. colors are fallback only. Match visible colours: white frames only for white-framed references; beige/wood frames use material window_frame wood_honey. material roof roof_gray renders cool gray; for a warm brown roof use colors roof #5a4a40 and do not assign material roof.
- Photo presets: photo sky partly_cloudy|clear; photo light daylight|golden|overcast; photo grass mixed|lush|olive|dry|dark; photo trees 0..8; photo fence on|off; photo garden on|off; photo environment garden|none. Explicit scene objects use plan millimetres: scene tree, scene shrub, scene boulder, scene path, scene fence, scene garden.
- Preserve every already-correct line when revising. Do not drop a gable, carport, roof_trim, gutters or an opening to make a new snapshot. A declaration replaces the whole house, so include the complete corrected text.
- Attached images are the user reference first, the current plan when available, then the latest render snapshot. Compare the latest render snapshot with the reference, fix concrete defects, and reply DONE with a short summary and no tool calls only when the house is complete. If a requested detail is not supported by the language, say so in the final reply and state the assumption; do not invent commands.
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
  std::string observation;
  if (!state.measurements_json.empty()) {
    observation += "Photo measurements (validated JSON estimates):\n" +
                   state.measurements_json + "\n";
  }
  if (!state.declaration.empty()) {
    observation +=
        "Current house-declaration (complete; preserve correct lines):\n" +
        state.declaration;
    return observation;
  }
  observation += state.arguments_json.empty() ? std::string("{}")
                                              : state.arguments_json;
  return observation;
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
    request.system_prompt = kHouseDeclAuthoringPrompt;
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
              "declaration_active: call set_house_declaration to revise the "
              "house declaration";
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
              "declaration_active: call set_house_declaration to revise the "
              "house declaration";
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
              "declaration_active: call set_house_declaration to revise the "
              "house declaration";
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
              candidate.measurements_json = state.measurements_json;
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
      } else if (call.name == kHouseMeasurementsTool) {
        QJsonParseError parse_error;
        const QJsonDocument document = QJsonDocument::fromJson(
            QByteArray::fromStdString(call.arguments_json), &parse_error);
        if (parse_error.error != QJsonParseError::NoError ||
            !document.isObject()) {
          error = "house_measurements_invalid: expected JSON object";
        } else {
          HouseMeasurementBrief brief;
          std::string measurement_error;
          if (!parse_house_measurements(document.object(), &brief,
                                        &measurement_error)) {
            error = "house_measurements_invalid: " + measurement_error;
          } else {
            candidate = state;
            candidate.measurements_json =
                QJsonDocument(document.object())
                    .toJson(QJsonDocument::Compact)
                    .toStdString();
            ok = true;
            state_changed = true;
          }
        }
      } else if (call.name == kHouseBuildFromMeasurementsTool) {
        if (state.measurements_json.empty()) {
          error = "house_measurements_missing";
        } else {
          QJsonParseError parse_error;
          const QJsonDocument document = QJsonDocument::fromJson(
              QByteArray::fromStdString(state.measurements_json), &parse_error);
          HouseMeasurementBrief brief;
          std::string measurement_error;
          if (parse_error.error != QJsonParseError::NoError ||
              !document.isObject() ||
              !parse_house_measurements(document.object(), &brief,
                                        &measurement_error)) {
            error = "house_measurements_invalid: " + measurement_error;
          } else {
            const std::string declaration =
                house_declaration_from_measurements(brief);
            if (declaration.empty()) {
              error = "house_measurements_unsupported";
            } else {
              const auto compiled = compile_house_declaration(declaration);
              if (!compiled.ok) {
                error = "house_declaration_compile_failed: " + compiled.error;
              } else {
                candidate = HouseAiState{};
                candidate.measurements_json = state.measurements_json;
                candidate.declaration = declaration;
                if (accept_state(candidate, &candidate_snapshot, &error,
                                 &provider_attempted)) {
                  ok = true;
                  state_changed = true;
                }
              }
            }
          }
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
            candidate.measurements_json = state.measurements_json;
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
    result.measurements_json = state.measurements_json;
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
