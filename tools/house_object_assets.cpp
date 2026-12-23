#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <utility>
#include <vector>

#include "sketchcad/part_definition.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch.h"

namespace {

sketchcad::Sketch rectangle(double width, double height) {
  sketchcad::Sketch sketch;
  sketch.create_rectangle({0.0, 0.0}, width, height);
  return sketch;
}

sketchcad::Sketch triangle(double width, double height) {
  sketchcad::Sketch sketch;
  const auto a = sketch.create_point({0.0, 0.0});
  const auto b = sketch.create_point({width, 0.0});
  const auto c = sketch.create_point({width / 2.0, height});
  if (a && b && c) {
    sketch.create_line(*a, *b);
    sketch.create_line(*b, *c);
    sketch.create_line(*c, *a);
  }
  return sketch;
}

sketchcad::Sketch frame(double width, double height, double border) {
  sketchcad::Sketch sketch;
  sketch.create_rectangle({0.0, 0.0}, width, height);
  sketch.create_rectangle({border, border}, width - 2.0 * border,
                          height - 2.0 * border);
  return sketch;
}

sketchcad::Sketch door_with_muntins() {
  sketchcad::Sketch sketch;
  sketch.create_rectangle({0.0, 0.0}, 2400.0, 2100.0);
  for (const double x : {50.0, 650.0, 1250.0, 1850.0}) {
    for (const double y : {50.0, 1100.0}) {
      sketch.create_rectangle({x, y}, 500.0, 950.0);
    }
  }
  return sketch;
}

sketchcad::Sketch door_trim_ring() {
  sketchcad::Sketch sketch;
  sketch.create_rectangle({0.0, 0.0}, 2800.0, 2300.0);
  sketch.create_rectangle({100.0, 50.0}, 2600.0, 2200.0);
  return sketch;
}

sketchcad::Sketch window_with_muntins() {
  sketchcad::Sketch sketch;
  sketch.create_rectangle({0.0, 0.0}, 1400.0, 1200.0);
  sketch.create_rectangle({50.0, 50.0}, 600.0, 500.0);
  sketch.create_rectangle({750.0, 50.0}, 600.0, 500.0);
  sketch.create_rectangle({50.0, 650.0}, 600.0, 500.0);
  sketch.create_rectangle({750.0, 650.0}, 600.0, 500.0);
  return sketch;
}

sketchcad::Sketch circle(double radius) {
  sketchcad::Sketch sketch;
  const auto center = sketch.create_point({0.0, 0.0});
  if (center) sketch.create_circle(*center, radius);
  return sketch;
}

bool write_parametric_glazing(const std::filesystem::path& root) {
  using namespace sketchcad;
  PartDefinition part;
  part.features.push_back(
      {1, PartBoxPrimitive{0, {0, 0, 0}, {700, 600, 15}}});
  part.parameters = {
      {"width", "1400"}, {"height", "1200"}, {"glazing_layers", "2"},
      {"glass_thickness", "9"}, {"cavity", "12"},
      {"half_width", "width/2"}, {"half_height", "height/2"},
      {"glass_stack", "glazing_layers*glass_thickness+(glazing_layers-1)*cavity"},
      {"half_depth", "glass_stack/2"}};
  const auto spec = [&part](const char* name, const char* label,
                            PartParameterType type, PartParameterRole role,
                            const char* unit, bool favorite,
                            std::optional<double> minimum = std::nullopt,
                            std::optional<double> maximum = std::nullopt) {
    PartParameterSpec value;
    value.name = name;
    value.label = label;
    value.type = type;
    value.role = role;
    value.unit = unit;
    value.favorite = favorite;
    value.group = "Стеклопакет";
    value.order = static_cast<int>(part.parameter_specs.size());
    value.minimum = minimum;
    value.maximum = maximum;
    part.parameter_specs.push_back(std::move(value));
  };
  spec("width", "Ширина", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", true, 400, 4000);
  spec("height", "Высота", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", true, 400, 4000);
  spec("glazing_layers", "Число стёкол", PartParameterType::kInteger,
       PartParameterRole::kInput, "count", true, 1, 3);
  spec("glass_thickness", "Толщина стекла", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", false, 1, 20);
  spec("cavity", "Камера", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", false, 0, 30);
  spec("half_width", "Полуширина", PartParameterType::kLength,
       PartParameterRole::kDerived, "mm", false);
  spec("half_height", "Полувысота", PartParameterType::kLength,
       PartParameterRole::kDerived, "mm", false);
  spec("glass_stack", "Толщина пакета", PartParameterType::kLength,
       PartParameterRole::kDerived, "mm", false);
  spec("half_depth", "Полутолщина", PartParameterType::kLength,
       PartParameterRole::kDerived, "mm", false);
  part.parameter_bindings = {
      {"half_width", "feature.1.box.half_x"},
      {"half_height", "feature.1.box.half_y"},
      {"half_depth", "feature.1.box.half_z"}};
  ProjectData project;
  project.part = std::move(part);
  project.next_feature_id = 2;
  const auto bytes = encode_project(project);
  if (!bytes) {
    std::cerr << "cannot encode parametric glazing\n";
    return false;
  }
  std::ofstream file(root / "glazing.sketchcad", std::ios::binary);
  file.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
  return static_cast<bool>(file);
}

bool write_parametric_railing(const std::filesystem::path& root) {
  using namespace sketchcad;
  PartDefinition part;
  part.features.push_back(
      {1, PartBoxPrimitive{0, {0, 940, 0}, {2250, 60, 60}}});
  part.features.push_back(
      {2, PartBoxPrimitive{0, {0, 60, 0}, {2250, 60, 60}}});
  part.features.push_back(
      {3, PartBoxPrimitive{0, {-2250, 500, 0}, {40, 500, 40}}});
  part.features.push_back({4, PartPattern{3, 6, 1, 900, 0}});
  part.parameters = {
      {"length", "4500"}, {"height", "1000"}, {"post_width", "80"},
      {"post_depth", "80"}, {"rail_height", "120"}, {"rail_depth", "120"},
      {"max_spacing", "900"}, {"half_length", "length/2"},
      {"half_height", "height/2"}, {"half_post_width", "post_width/2"},
      {"half_post_depth", "post_depth/2"},
      {"half_rail_height", "rail_height/2"},
      {"half_rail_depth", "rail_depth/2"},
      {"post_count", "ceil(length/max_spacing)+1"},
      {"post_step", "length/(post_count-1)"},
      {"post_start_x", "-half_length"},
      {"post_center_y", "half_height"},
      {"top_rail_center_y", "height-rail_height/2"},
      {"bottom_rail_center_y", "rail_height/2"}};
  const auto spec = [&part](const char* name, const char* label,
                            PartParameterType type, PartParameterRole role,
                            const char* unit, bool favorite,
                            std::optional<double> minimum = std::nullopt,
                            std::optional<double> maximum = std::nullopt) {
    PartParameterSpec value;
    value.name = name;
    value.label = label;
    value.type = type;
    value.role = role;
    value.unit = unit;
    value.favorite = favorite;
    value.group = "Перила";
    value.order = static_cast<int>(part.parameter_specs.size());
    value.minimum = minimum;
    value.maximum = maximum;
    part.parameter_specs.push_back(std::move(value));
  };
  spec("length", "Длина", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", true, 1000, 6000);
  spec("height", "Высота", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", true, 400, 2000);
  spec("post_width", "Ширина стойки", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", true, 20, 200);
  spec("post_depth", "Глубина стойки", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", false, 20, 200);
  spec("rail_height", "Высота поручня", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", false, 20, 300);
  spec("rail_depth", "Глубина поручня", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", false, 20, 300);
  spec("max_spacing", "Максимальный шаг", PartParameterType::kLength,
       PartParameterRole::kInput, "mm", true, 200, 2000);
  const auto derived = [&](const char* name, PartParameterType type,
                           const char* unit) {
    spec(name, name, type, PartParameterRole::kDerived, unit, false);
  };
  derived("half_length", PartParameterType::kLength, "mm");
  derived("half_height", PartParameterType::kLength, "mm");
  derived("half_post_width", PartParameterType::kLength, "mm");
  derived("half_post_depth", PartParameterType::kLength, "mm");
  derived("half_rail_height", PartParameterType::kLength, "mm");
  derived("half_rail_depth", PartParameterType::kLength, "mm");
  derived("post_count", PartParameterType::kInteger, "count");
  derived("post_step", PartParameterType::kLength, "mm");
  derived("post_start_x", PartParameterType::kLength, "mm");
  derived("post_center_y", PartParameterType::kLength, "mm");
  derived("top_rail_center_y", PartParameterType::kLength, "mm");
  derived("bottom_rail_center_y", PartParameterType::kLength, "mm");
  part.parameter_bindings = {
      {"half_length", "feature.1.box.half_x"},
      {"half_rail_height", "feature.1.box.half_y"},
      {"half_rail_depth", "feature.1.box.half_z"},
      {"top_rail_center_y", "feature.1.box.center_y"},
      {"half_length", "feature.2.box.half_x"},
      {"half_rail_height", "feature.2.box.half_y"},
      {"half_rail_depth", "feature.2.box.half_z"},
      {"bottom_rail_center_y", "feature.2.box.center_y"},
      {"half_post_width", "feature.3.box.half_x"},
      {"half_height", "feature.3.box.half_y"},
      {"half_post_depth", "feature.3.box.half_z"},
      {"post_start_x", "feature.3.box.center_x"},
      {"post_center_y", "feature.3.box.center_y"},
      {"post_count", "feature.4.pattern.count_x"},
      {"post_step", "feature.4.pattern.step_x"}};
  ProjectData project;
  project.part = std::move(part);
  project.next_feature_id = 5;
  const auto bytes = encode_project(project);
  if (!bytes) {
    std::cerr << "cannot encode parametric railing\n";
    return false;
  }
  std::ofstream file(root / "railing.sketchcad", std::ios::binary);
  file.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
  return static_cast<bool>(file);
}

bool write_parametric_script_object(
    const std::filesystem::path& root, const std::string& id,
    const std::string& script,
    const std::vector<std::pair<std::string, double>>& defaults) {
  using namespace sketchcad;
  PartDefinition definition{{{1, PartScriptBody{script, 0}}}};
  for (const auto& [name, value] : defaults) {
    definition.parameters.push_back({name, std::to_string(value)});
    PartParameterSpec spec;
    spec.name = name;
    spec.label = name;
    spec.type = PartParameterType::kLength;
    spec.role = PartParameterRole::kInput;
    spec.unit = "mm";
    spec.favorite = true;
    spec.group = "Script";
    spec.order = static_cast<int>(definition.parameter_specs.size());
    definition.parameter_specs.push_back(std::move(spec));
  }
  ProjectData project;
  project.part = std::move(definition);
  project.next_feature_id = 2;
  const auto bytes = encode_project(project);
  if (!bytes) {
    std::cerr << "cannot encode parametric script object " << id << '\n';
    return false;
  }
  std::ofstream file(root / (id + ".sketchcad"), std::ios::binary);
  file.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
  return static_cast<bool>(file);
}

bool write_parametric_window(const std::filesystem::path& root) {
  using namespace sketchcad;
  PartDefinition part;
  part.features.push_back({1, PartBoxPrimitive{0, {0, 0, 0}, {700, 600, 50}}});
  part.features.push_back(
      {2, PartBoxPrimitive{1, {0, 0, 0}, {650, 550, 51}, true}});
  part.features.push_back(
      {3, PartBoxPrimitive{0, {0, 0, 0}, {25, 550, 50}}});
  part.features.push_back({4, PartPattern{3, 1, 1, 650, 0}});
  part.features.push_back(
      {5, PartBoxPrimitive{0, {0, 0, 0}, {650, 25, 50}}});
  part.features.push_back({6, PartPattern{5, 1, 1, 0, 550}});
  const auto add = [&part](const char* name, const char* expression) {
    part.parameters.push_back({name, expression});
  };
  add("width", "1400");
  add("height", "1200");
  add("depth", "100");
  add("frame_width", "50");
  add("bar_width", "50");
  add("columns", "2");
  add("rows", "2");
  add("half_width", "width/2");
  add("half_height", "height/2");
  add("half_depth", "depth/2");
  add("inner_half_x", "half_width-frame_width");
  add("inner_half_y", "half_height-frame_width");
  add("cut_half_z", "half_depth+1");
  add("bar_half_x", "bar_width/2");
  add("bar_half_y", "max(0,rows-1)*bar_width/2+0.001");
  add("bars_vertical", "columns-1");
  add("bars_horizontal", "max(1,rows-1)");
  add("bar_step_x", "(2*inner_half_x)/columns");
  add("bar_step_y", "(2*inner_half_y)/rows");
  add("bar_start_x", "-(bars_vertical-1)*bar_step_x/2");
  add("bar_start_y", "-(bars_horizontal-1)*bar_step_y/2");
  const auto spec = [&part](const char* name, const char* label,
                            PartParameterType type, PartParameterRole role,
                            const char* unit, bool favorite,
                            std::optional<double> minimum = std::nullopt,
                            std::optional<double> maximum = std::nullopt) {
    PartParameterSpec value;
    value.name = name;
    value.label = label;
    value.type = type;
    value.role = role;
    value.unit = unit;
    value.favorite = favorite;
    value.group = "Окно";
    value.order = static_cast<int>(part.parameter_specs.size());
    value.minimum = minimum;
    value.maximum = maximum;
    part.parameter_specs.push_back(std::move(value));
  };
  const auto input_length = [&](const char* name, const char* label,
                                bool favorite, double minimum, double maximum) {
    spec(name, label, PartParameterType::kLength, PartParameterRole::kInput,
         "mm", favorite, minimum, maximum);
  };
  const auto input_count = [&](const char* name, const char* label,
                               double minimum) {
    spec(name, label, PartParameterType::kInteger, PartParameterRole::kInput,
         "count", true, minimum, 8);
  };
  const auto derived = [&](const char* name, PartParameterType type,
                           const char* unit) {
    spec(name, name, type, PartParameterRole::kDerived, unit, false);
  };
  input_length("width", "Ширина", true, 400, 4000);
  input_length("height", "Высота", true, 400, 4000);
  input_length("depth", "Глубина", false, 40, 300);
  input_length("frame_width", "Ширина рамы", true, 10, 200);
  input_length("bar_width", "Ширина переплёта", true, 10, 200);
  input_count("columns", "Колонки", 2);
  input_count("rows", "Ряды", 1);
  derived("half_width", PartParameterType::kLength, "mm");
  derived("half_height", PartParameterType::kLength, "mm");
  derived("half_depth", PartParameterType::kLength, "mm");
  derived("inner_half_x", PartParameterType::kLength, "mm");
  derived("inner_half_y", PartParameterType::kLength, "mm");
  derived("cut_half_z", PartParameterType::kLength, "mm");
  derived("bar_half_x", PartParameterType::kLength, "mm");
  derived("bar_half_y", PartParameterType::kLength, "mm");
  derived("bars_vertical", PartParameterType::kInteger, "count");
  derived("bars_horizontal", PartParameterType::kInteger, "count");
  derived("bar_step_x", PartParameterType::kLength, "mm");
  derived("bar_step_y", PartParameterType::kLength, "mm");
  derived("bar_start_x", PartParameterType::kLength, "mm");
  derived("bar_start_y", PartParameterType::kLength, "mm");
  const auto bind = [&part](const char* parameter, const char* target) {
    part.parameter_bindings.push_back({parameter, target});
  };
  bind("half_width", "feature.1.box.half_x");
  bind("half_height", "feature.1.box.half_y");
  bind("half_depth", "feature.1.box.half_z");
  bind("inner_half_x", "feature.2.box.half_x");
  bind("inner_half_y", "feature.2.box.half_y");
  bind("cut_half_z", "feature.2.box.half_z");
  bind("bar_half_x", "feature.3.box.half_x");
  bind("inner_half_y", "feature.3.box.half_y");
  bind("half_depth", "feature.3.box.half_z");
  bind("bar_start_x", "feature.3.box.center_x");
  bind("bars_vertical", "feature.4.pattern.count_x");
  bind("bar_step_x", "feature.4.pattern.step_x");
  bind("inner_half_x", "feature.5.box.half_x");
  bind("bar_half_y", "feature.5.box.half_y");
  bind("half_depth", "feature.5.box.half_z");
  bind("bar_start_y", "feature.5.box.center_y");
  bind("bars_horizontal", "feature.6.pattern.count_y");
  bind("bar_step_y", "feature.6.pattern.step_y");
  ProjectData project;
  project.part = std::move(part);
  project.next_feature_id = 7;
  const auto bytes = encode_project(project);
  if (!bytes) {
    std::cerr << "cannot encode parametric window\n";
    return false;
  }
  std::ofstream file(root / "window.sketchcad", std::ios::binary);
  file.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
  return static_cast<bool>(file);
}

bool write_part_object(const std::filesystem::path& root, const std::string& id,
                       sketchcad::Sketch sketch, double extrusion,
                       double top_scale = 1.0) {
  sketchcad::PartDefinition definition{{
      {1, sketchcad::PartSketch{sketch,
                                sketchcad::SketchSupport::plane(
                                    sketchcad::SketchPlane::kXy)}},
      {2, sketchcad::PartExtrusion{1, extrusion, false, false, top_scale}}}};
  sketchcad::ProjectData project;
  project.sketch = sketch;
  project.part = definition;
  const auto bytes = sketchcad::encode_project(project);
  if (!bytes) {
    std::cerr << "cannot encode part " << id << '\n';
    return false;
  }
  std::ofstream file(root / (id + ".sketchcad"), std::ios::binary);
  file.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
  return static_cast<bool>(file);
}

bool write_script_object(const std::filesystem::path& root,
                         const std::string& id, const std::string& script) {
  sketchcad::PartDefinition definition{
      {{1, sketchcad::PartScriptBody{script, 0}}}};
  sketchcad::ProjectData project;
  project.part = definition;
  const auto bytes = sketchcad::encode_project(project);
  if (!bytes) {
    std::cerr << "cannot encode script part " << id << '\n';
    return false;
  }
  std::ofstream file(root / (id + ".sketchcad"), std::ios::binary);
  file.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
  return static_cast<bool>(file);
}

bool write_object(const std::filesystem::path& root, const std::string& id,
                  sketchcad::Sketch sketch, double extrusion) {
  sketchcad::ProjectData project;
  project.sketch = std::move(sketch);
  project.extrusion_height = extrusion;
  const auto bytes = sketchcad::encode_project(project);
  if (!bytes) {
    std::cerr << "cannot encode " << id << '\n';
    return false;
  }
  std::ofstream file(root / (id + ".sketchcad"), std::ios::binary);
  file.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
  if (!file) {
    std::cerr << "cannot write " << id << '\n';
    return false;
  }
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  const std::filesystem::path root =
      argc > 1 ? argv[1] : "examples/house-objects";
  std::filesystem::create_directories(root);
  struct Object {
    std::string id;
    sketchcad::Sketch sketch;
    double extrusion;
  };
  std::vector<Object> objects;
  objects.push_back({"window", window_with_muntins(), 100.0});
  objects.push_back({"window_trim", frame(1600.0, 1300.0, 50.0), 30.0});
  objects.push_back({"window_sill", rectangle(1600.0, 100.0), 150.0});
  objects.push_back({"door_trim", door_trim_ring(), 30.0});
  objects.push_back({"door", door_with_muntins(), 80.0});
  objects.push_back({"glazing", rectangle(1400.0, 1200.0), 4.0});
  objects.push_back({"window_curtain", sketchcad::Sketch{}, 0.0});
  objects.push_back({"column", rectangle(250.0, 250.0), 3000.0});
  objects.push_back({"column_base", sketchcad::Sketch{}, 0.0});
  objects.push_back({"script_object", sketchcad::Sketch{}, 0.0});
  objects.push_back({"script_wall_object", sketchcad::Sketch{}, 0.0});
  objects.push_back({"roof", triangle(13000.0, 3200.0), 8000.0});
  objects.push_back({"roof_gable", sketchcad::Sketch{}, 0.0});
  objects.push_back({"carport_roof", sketchcad::Sketch{}, 0.0});
  objects.push_back({"roof_gable_carport", sketchcad::Sketch{}, 0.0});
  objects.push_back({"roof_gable_x", sketchcad::Sketch{}, 0.0});
  objects.push_back({"roof_gable_y", sketchcad::Sketch{}, 0.0});
  objects.push_back({"roof_trim_gable_y", sketchcad::Sketch{}, 0.0});
  objects.push_back({"roof_trim_gable_carport", sketchcad::Sketch{}, 0.0});
  objects.push_back({"roof_lean_to", sketchcad::Sketch{}, 0.0});
  objects.push_back({"roof_trim_lean_to", sketchcad::Sketch{}, 0.0});
  objects.push_back({"entry_door", sketchcad::Sketch{}, 0.0});
  objects.push_back({"gable_infill", sketchcad::Sketch{}, 0.0});
  objects.push_back({"gable_panel", sketchcad::Sketch{}, 0.0});
  objects.push_back({"gable_band", sketchcad::Sketch{}, 0.0});
  objects.push_back({"porch", rectangle(4500.0, 2500.0), 300.0});
  objects.push_back({"porch_deck", rectangle(3800.0, 2400.0), 500.0});
  objects.push_back({"porch_step", rectangle(3800.0, 300.0), 170.0});
  objects.push_back({"porch_column", sketchcad::Sketch{}, 0.0});
  objects.push_back({"porch_railing", sketchcad::Sketch{}, 0.0});
  objects.push_back({"paving", rectangle(11400.0, 12900.0), 80.0});
  objects.push_back({"step", rectangle(4500.0, 300.0), 150.0});
  objects.push_back({"railing", rectangle(4500.0, 1000.0), 50.0});
  objects.push_back({"plinth", rectangle(12000.0, 8000.0), 500.0});
  objects.push_back({"gutter", rectangle(5000.0, 140.0), 100.0});
  objects.push_back({"gutter_y", rectangle(5000.0, 140.0), 100.0});
  objects.push_back({"downspout", circle(45.0), 3000.0});
  objects.push_back({"gutter_funnel", rectangle(300.0, 300.0), 200.0});
  objects.push_back({"downspout_elbow", sketchcad::Sketch{}, 300.0});
  objects.push_back({"chimney", rectangle(500.0, 500.0), 800.0});
  objects.push_back({"chimney_cap", rectangle(700.0, 700.0), 200.0});
  for (const std::string& finish :
       {"facade_panels", "facade_plaster", "facade_brick", "facade_stone",
        "facade_wood"}) {
    objects.push_back({finish, rectangle(1200.0, 1200.0), 20.0});
  }
  struct ScriptBox {
    const char* id;
    double width;
    double depth;
    double height;
    bool wall_axes;
  };
  const std::vector<ScriptBox> script_boxes = {
      {"column", 250.0, 250.0, 3000.0, false},
      {"column_base", 320.0, 320.0, 450.0, false},
      {"gable_band", 5640.0, 120.0, 80.0, false},
      {"chimney", 500.0, 500.0, 800.0, false},
      {"plinth", 12000.0, 8000.0, 500.0, false},
      {"porch", 4500.0, 2500.0, 300.0, false},
      {"porch_deck", 3800.0, 2400.0, 500.0, false},
      {"porch_step", 3800.0, 300.0, 170.0, false},
      {"paving", 11400.0, 12900.0, 80.0, false},
      {"step", 4500.0, 300.0, 150.0, false},
      {"gutter", 5000.0, 140.0, 100.0, false},
      {"gutter_y", 5000.0, 140.0, 100.0, false},
      {"window_sill", 1600.0, 150.0, 100.0, true},
      {"facade_panels", 1200.0, 1200.0, 20.0, false},
      {"facade_plaster", 1200.0, 1200.0, 20.0, false},
      {"facade_brick", 1200.0, 1200.0, 20.0, false},
      {"facade_stone", 1200.0, 1200.0, 20.0, false},
      {"facade_wood", 1200.0, 1200.0, 20.0, false}};
  for (const Object& object : objects) {
    const auto box = std::find_if(
        script_boxes.begin(), script_boxes.end(),
        [&object](const ScriptBox& item) { return object.id == item.id; });
    if (box != script_boxes.end()) {
      const std::string script = box->wall_axes
          ? "cube([width,height,depth]);"
          : "cube([width,depth,height]);";
      const std::vector<std::pair<std::string, double>> defaults =
          box->wall_axes
              ? std::vector<std::pair<std::string, double>>{
                    {"width", box->width}, {"height", box->height},
                    {"depth", box->depth}}
              : std::vector<std::pair<std::string, double>>{
                    {"width", box->width}, {"depth", box->depth},
                    {"height", box->height}};
      if (!write_parametric_script_object(root, object.id, script, defaults))
        return 1;
    } else if (object.id == "script_object") {
      if (!write_parametric_script_object(
              root, object.id, "cube([width,depth,height]);",
              {{"width", 1000.0}, {"depth", 1000.0}, {"height", 1000.0}}))
        return 1;
    } else if (object.id == "script_wall_object") {
      if (!write_parametric_script_object(
              root, object.id, "cube([width,height,depth]);",
              {{"width", 1000.0}, {"depth", 100.0}, {"height", 1000.0}}))
        return 1;
    } else if (object.id == "window") {
      if (!write_parametric_window(root)) return 1;
    } else if (object.id == "glazing") {
      if (!write_parametric_glazing(root)) return 1;
    } else if (object.id == "window_curtain") {
      const std::string script = R"(
// White curtain panel with vertical folds, placed behind the window sashes.
union() {
  translate([-width/2,-height/2,-depth/2])
    cube([width,height,depth*0.7]);
  translate([-width*0.36,-height/2,0]) cube([width*0.05,height,depth/2]);
  translate([-width*0.18,-height/2,0]) cube([width*0.05,height,depth/2]);
  translate([-width*0.02,-height/2,0]) cube([width*0.05,height,depth/2]);
  translate([width*0.14,-height/2,0]) cube([width*0.05,height,depth/2]);
  translate([width*0.30,-height/2,0]) cube([width*0.05,height,depth/2]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 1400.0}, {"height", 1200.0}, {"depth", 30.0}}))
        return 1;
    } else if (object.id == "railing") {
      if (!write_parametric_railing(root)) return 1;
    } else if (object.id == "window_trim") {
      const std::string script =
          "difference() { cube([width,height,thickness]);"
          " translate([border,border,-1])"
          " cube([width-2*border,height-2*border,thickness+2]); }";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 1600.0}, {"height", 1300.0},
               {"thickness", 30.0}, {"border", 50.0}}))
        return 1;
    } else if (object.id == "door_trim") {
      const std::string script =
          "difference() { cube([width,height,thickness]);"
          " translate([border_x,border_y,-1])"
          " cube([width-2*border_x,height-2*border_y,thickness+2]); }";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 2800.0}, {"height", 2300.0},
               {"thickness", 30.0}, {"border_x", 100.0},
               {"border_y", 50.0}}))
        return 1;
    } else if (object.id == "door") {
      std::string script = "difference() { cube([width,height,thickness]);";
      const char* xs[] = {"50", "650", "1250", "1850"};
      const char* ys[] = {"50", "1100"};
      for (const char* x : xs) {
        for (const char* y : ys) {
          script += " translate([width*" + std::string(x) +
                    "/2400,height*" + std::string(y) + "/2100,-1])"
                    " cube([width*500/2400,height*950/2100,thickness+2]);";
        }
      }
      script += " }";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 2400.0}, {"height", 2100.0},
               {"thickness", 80.0}}))
        return 1;
    } else if (object.id == "downspout") {
      const std::string script = "cylinder(h=height,d=diameter);";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"diameter", 90.0}, {"height", 3000.0}}))
        return 1;
    } else if (object.id == "gutter_funnel") {
      const std::string script =
          "linear_extrude(height=height, scale=0.5)"
          " square([width,depth]);";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 300.0}, {"depth", 300.0}, {"height", 200.0}}))
        return 1;
    } else if (object.id == "downspout_elbow") {
      const std::string script =
          "rotate([90,0,0]) rotate_extrude(angle=90) difference() {"
          " translate([bend_radius,0]) square([width,width]);"
          " translate([bend_radius+thickness,thickness])"
          " square([width-2*thickness,width-2*thickness]); }";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"bend_radius", 100.0}, {"width", 120.0},
               {"thickness", 10.0}}))
        return 1;
    } else if (object.id == "roof_gable") {
      const std::string script =
          "rotate([-90,0,0]) linear_extrude(height=depth)"
          " polygon([[0,0],[width,0],[width/2,-height]]);";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 9000.0}, {"depth", 10000.0}, {"height", 2200.0}}))
        return 1;
    } else if (object.id == "roof_gable_x") {
      const std::string script = R"(
difference() {
  translate([width+overhang,0,0]) rotate([0,0,90]) rotate([-90,0,0])
    linear_extrude(height=width+2*overhang)
      polygon([[-overhang,0],[depth+overhang,0],[depth/2,-height]]);
  translate([width+overhang,0,0]) rotate([0,0,90]) rotate([-90,0,0])
    linear_extrude(height=width+2*overhang)
      polygon([[-overhang,thickness],[depth+overhang,thickness],
               [depth/2,-height+thickness]]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 9000.0}, {"depth", 10000.0}, {"height", 2600.0},
               {"overhang", 500.0}, {"thickness", 180.0}}))
        return 1;
    } else if (object.id == "roof_gable_y") {
      // Ridge along Y: the outer shell slopes from the eave at z=0 to the
      // ridge at z=height; subtracting the shifted profile leaves a shell.
      const std::string script = R"(
difference() {
  translate([0,-overhang,0]) rotate([-90,0,0])
    linear_extrude(height=depth+2*overhang)
      polygon([[-overhang,0],[width+overhang,0],[width/2,-height]]);
  translate([0,-overhang,0]) rotate([-90,0,0])
    linear_extrude(height=depth+2*overhang)
      polygon([[-overhang,thickness],[width+overhang,thickness],
               [width/2,-height+thickness]]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 9000.0}, {"depth", 10000.0}, {"height", 2800.0},
               {"overhang", 450.0}, {"thickness", 180.0}}))
        return 1;
    } else if (object.id == "roof_trim_gable_y") {
      // Rake boards at both gable ends and eave boards along both eaves.
      // The top follows the outer roof profile; the band is lowered by
      // thickness + drop, and protrudes by `protrusion`.
      const std::string script = R"(
h = thickness + drop;
union() {
  translate([0,-overhang-protrusion,0]) rotate([-90,0,0])
    linear_extrude(height=board)
      polygon([[-overhang,0],[width/2,-height],[width+overhang,0],
               [width+overhang,h],[width/2,-height+h],[-overhang,h]]);
  translate([0,depth+overhang+protrusion-board,0]) rotate([-90,0,0])
    linear_extrude(height=board)
      polygon([[-overhang,0],[width/2,-height],[width+overhang,0],
               [width+overhang,h],[width/2,-height+h],[-overhang,h]]);
  translate([-overhang-protrusion,-overhang-protrusion,-h])
    cube([board,depth+2*overhang+2*protrusion,h]);
  translate([width+overhang+protrusion-board,-overhang-protrusion,-h])
    cube([board,depth+2*overhang+2*protrusion,h]);
  // White soffit layer under the whole roof: it closes the open overhang
  // between the gable wall and the fascia and gives the eaves a soffit.
  translate([0,-overhang-protrusion,0]) rotate([-90,0,0])
    linear_extrude(height=depth+2*overhang+2*protrusion)
      polygon([[-overhang,thickness+5],
               [width/2,-height+thickness+5],
               [width+overhang,thickness+5],
               [width+overhang,thickness+5+soffit],
               [width/2,-height+thickness+5+soffit],
               [-overhang,thickness+5+soffit]]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 7000.0}, {"depth", 9000.0}, {"height", 4000.0},
               {"overhang", 500.0}, {"thickness", 180.0},
               {"drop", 100.0}, {"board", 60.0}, {"protrusion", 20.0},
               {"soffit", 30.0}}))
        return 1;
    } else if (object.id == "chimney_cap") {
      // A mushroom cap: a full-size top slab on four legs, so there is a
      // visible gap and overhang instead of a flat plate.
      const std::string script = R"(
top = height*0.35;
leg = width*0.10;
inset_x = (width-leg)*0.30;
inset_y = (depth-leg)*0.30;
union() {
  translate([0,0,height-top]) cube([width,depth,top]);
  translate([inset_x,inset_y,0]) cube([leg,leg,height-top]);
  translate([width-inset_x-leg,inset_y,0]) cube([leg,leg,height-top]);
  translate([inset_x,depth-inset_y-leg,0]) cube([leg,leg,height-top]);
  translate([width-inset_x-leg,depth-inset_y-leg,0])
    cube([leg,leg,height-top]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 700.0}, {"depth", 700.0}, {"height", 200.0}}))
        return 1;
    } else if (object.id == "roof_trim_gable_carport") {
      // The trim follows the asymmetric combined roof: left eave is the
      // carport eave, the ridge is offset by center. The band extends down
      // by thickness + drop and covers the whole left slope up to the ridge.
      const std::string script = R"(
half = wall_thickness/2;
roof_drop = height*carport_width/(width/2+center+half);
ridge = width/2+center;
h = thickness + drop;
union() {
  translate([0,-overhang-protrusion,0]) rotate([-90,0,0])
    linear_extrude(height=board)
      polygon([[-carport_width-half,0],[ridge,-(roof_drop+height)],
               [width+half+overhang,-roof_drop],
               [width+half+overhang,-roof_drop+h],
               [ridge,-(roof_drop+height)+h],[-carport_width-half,h]]);
  translate([0,depth+overhang+protrusion-board,0]) rotate([-90,0,0])
    linear_extrude(height=board)
      polygon([[-carport_width-half,0],[ridge,-(roof_drop+height)],
               [width+half+overhang,-roof_drop],
               [width+half+overhang,-roof_drop+h],
               [ridge,-(roof_drop+height)+h],[-carport_width-half,h]]);
  translate([-carport_width-half-protrusion,-overhang-protrusion,-h])
    cube([board,depth+2*overhang+2*protrusion,h]);
  translate([width+half+overhang+protrusion-board,-overhang-protrusion,
             roof_drop-h])
    cube([board,depth+2*overhang+2*protrusion,h]);
  // Solid white corner blocks close the rake/eave mitres.
  translate([-carport_width-half-protrusion,-overhang-protrusion,-h])
    cube([board,board,h]);
  translate([width+half+overhang+protrusion-board,-overhang-protrusion,
             roof_drop-h])
    cube([board,board,h]);
  translate([-carport_width-half-protrusion,
             depth+overhang+protrusion-board,-h])
    cube([board,board,h]);
  translate([width+half+overhang+protrusion-board,
             depth+overhang+protrusion-board,roof_drop-h])
    cube([board,board,h]);
  // White soffit layer under the whole asymmetric roof.
  translate([0,-overhang-protrusion,0]) rotate([-90,0,0])
    linear_extrude(height=depth+2*overhang+2*protrusion)
      polygon([[-carport_width-half,thickness+5],
               [ridge,-(roof_drop+height)+thickness+5],
               [width+half+overhang,-roof_drop+thickness+5],
               [width+half+overhang,-roof_drop+thickness+5+soffit],
               [ridge,-(roof_drop+height)+thickness+5+soffit],
               [-carport_width-half,thickness+5+soffit]]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 5640.0}, {"depth", 10000.0}, {"height", 1500.0},
               {"overhang", 500.0}, {"center", 0.0}, {"thickness", 140.0},
               {"carport_width", 2300.0}, {"wall_thickness", 250.0},
               {"drop", 60.0},
               {"board", 60.0}, {"protrusion", 20.0}, {"soffit", 30.0}}))
        return 1;
    } else if (object.id == "roof_lean_to") {
      // Single-slope shell: low eave at x=0, high side at x=width (house).
      const std::string script = R"(
translate([0,-overhang,0]) rotate([-90,0,0])
  linear_extrude(height=depth+2*overhang)
    polygon([[0,0],[width,-rise],[width,-rise+thickness],[0,thickness]]);
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 3350.0}, {"depth", 7000.0}, {"rise", 700.0},
               {"overhang", 350.0}, {"thickness", 140.0}}))
        return 1;
    } else if (object.id == "roof_trim_lean_to") {
      const std::string script = R"(
h = thickness + drop;
union() {
  translate([-protrusion,-overhang-protrusion,-h])
    cube([board,depth+2*overhang+2*protrusion,h]);
  translate([0,-overhang-protrusion,0]) rotate([-90,0,0])
    linear_extrude(height=board)
      polygon([[0,0],[width,-rise],[width,-rise+h],[0,h]]);
  translate([0,depth+overhang+protrusion-board,0]) rotate([-90,0,0])
    linear_extrude(height=board)
      polygon([[0,0],[width,-rise],[width,-rise+h],[0,h]]);
  // White soffit layer under the lean-to roof.
  translate([0,-overhang-protrusion,0]) rotate([-90,0,0])
    linear_extrude(height=depth+2*overhang+2*protrusion)
      polygon([[0,thickness+5],
               [width,-rise+thickness+5],
               [width,-rise+thickness+5+soffit],
               [0,thickness+5+soffit]]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 3350.0}, {"depth", 7000.0}, {"rise", 700.0},
               {"overhang", 350.0}, {"thickness", 140.0},
               {"drop", 80.0}, {"board", 50.0}, {"protrusion", 15.0},
               {"soffit", 30.0}}))
        return 1;
    } else if (object.id == "entry_door") {
      const std::string script = R"(
difference() {
  cube([width,height,thickness]);
  translate([width*0.12,height*0.06,thickness-20])
    cube([width*0.34,height*0.42,24]);
  translate([width*0.54,height*0.06,thickness-20])
    cube([width*0.34,height*0.42,24]);
  translate([width*0.12,height*0.52,thickness-20])
    cube([width*0.34,height*0.42,24]);
  translate([width*0.54,height*0.52,thickness-20])
    cube([width*0.34,height*0.42,24]);
  translate([width*0.12,height*0.06,-4])
    cube([width*0.34,height*0.42,24]);
  translate([width*0.54,height*0.06,-4])
    cube([width*0.34,height*0.42,24]);
  translate([width*0.12,height*0.52,-4])
    cube([width*0.34,height*0.42,24]);
  translate([width*0.54,height*0.52,-4])
    cube([width*0.34,height*0.42,24]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 1000.0}, {"height", 2100.0},
               {"thickness", 80.0}}))
        return 1;
    } else if (object.id == "porch_column") {
      const std::string script = R"(
union() {
  cube([width,depth,height]);
  translate([-width*0.1,-depth*0.1,0])
    cube([width*1.2,depth*1.2,120]);
  translate([-width*0.08,-depth*0.08,height-140])
    cube([width*1.16,depth*1.16,140]);
  translate([-width*0.06,-depth*0.06,height*0.5])
    cube([width*1.12,depth*1.12,70]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 220.0}, {"depth", 220.0}, {"height", 2500.0}}))
        return 1;
    } else if (object.id == "porch_railing") {
      const std::string script = R"(
union() {
  translate([-thickness/2,0,height-rail_height])
    cube([thickness,length,rail_height]);
  translate([-thickness/2,0,height*0.45])
    cube([thickness,length,rail_height*0.6]);
  translate([-thickness/2,0,0])
    cube([thickness,post_width,height]);
  translate([-thickness/2,(length-post_width)/2,0])
    cube([thickness,post_width,height]);
  translate([-thickness/2,length-post_width,0])
    cube([thickness,post_width,height]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"length", 2200.0}, {"height", 1000.0},
               {"thickness", 100.0}, {"post_width", 100.0},
               {"rail_height", 120.0}}))
        return 1;
    } else if (object.id == "roof_gable_carport") {
      // Ridge along Y. The left slope is one continuous plane that starts at
      // the carport eave, passes through the house left eave and reaches the
      // ridge; the ridge is offset right by `center`. The carport is not a
      // separate roof object or a separate lean-to.
      const std::string script = R"(
half = wall_thickness/2;
drop = height*carport_width/(width/2+center+half);
union() {
  translate([0,-overhang,0]) rotate([-90,0,0])
    linear_extrude(height=depth+2*overhang)
      polygon([[-carport_width-half,0],[width/2+center,-(drop+height)],
               [width/2+center,-(drop+height)+thickness],[-carport_width-half,thickness]]);
  translate([0,-overhang,0]) rotate([-90,0,0])
    linear_extrude(height=depth+2*overhang)
      polygon([[width/2+center,-(drop+height)],[width+half+overhang,-drop],
               [width+half+overhang,-drop+thickness],
               [width/2+center,-(drop+height)+thickness]]);
}
)";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 5640.0}, {"depth", 10000.0}, {"height", 840.0},
               {"overhang", 350.0}, {"center", 300.0},
               {"thickness", 180.0}, {"carport_width", 3000.0},
               {"wall_thickness", 250.0}}))
        return 1;
    } else if (object.id == "carport_roof") {
      const std::string script =
          "rotate([-90,0,0]) linear_extrude(height=depth)"
          " polygon([[0,0],[width,0],[width,-rise]]);";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 4500.0}, {"depth", 6000.0}, {"rise", 600.0}}))
        return 1;
    } else if (object.id == "gable_infill") {
      const std::string script =
          "linear_extrude(height=thickness)"
          " polygon([[0,0],[width,0],[width/2,height]]);";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 9000.0}, {"height", 2200.0}, {"thickness", 100.0}}))
        return 1;
    } else if (object.id == "gable_panel") {
      const std::string script =
          "rotate([-90,0,0]) linear_extrude(height=thickness)"
          " polygon([[0,0],[width,0],[width/2+center,-height]]);";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 9000.0}, {"height", 2200.0}, {"thickness", 100.0},
               {"center", 0.0}}))
        return 1;
    } else if (object.id == "roof") {
      const std::string script =
          "difference() {"
          " cube([width,depth,height]);"
          " rotate([0,0,90]) rotate([90,0,0]) linear_extrude(height=width)"
          " polygon([[0,0],[0,height],[depth/2,height]]);"
          " rotate([0,0,90]) rotate([90,0,0]) linear_extrude(height=width)"
          " polygon([[depth/2,height],[depth,0],[depth,height]]);"
          " rotate([-90,0,0]) linear_extrude(height=depth)"
          " polygon([[0,0],[0,-height],[depth/2,-height]]);"
          " rotate([-90,0,0]) linear_extrude(height=depth)"
          " polygon([[width-depth/2,-height],[width,0],[width,-height]]);"
          " }";
      if (!write_parametric_script_object(
              root, object.id, script,
              {{"width", 13650.0}, {"depth", 9650.0},
               {"height", 2800.0}}))
        return 1;
    } else if (!write_object(root, object.id, object.sketch,
                             object.extrusion)) {
      return 1;
    }
  }
  std::cout << "wrote " << objects.size() << " objects to " << root << '\n';
  return 0;
}
