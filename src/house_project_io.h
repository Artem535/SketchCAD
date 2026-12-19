#pragma once

#include <yyjson.h>

#include "sketchcad/project_io.h"

namespace sketchcad {

// House project format v38/v39: a list of floor plans, the active level and
// optional stage-4 concept settings (v39). Each plan is embedded as a
// serialized sketch project.
ProjectDecodeResult decode_house_project(yyjson_val* root);
std::optional<std::string> encode_house_project(const ProjectData& project);

}  // namespace sketchcad
