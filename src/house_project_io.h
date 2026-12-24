#pragma once

#include <yyjson.h>

#include "sketchcad/project_io.h"

namespace sketchcad {

// House project format v38..v50: floor plans, the active level, stage-4
// concept settings (v39), facade parameters (v40), shape/active-wall state
// (v41), chimney (v42), terrace (v43), finish colours (v44), wall finish (v45),
// photo assumptions (v46), roof type (v47), plinth (v48), gutters (v49) and
// terrace railing/steps (v50), accent wall (v51), trim colour (v52) and
// terrace under roof (v53), view preset (v54), typed plan objects (v55) and
// floor-object placement fields (v56), script objects (v58), materials (v59),
// photo brief (v60), explicit scene objects (v61), component tree and project
// scope (v62), component anchors (v63), and root anchors (v64).
// Each plan is embedded as a serialized sketch project.
ProjectDecodeResult decode_house_project(yyjson_val* root);
std::optional<std::string> encode_house_project(const ProjectData& project);

}  // namespace sketchcad
