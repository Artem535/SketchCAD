#pragma once
#include <yyjson.h>
#include "sketchcad/project_io.h"
namespace sketchcad {
ProjectDecodeResult decode_part_project(yyjson_val* root);
std::optional<std::string> encode_part_project(const ProjectData& project);
}  // namespace sketchcad
