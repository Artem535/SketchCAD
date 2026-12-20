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
  objects.push_back({"column", rectangle(250.0, 250.0), 3000.0});
  objects.push_back({"roof", triangle(13000.0, 3200.0), 8000.0});
  objects.push_back({"roof_gable", sketchcad::Sketch{}, 0.0});
  objects.push_back({"carport_roof", sketchcad::Sketch{}, 0.0});
  objects.push_back({"porch", rectangle(4500.0, 2500.0), 300.0});
  objects.push_back({"step", rectangle(4500.0, 300.0), 150.0});
  objects.push_back({"railing", rectangle(4500.0, 1000.0), 50.0});
  objects.push_back({"plinth", rectangle(12000.0, 8000.0), 500.0});
  objects.push_back({"gutter", rectangle(5000.0, 140.0), 100.0});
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
  for (const Object& object : objects) {
    if (object.id == "gutter_funnel") {
      if (!write_part_object(root, object.id, object.sketch, object.extrusion,
                             0.5)) {
        return 1;
      }
    } else if (object.id == "downspout_elbow") {
      const std::string script =
          "rotate([90,0,0]) rotate_extrude(angle=90) difference() {"
          " translate([100,0]) square([120,120]);"
          " translate([110,10]) square([100,100]); }";
      if (!write_script_object(root, object.id, script)) return 1;
    } else if (object.id == "roof_gable") {
      const std::string script =
          "rotate([-90,0,0]) linear_extrude(height=10000)"
          " polygon([[0,0],[9000,0],[4500,-2200]]);";
      if (!write_script_object(root, object.id, script)) return 1;
    } else if (object.id == "carport_roof") {
      const std::string script =
          "rotate([-90,0,0]) linear_extrude(height=6000)"
          " polygon([[0,0],[4500,0],[4500,-600]]);";
      if (!write_script_object(root, object.id, script)) return 1;
    } else if (object.id == "roof") {
      const std::string script =
          "difference() {"
          " cube([13650,9650,2800]);"
          " rotate([0,0,90]) rotate([90,0,0]) linear_extrude(height=13650)"
          " polygon([[0,0],[0,2800],[4825,2800]]);"
          " rotate([0,0,90]) rotate([90,0,0]) linear_extrude(height=13650)"
          " polygon([[4825,2800],[9650,0],[9650,2800]]);"
          " rotate([-90,0,0]) linear_extrude(height=9650)"
          " polygon([[0,0],[0,-2800],[4825,-2800]]);"
          " rotate([-90,0,0]) linear_extrude(height=9650)"
          " polygon([[8825,-2800],[13650,0],[13650,-2800]]);"
          " }";
      if (!write_script_object(root, object.id, script)) return 1;
    } else if (!write_object(root, object.id, object.sketch,
                             object.extrusion)) {
      return 1;
    }
  }
  std::cout << "wrote " << objects.size() << " objects to " << root << '\n';
  return 0;
}
