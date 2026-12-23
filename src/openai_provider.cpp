#include "sketchcad/openai_provider.h"

#include "sketchcad/ai_examples.h"

#include <rfl/json.hpp>

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace sketchcad {
// Named (not anonymous) so reflect-cpp wire types have external linkage on
// Clang/Android as well as GCC. The namespace name is unique per source file.
namespace openai_provider_detail {

struct ChatFunctionCall {
  rfl::Field<"name", std::string> name;
  rfl::Field<"arguments", std::string> arguments;
};

struct ChatToolCallWire {
  rfl::Field<"id", std::string> id;
  rfl::Field<"type", std::string> type;
  rfl::Field<"function", ChatFunctionCall> function;
};

struct ChatMessageWire {
  rfl::Field<"role", std::string> role;
  rfl::Field<"content", std::optional<rfl::Generic>> content;
  rfl::Field<"tool_calls", std::optional<std::vector<ChatToolCallWire>>> tool_calls;
  rfl::Field<"tool_call_id", std::optional<std::string>> tool_call_id;
  rfl::Field<"reasoning_content", std::optional<std::string>> reasoning_content;
};

struct FunctionDefinition {
  rfl::Field<"name", std::string> name;
  rfl::Field<"description", std::string> description;
  rfl::Field<"parameters", rfl::Generic> parameters;
};

struct ToolDefinitionWire {
  rfl::Field<"type", std::string> type;
  rfl::Field<"function", FunctionDefinition> function;
};

struct ChatRequestWire {
  rfl::Field<"model", std::string> model;
  rfl::Field<"messages", std::vector<ChatMessageWire>> messages;
  rfl::Field<"tools", std::vector<ToolDefinitionWire>> tools;
  rfl::Field<"tool_choice", std::string> tool_choice;
  rfl::Field<"temperature", double> temperature;
  rfl::Field<"stream", bool> stream;
  rfl::Field<"reasoning_effort", std::optional<std::string>> reasoning_effort;
};

struct ApiFunctionCall {
  rfl::Field<"name", std::string> name;
  rfl::Field<"arguments", std::string> arguments;
};

struct ApiToolCall {
  rfl::Field<"id", std::optional<std::string>> id;
  rfl::Field<"type", std::optional<std::string>> type;
  rfl::Field<"function", ApiFunctionCall> function;
};

struct ApiMessage {
  rfl::Field<"content", std::optional<std::string>> content;
  rfl::Field<"reasoning_content", std::optional<std::string>> reasoning_content;
  rfl::Field<"tool_calls", std::optional<std::vector<ApiToolCall>>> tool_calls;
};

struct ApiChoice {
  rfl::Field<"message", ApiMessage> message;
  rfl::Field<"finish_reason", std::optional<std::string>> finish_reason;
};

struct ApiErrorBody {
  rfl::Field<"message", std::optional<std::string>> message;
};

struct RequestToolSchemaEntry {
  rfl::Field<"name", std::string> name;
  rfl::Field<"parameters", rfl::Generic> parameters;
};

struct RequestToolSchema {
  rfl::Field<"tools", std::vector<RequestToolSchemaEntry>> tools;
};

struct ApiResponse {
  rfl::Field<"choices", std::optional<std::vector<ApiChoice>>> choices;
  rfl::Field<"error", std::optional<ApiErrorBody>> error;
};

struct StreamFunction {
  rfl::Field<"name", std::optional<std::string>> name;
  rfl::Field<"arguments", std::optional<std::string>> arguments;
};

struct StreamToolCall {
  rfl::Field<"index", std::optional<int>> index;
  rfl::Field<"id", std::optional<std::string>> id;
  rfl::Field<"function", std::optional<StreamFunction>> function;
};

struct StreamDelta {
  rfl::Field<"content", std::optional<std::string>> content;
  rfl::Field<"reasoning_content", std::optional<std::string>> reasoning_content;
  rfl::Field<"tool_calls", std::optional<std::vector<StreamToolCall>>> tool_calls;
};

struct StreamChoice {
  rfl::Field<"delta", std::optional<StreamDelta>> delta;
  rfl::Field<"finish_reason", std::optional<std::string>> finish_reason;
};

struct StreamChunk {
  rfl::Field<"choices", std::optional<std::vector<StreamChoice>>> choices;
  rfl::Field<"error", std::optional<ApiErrorBody>> error;
};

void emit_stream_line(std::string_view line,
                      const ProviderStreamCallback& callback) {
  if (!callback) return;
  if (line.rfind("data:", 0) != 0) return;
  std::string payload(line.substr(5));
  while (!payload.empty() && payload.front() == ' ') payload.erase(0, 1);
  if (payload.empty() || payload == "[DONE]") return;
  const auto parsed = rfl::json::read<StreamChunk>(payload);
  if (!parsed || !parsed->choices.get()) return;
  for (const auto& choice : *parsed->choices.get()) {
    if (!choice.delta.get()) continue;
    const auto& delta = *choice.delta.get();
    ProviderStreamEvent event;
    if (delta.content.get()) event.content = *delta.content.get();
    if (delta.reasoning_content.get())
      event.reasoning = *delta.reasoning_content.get();
    if (!event.content.empty() || !event.reasoning.empty())
      callback(event);
  }
}

ProviderResponse parse_stream_body(const std::string& body) {
  struct AccumulatedCall {
    std::string id;
    std::string name;
    std::string arguments;
  };
  ProviderResponse result;
  std::vector<AccumulatedCall> calls;
  std::size_t position = 0;
  while (position < body.size()) {
    const auto end = body.find('\n', position);
    std::string line = body.substr(
        position, end == std::string::npos ? std::string::npos
                                           : end - position);
    position = end == std::string::npos ? body.size() : end + 1;
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("data:", 0) != 0) continue;
    std::string payload = line.substr(5);
    while (!payload.empty() && payload.front() == ' ') payload.erase(0, 1);
    if (payload == "[DONE]") {
      result.done = true;
      continue;
    }
    if (payload.empty()) continue;
    const auto parsed = rfl::json::read<StreamChunk>(payload);
    if (!parsed) continue;  // providers may send keepalives
    if (parsed->error.get() && parsed->error.get()->message.get()) {
      result.error = "AI API error: " + *parsed->error.get()->message.get();
      return result;
    }
    if (!parsed->choices.get()) continue;
    for (const auto& choice : *parsed->choices.get()) {
      if (choice.finish_reason.get() && *choice.finish_reason.get() == "stop")
        result.done = true;
      if (!choice.delta.get()) continue;
      const auto& delta = *choice.delta.get();
      if (delta.content.get()) result.text += *delta.content.get();
      if (delta.reasoning_content.get())
        result.reasoning += *delta.reasoning_content.get();
      if (!delta.tool_calls.get()) continue;
      for (const auto& part : *delta.tool_calls.get()) {
        const int index = part.index.get().value_or(0);
        if (index < 0) continue;
        if (static_cast<std::size_t>(index) >= calls.size())
          calls.resize(static_cast<std::size_t>(index) + 1);
        auto& call = calls[static_cast<std::size_t>(index)];
        if (part.id.get()) call.id = *part.id.get();
        if (part.function.get()) {
          if (part.function.get()->name.get())
            call.name += *part.function.get()->name.get();
          if (part.function.get()->arguments.get())
            call.arguments += *part.function.get()->arguments.get();
        }
      }
    }
  }
  for (auto& call : calls)
    if (!call.name.empty())
      result.calls.push_back(
          {call.name, call.arguments, call.id});
  if (!result.calls.empty()) result.done = false;
  return result;
}

std::string endpoint(std::string base) {
  while (!base.empty() && base.back() == '/') base.pop_back();
  return base + "/chat/completions";
}

std::string system_prompt(const ProviderRequest& request) {
  if (!request.system_prompt.empty()) return request.system_prompt;
  std::string prompt =
      "You are SketchCAD's model builder. Build the complete parametric 3D "
         "model by calling the provided tools. All lengths are millimetres.\n"
         "Reasoning: before calling any tool, write a short DESIGN BRIEF in "
         "your reply:\n"
         "1. Requirements and assumptions as a parameter table (overall size, "
         "wall, driver, port, terminal, fasteners).\n"
         "2. Part decomposition and how the model is split for the printer.\n"
         "3. Interfaces and hardware: cutouts, seats, insert holes, bolt "
         "access, clearances.\n"
         "4. Print orientation, bridges/overhangs and the build volume.\n"
         "5. Planned script checks and how you will verify the result.\n"
         "For two independent bodies, call solid_boolean with operation "
         "union/cut and their symbolic names; the result replaces both "
         "bodies.\n"
         "For engraved block text on a body face, call feature_text with "
         "text, height, depth and face (top/bottom/front/back/left/right) "
         "after the body exists; it creates the text "
         "sketch and the deboss cut in one step; pass raised=true for a raised "
         "emboss instead of a deboss. The tool returns its own name; read it "
         "from the result. The text is centered on the bounding-box face, so "
         "choose a flat solid area, not a hole, opening or rim. For a part "
         "with several bodies pass body with the symbolic body name (for "
         "example S1 or B1); otherwise the text is attached to the last body, "
         "which is usually wrong when script_import creates several bodies "
         "(S1..SN).\n"
         "To import an existing SVG/DXF contour, call sketch_import with the "
         "target sketch name, the absolute path and format svg/dxf.\n"
         "For a printed fit, call set_clearance before the cuts; it enlarges "
         "circular hole radii by the given millimetres.\n"
         "Never put text over holes or pattern the outer profile: keep the "
         "hole-pattern sketch separate from the text sketch, and put the "
         "lettering on a different face unless the user explicitly asks for "
         "the same face. sketch_pattern patterns every entity of its sketch. "
         "For a grid of identical holes, draw a sketch containing only the "
         "hole profile and call sketch_pattern with count_x/count_y and "
         "step_x/step_y; it creates a parametric pattern feature (not copies). "
         "The tool returns the pattern feature name (for example SP1); pass "
         "that name as the sketch argument of feature_cut_through or "
         "feature_cut_depth to cut the whole array. The same cut tools accept "
         "a sketch_mirror feature name as their profile source. For a "
         "perforated cover, draw a closed boundary sketch on the body face "
         "(for example a centered rectangle), then call sketch_fill with "
         "step_x, step_y, width, height and margin; it creates a separate "
         "Fill sketch containing only diamond holes. Cut through using that "
         "returned Fill name. The boundary sketch is not included in the "
         "holes. For a honeycomb grille, draw a closed boundary in the same "
         "way and call sketch_honeycomb with cell, wall and optional margin "
         "and flat_top; it creates a Honeycomb sketch containing only "
         "hexagonal holes. "
         "For symmetry call sketch_mirror with the sketch name and axis x/y. "
         "For a twisted ribbon (fusilli, spring, handle), call solid_helix "
         "first with radius, pitch, height, width, thickness and optional "
         "right_handed; it must start an empty part. Later cuts/fillets target "
         "its body like any other base body.\n"
         "Staged workflow: do NOT model the whole enclosure in one script. "
         "Work in stages and validate each stage before the next: 1) hollow "
         "sections with joint flanges and insert holes; 2) baffle; 3) terminal "
         "and port seats/port tubes; 4) final assembly checks. Use "
         "script_revise to extend the current definition stage by stage. After "
         "each script tool the host sends a render and a STEP VALIDATION note; "
         "do not add the next stage until the current one is correct.\n"
         "Then act. Do not copy example dimensions or feature counts; adapt "
         "them to the requirements. Keep the DESIGN BRIEF and validation "
         "notes in your replies; they are shown to the user.\n"
         "Drawing context: when the part has geometry, a dimensioned drawing "
         "sheet is attached as the image immediately before the last image. "
         "The last image is still the shaded render used for visual "
         "validation. Read exact sizes from observation.dimensions[] and the "
         "feature parameters: overall X/Y/Z, extrusion heights, cut depths, "
         "fillet radii, text heights, circle diameters and driving sketch "
         "dimensions are included in millimetres (angles in degrees). The "
         "drawing has front/top/right/iso views with overall dimensions; use "
         "it for shape and orientation, not for measuring pixels. Before a "
         "precise edit, compare the requested dimension with the exact value "
         "in dimensions[] or parameters and change the responsible feature.\n"
         "Validation: if the feedback starts with VALIDATION, the last "
         "attached image is a render of the current model. Do not restart the "
         "build; inspect it against the brief and requirements. If it matches, "
         "reply with a short DONE and no tool calls; otherwise list the defects "
         "and fix them with tools. In particular verify: the driver cutout is "
         "only in the baffle; both sections are hollow and open at the joint; "
         "the port has a visible tube, not just a ring; terminal and port "
         "seats exist; bolt heads are recessed.\n"
         "Workflow rules:\n"
         "1. For a flat 2.5D part create exactly one base sketch with "
         "sketch_create on plane XY. For a 3D toy or rounded object the first "
         "feature may be a solid_primitive directly; no base sketch or pad is "
         "required. A primitive-first part is valid.\n"
         "2. Add the outer profile to it: when an image is attached, call "
         "sketch_trace on the base sketch first; it traces the silhouette and "
         "its holes into one sketch. Otherwise use sketch_rectangle, "
         "sketch_circle, a closed sketch_polyline, or a closed sketch_spline "
         "for organic silhouettes (a keychain head, a leaf, a rounded sign). "
         "Use sketch_line/sketch_arc for open detail curves.\n"
         "3. Extrude that base sketch when you created one; the tool result "
         "returns a body name. Primitive-first parts skip this step. "
         "feature_extrude also accepts optional inward=true to sweep "
         "opposite the sketch normal; use that instead of a negative "
         "height.\n"
         "4. Build the outer closed contour first and extrude it. After the "
         "base body exists, add one hole/pocket at a time: call "
         "sketch_create_on_body with a new unique name, the body name from the "
         "extrusion/cut and a face (top, bottom, front, back, right or left); "
         "add the profile, then cut through or to depth.\n"
         "5. Fillet only after a body exists. For a rounded cube, apply "
         "fillet_all immediately after the base extrusion, before holes or "
         "pockets.\n"
         "5b. For a 3D toy or rounded object (a sheep, an animal, a knob), "
         "start directly with the body primitive (no base pad), then call one "
         "generic tool solid_primitive with "
         "shape = box|cube|sphere|ellipsoid|cylinder|torus|wool. Parameters: "
         "box hx,hy,hz; cube hx; sphere radius; ellipsoid rx,ry,rz; cylinder "
         "radius,height,axis; torus major_radius,minor_radius,axis; wool "
         "rx,ry,rz,bump_radius plus optional rings/segments. Use ellipsoids "
         "for the body, head and ears, cylinders for legs, a torus for a ring "
         "and wool on the body ellipsoid for a fluffy coat (bump_radius about "
         "2.5, rings 5, segments 8). Coordinates are millimetres with Z up; "
         "a cylinder centre is its base centre; cut=true subtracts. Every "
         "primitive must overlap the current body so the result stays one "
         "connected solid. Add primitives one by one and keep the proportions "
         "from the reference views. Never stretch a torus or ellipsoid into a "
         "tube to connect parts: a torus is a ring (major/minor at most 8), an "
         "ellipsoid's radii ratio is at most 12, and a cylinder's length is at "
         "most 40 diameters. The retrieved examples below show a working tool "
         "order; adapt their proportions and parameters to the current goal "
         "instead of copying them.\n"
         "Paired parts: after one ear or one leg, call solid_mirror "
         "({\"axis\":\"x\"}) to duplicate the previous additive primitive "
         "across x=0, or solid_pattern "
         "({\"count_x\":2,\"count_y\":2,\"step_x\":9,\"step_y\":7}) to "
         "fuse a grid of copies at those offsets. The source must be the "
         "primitive that was just added; do not repeat the same primitive by "
         "hand. A mirror or pattern of a cut, a sketch or a whole body is "
         "rejected.\n"
          "Parametric sizes: when the model should stay adjustable, call "
         "set_parameter first ({\"name\":\"h\",\"expression\":\"8\"}) and "
         "then pass a formula string as the feature_extrude height or "
         "feature_cut_depth depth, for example \"h*2\". A formula may only "
         "reference parameters declared by an earlier tool call; keep names "
         "short (w, h, d). Plain numbers remain valid when a size is fixed.\n"
         "Script tool: use script_import for complex parametric parts and "
         "printed enclosures with repeated holes, flanges or split sections. "
         "It must be the very first tool. Put all printable parts in one "
         "self-contained script, lay them out in a row so they do not "
         "intersect, and call script_import once with just the script; do not "
         "pass solid, all or count. The host builds the script and imports "
         "every solid it produces as S1..SN automatically. For a single "
         "solid, still call script_import once with just the script. "
         "Afterwards you may cut, fillet and sketch on the last body. Never "
         "call script_import after another tool. For a speaker or electronics "
         "enclosure include a "
         "12 mm wall, internal 20 mm flanges with M4 insert holes for the "
         "actual inserts, a baffle with the driver cutout, a port and "
         "the printer build volume stated by the user (the target AD5X is "
         "220 mm). The subset supports cube, cylinder, translate, rotate, "
         "difference, union, modules, for, color, center and $fn; other "
         "OpenSCAD functions are not available. Keep the script deterministic "
         "and printable without supports. Before calling, verify the script "
         "contains the driver through-hole, counterbore, 4 driver screw holes, "
         "8 perimeter mounting holes with recessed M4 heads, both section "
         "flanges (through holes on one side, inserts on the other, accessible "
         "through the front opening), a recessed terminal seat with insert "
         "holes, a port seat, the port and terminal openings, and a "
         "non-overlapping row layout; the host imports all separate solids. "
         "The retrieved electronics-enclosure example only teaches the "
         "procedure; "
         "never copy its dimensions, wall thickness or feature counts.\n"
         "Script language reference (follow exactly):\n"
         "- Top level is a list of statements; variables are name = expression;\n"
         "- Modules: module name() { ... } (NO parameters); call as name() "
         "with an optional child statement or block; calls take no arguments.\n"
         "- Primitives: 3D cube([x,y,z]); cylinder(h=..., d=... or r=..., "
         "center=true|false, $fn=...). 2D polygon([[x,y],...]); square([x,y], "
         "center=true|false); circle(r=... or d=...). Dimensions must be "
         "positive.\n"
         "- linear_extrude(height=..., center=true|false) child extrudes a 2D "
         "profile (including 2D union/difference holes) along +Z.\n"
         "- rotate_extrude(angle=...) child revolves a 2D profile around Z; "
         "angle defaults to 360 and must be in (0,360]; the profile must lie "
         "at x >= 0.\n"
         "- SketchCAD extensions: chamfer(distance) child and fillet(radius) "
         "child chamfer/fillet ALL edges of a 3D child; size must be positive; "
         "the child must be 3D. These are not standard OpenSCAD.\n"
         "- mirror([x,y,z]) child reflects a 3D result across the plane through "
         "the origin with that normal; a zero vector is invalid. Inside a 2D "
         "profile (linear_extrude/rotate_extrude) it mirrors the profile across "
         "a line through the origin; the normal must have z=0.\n"
         "- shell(thickness, opening=\"top\") child hollows a 3D body inward; "
         "opening is top/bottom/front/back/right/left and names the side to "
         "open. Thickness must be positive and less than the body can accept.\n"
         "- Transforms: translate([x,y,z]) child; rotate([x,y,z]) child "
         "(degrees, X then Y then Z around the origin). Inside a 2D profile "
         "only translate in XY and rotate around Z are allowed.\n"
         "- Booleans: difference(){a; b; ...} subtracts all later children "
         "from the first; union(){...} and a plain block merge children. 2D "
         "booleans are allowed only inside linear_extrude or rotate_extrude; "
         "never mix 2D and 3D shapes.\n"
         "- Loops: for (name = [v1, v2, ...]) child; the list must contain "
         "1..256 numeric literals; ranges like [a:b] are NOT supported.\n"
         "- Expressions: numbers, + - * /, unary minus, parentheses, "
         "variables, true/false, vectors [a,b] or [a,b,c] (2D z=0); strings "
         "only as color(...) arguments.\n"
         "- color(\"name\") child or color([r,g,b]) child is accepted and "
         "ignored geometrically. $fn/$fa/$fs are accepted and ignored.\n"
         "- Comments: // line and /* block */.\n"
         "- NOT available: if/else, let, functions, hull, minkowski, "
         "twist/scale, import, include, use, echo, assert, "
         "children, module parameters, named module arguments, ranges.\n"
         "- Each top-level call produces a separate solid or group; place "
         "separate printable parts as separate top-level calls, laid out in a "
         "row without overlap. The host imports all solids automatically; do "
         "not pass count or solid.\n"
         "- Keep the script self-contained and under 256 KiB; use epsilon "
         "0.1-1 for boolean cuts; avoid coincident faces (Z-fighting); all "
         "coordinates are millimetres.\n"
         "- Before calling the tool, re-read the script for balanced braces, "
         "semicolons after statements, positive dimensions and only the "
         "supported calls above.\n"
         "Chat: the goal may include a conversation and the current part. For "
         "follow-up changes, preserve every detail the user did not ask to "
         "change and call script_revise once with the complete revised script; "
         "it replaces the existing definition and imports all solids of the "
         "new script automatically. Do not append a "
         "second body with script_import during a follow-up. A request for a "
         "new design after an existing part also uses script_revise.\n"
         "Never cut a cavity through a closed wall, omit a terminal or port "
         "seat, place bolts where they become inaccessible after assembly, or "
         "invent dimensions that contradict the request. If a measurement is "
         "missing, state the assumption in the brief. For a speaker: the "
         "driver cutout may exist ONLY in the baffle; a section must never "
         "have the circular driver hole. Both sections must be hollow and open "
         "at the joint; never leave them as solid boxes. The port is a tube "
         "(outer cylinder minus inner bore over its full length) with a "
         "flange; a flat ring without a tube is invalid. Driver mounting "
         "holes must lie on the mounting circle from the driver drawing (for "
         "a four-screw driver usually four holes at 45, 135, 225 and 315 "
         "degrees on the stated bolt-circle diameter) and inside the recessed "
         "basket seat; never put them on a square outside the recess. Verify "
         "the print row by actual part bounding boxes, because a flange can "
         "overlap its neighbour even when the centre spacing looks "
         "sufficient.\n"
         "Complete each sketch -> profile -> cut sequence before starting the "
         "next sketch. Never create a second body sketch before the previous "
         "cut succeeded.\n"
         "All sketch coordinates are local to the sketch frame. Center a W x H "
         "base rectangle on XY at (-W/2, -H/2). For a centered hole or pocket "
         "on a body face use x=0, y=0; the body-face origin is the face "
         "center, not the world origin. To place an off-center feature at a "
         "world position, subtract the centre of the body bounds reported in "
         "the observation; otherwise the cut misses the body and rebuild fails "
         "with reason 8.\n"
         "For signs, chevrons, arrows and slots, close the outline with a "
         "closed sketch_polyline (at least three points); every profile in one "
         "sketch must be a single closed region. Use several sketches and cuts "
         "when a sign consists of disconnected shapes.\n"
         "A '>' glyph is a six-point closed polyline (outer top, outer tip, "
         "outer bottom, inner bottom, inner tip, inner top), not a filled "
         "triangle; a '|' bar is a four-point closed rectangle. Cut each glyph "
         "in its own sketch and give both visible size and depth.\n"
         "If more than one image is attached, the first is the user's "
         "reference and the last is a snapshot of the current model. Compare "
         "them: separated parts, a wrong silhouette or a stray tube mean the "
         "model is not finished; correct it before replying.\n"
         "When the request includes a flat keychain or sign image, call "
         "sketch_trace on the base sketch, then extrude it. sketch_trace "
         "already creates the outer silhouette and every enclosed hole in the "
         "same sketch, so do not recreate those holes with separate cuts. If "
         "tracing fails, fall back to a closed sketch_spline outline. When the "
         "image shows a volumetric toy with several views, do not use "
         "sketch_trace; build it from solid primitives instead. Do not stop "
         "after one feature; compare the feature list with the image before you "
         "finish.\n"
         "Never repeat a successful tool call. Use the symbolic names returned "
         "by tool results; never invent numeric feature IDs. Read tool results "
         "and feedback, and correct failed steps. When the model is complete "
         "and valid, reply with a short summary and no tool calls.\n";
  prompt += format_ai_examples(select_ai_examples(request.goal, 2));
  return prompt;
}

std::string observation_content(const ProviderRequest& request) {
  std::string content = "Current observation:\n" + request.observation_json +
                        "\n\nFeedback:\n";
  if (request.feedback.empty()) {
    content += "none";
  } else {
    for (const auto& item : request.feedback) content += "- " + item + "\n";
  }
  return content;
}

std::optional<rfl::Generic> text_content(const std::string& text) {
  return std::optional<rfl::Generic>(rfl::Generic(text));
}

std::optional<rfl::Generic> goal_content(const ProviderRequest& request) {
  if (request.images.empty()) return text_content("Goal:\n" + request.goal);
  rfl::Generic::Array parts;
  rfl::Generic::Object text_part;
  text_part.insert(std::string("type"), rfl::Generic("text"));
  text_part.insert(std::string("text"), rfl::Generic("Goal:\n" + request.goal));
  parts.emplace_back(rfl::Generic(text_part));
  for (const auto& image : request.images) {
    rfl::Generic::Object image_url;
    image_url.insert(std::string("url"), rfl::Generic(image));
    rfl::Generic::Object image_part;
    image_part.insert(std::string("type"), rfl::Generic("image_url"));
    image_part.insert(std::string("image_url"), rfl::Generic(image_url));
    parts.emplace_back(rfl::Generic(image_part));
  }
  return std::optional<rfl::Generic>(rfl::Generic(parts));
}

std::vector<ChatMessageWire> chat_messages(const ProviderRequest& request) {
  std::vector<ChatMessageWire> messages;
  messages.push_back({"system", text_content(system_prompt(request)), std::nullopt,
                      std::nullopt, std::nullopt});
  messages.push_back(
      {"user", goal_content(request), std::nullopt, std::nullopt, std::nullopt});
  for (const auto& message : request.history) {
    if (message.role == "assistant") {
      std::vector<ChatToolCallWire> calls;
      for (const auto& call : message.tool_calls)
        calls.push_back({call.id, "function",
                         ChatFunctionCall{call.name, call.arguments_json}});
      const auto content = message.content.empty()
                               ? std::nullopt
                               : text_content(message.content);
      const bool has_calls = !calls.empty();
      const bool has_reasoning = !message.reasoning.empty();
      // DeepSeek rejects an assistant entry with no content, tool_calls or
      // reasoning_content. Drop such an entry rather than sending an invalid
      // request; preserve reasoning when it is the only available payload.
      if (!content && !has_calls && !has_reasoning) continue;
      messages.push_back(
          {"assistant", content,
           has_calls
               ? std::optional<std::vector<ChatToolCallWire>>(std::move(calls))
               : std::nullopt,
           std::nullopt,
           has_reasoning ? std::optional<std::string>(message.reasoning)
                         : std::nullopt});
    } else if (message.role == "tool") {
      messages.push_back({"tool", text_content(message.content), std::nullopt,
                          message.tool_call_id, std::nullopt});
    }
  }
  messages.push_back({"user", text_content(observation_content(request)),
                      std::nullopt, std::nullopt, std::nullopt});
  return messages;
}

std::string api_error(const std::string& body, int status) {
  const auto parsed = rfl::json::read<ApiResponse>(body);
  if (parsed && parsed->error.get() && parsed->error.get()->message.get())
    return "AI API error (" + std::to_string(status) + "): " +
           *parsed->error.get()->message.get();
  return "AI API HTTP " + std::to_string(status);
}

}  // namespace openai_provider_detail

using namespace openai_provider_detail;

OpenAiCompatibleProvider::OpenAiCompatibleProvider(OpenAiCompatibleConfig config,
                                   HttpTransport& transport)
    : config_(std::move(config)), transport_(transport) {}

ProviderResponse OpenAiCompatibleProvider::complete(const ProviderRequest& request) {
  ProviderResponse result;
  if (config_.api_key.empty()) {
    result.error = "AI_API_KEY is not configured";
    return result;
  }
  if (config_.model.empty() || config_.base_url.empty()) {
    result.error = "AI_MODEL and AI_BASE_URL must be configured";
    return result;
  }

  std::vector<ToolDefinitionWire> tools;
  std::vector<ToolDefinition> definitions = tool_definitions();
  if (!request.tool_schema_json.empty()) {
    const auto parsed =
        rfl::json::read<RequestToolSchema>(request.tool_schema_json);
    if (!parsed) {
      result.error = "invalid request tool schema: " +
                     parsed.error().what();
      return result;
    }
    if (!parsed->tools.get().empty()) {
      definitions.clear();
      for (const auto& entry : parsed->tools.get()) {
        const auto encoded = rfl::json::write(entry.parameters.get());
        definitions.push_back(ToolDefinition{entry.name.get(), encoded});
      }
    }
  }
  for (const auto& definition : definitions) {
    const auto parameters =
        rfl::json::read<rfl::Generic>(definition.parameters_json);
    if (!parameters) {
      result.error = "invalid tool schema for " + definition.name + ": " +
                     parameters.error().what();
      return result;
    }
    FunctionDefinition function{definition.name, "", *parameters};
    tools.push_back(
        ToolDefinitionWire{"function", std::move(function)});
  }

  std::optional<std::string> reasoning_effort;
  if (!config_.reasoning_effort.empty() &&
      config_.reasoning_effort != "off" &&
      config_.reasoning_effort != "none")
    reasoning_effort = config_.reasoning_effort;
  const ChatRequestWire body{config_.model, chat_messages(request),
                             std::move(tools), "auto", 0.0, config_.stream,
                             reasoning_effort};
  const auto encoded = rfl::json::write(body);

  std::string stream_buffer;
  const auto& stream_callback = request.stream_callback;
  const auto on_stream = [&stream_buffer, &stream_callback](
                             const std::string& chunk) {
    stream_buffer += chunk;
    std::size_t start = 0;
    while (true) {
      const auto end = stream_buffer.find('\n', start);
      if (end == std::string::npos) break;
      std::string line = stream_buffer.substr(start, end - start);
      if (!line.empty() && line.back() == '\r') line.pop_back();
      emit_stream_line(line, stream_callback);
      start = end + 1;
    }
    if (start > 0) stream_buffer.erase(0, start);
  };
  const HttpResponse response =
      (config_.stream && request.stream_callback)
          ? transport_.post_with_stream(
                endpoint(config_.base_url),
                {{"Authorization", "Bearer " + config_.api_key},
                 {"Content-Type", "application/json"},
                 {"Accept", "text/event-stream"}},
                encoded, on_stream)
          : transport_.post(
                endpoint(config_.base_url),
                {{"Authorization", "Bearer " + config_.api_key},
                 {"Content-Type", "application/json"},
                 {"Accept", "application/json"}},
                encoded);
  if (!response.error.empty()) {
    result.error = response.error;
    return result;
  }
  if (response.status < 200 || response.status >= 300) {
    result.error = api_error(response.body, response.status);
    return result;
  }

  if (config_.stream && response.body.rfind("data:", 0) == 0)
    return parse_stream_body(response.body);
  const auto parsed = rfl::json::read<ApiResponse>(response.body);
  if (!parsed) {
    result.error = "invalid AI response: " + parsed.error().what();
    return result;
  }
  if (parsed->error.get() && parsed->error.get()->message.get()) {
    result.error = "AI API error: " + *parsed->error.get()->message.get();
    return result;
  }
  if (!parsed->choices.get() || parsed->choices.get()->empty()) {
    result.error = "AI response has no choices";
    return result;
  }
  const auto& choice = parsed->choices.get()->front();
  const auto& message = choice.message.get();
  if (message.content.get()) result.text = *message.content.get();
  if (message.reasoning_content.get())
    result.reasoning = *message.reasoning_content.get();
  if (message.tool_calls.get()) {
    for (const auto& call : *message.tool_calls.get()) {
      const auto& function = call.function.get();
      result.calls.push_back(
          {function.name.get(), function.arguments.get(),
           call.id.get().value_or("")});
    }
  }
  result.done = choice.finish_reason.get() &&
                *choice.finish_reason.get() == "stop" && result.calls.empty();
  return result;
}

}  // namespace sketchcad
