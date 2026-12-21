#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "sketchcad/house_declarative.h"
#include "sketchcad/project_io.h"

int main(int argc, char** argv) {
  if (argc != 3) {
    std::cerr << "usage: house_decl_compile input.house output.sketchcad\n";
    return 2;
  }
  std::ifstream input(argv[1], std::ios::binary);
  if (!input) {
    std::cerr << "cannot read " << argv[1] << '\n';
    return 1;
  }
  const std::string text((std::istreambuf_iterator<char>(input)),
                         std::istreambuf_iterator<char>());
  const auto compiled = sketchcad::compile_house_declaration(text);
  if (!compiled.ok) {
    std::cerr << compiled.error << '\n';
    return 1;
  }
  sketchcad::ProjectData project;
  project.sketch = compiled.house.levels.front().plan;
  project.house = compiled.house;
  const auto bytes = sketchcad::encode_project(project);
  if (!bytes) {
    std::cerr << "cannot encode house project\n";
    return 1;
  }
  std::ofstream output(argv[2], std::ios::binary);
  output.write(bytes->data(), static_cast<std::streamsize>(bytes->size()));
  return output ? 0 : 1;
}
