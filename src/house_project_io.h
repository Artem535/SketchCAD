#pragma once

#include <yyjson.h>

#include "sketchcad/project_io.h"

namespace sketchcad {

// Project format v38: a house project with a list of floor plans and the
// active level. Each plan is embedded as a serialized sketch project.
ProjectDecodeResult decode_house_project(yyjson_val* root);
std::optional<std::string> encode_house_project(const ProjectData& project);

}  // namespace sketchcad
