#include "house/house_ai_reference.h"

#include <array>

namespace sketchcad::house_ai {
namespace {

constexpr const char* kOverview = R"(HOUSE-DECL REFERENCE — overview
house-decl is line-oriented. Sizes are millimetres. A declaration replaces the whole house.
Commands: house "name"; units mm; footprint 6000 8000; walls height 3000 thickness 250 finish plaster;
window/door side ... or wall N ...; stoop front ... or wall N ...; roof_segment ...; material slot id; colors ...; photo ...; scene ...; plinth H; quoins [size S]; view photo_left.
Use footprint polygon for U/L/composite plans. Use one roof_segment per roof volume. Use material lines for visible surfaces.
The reference tool does not change the house; call it whenever syntax is uncertain.
)";

constexpr const char* kExamples = R"(HOUSE-DECL REFERENCE — examples

Rectangle with auto gable roof:
house "r"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
window front 1000 1200 1200 900
door front 5000 1000 2100 0
roof gable ridge x rise 1800 overhang 500 thickness 180
material wall plaster_beige
material roof roof_gray
material glass glass_clear

U plan with hip roof segment and stoop:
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
material trim white_paint

L plan with two gable roof segments:
house "l"
units mm
footprint polygon 0 0 10000 0 10000 6000 4000 6000 4000 8000 0 8000
walls height 3000 thickness 250 finish plaster
roof_segment gable ridge y x 6000 y 3000 width 8000 depth 6000 rise 1500 overhang 400
roof_segment hip x 2000 y 6000 width 4000 depth 4000 rise 1200 overhang 350
window wall 2 500 1200 1200 900
material wall plaster_beige
material roof roof_gray
)";

constexpr const char* kRoofs = R"(HOUSE-DECL REFERENCE — roofs
On a rectangle: roof gable ridge x|y rise R overhang OH center C thickness T.
On a polygon: roof_segment hip|gable|lean-to x X y Y width W depth D rise R overhang O [thickness T].
roof_segment gable also accepts ridge x|y. width/depth are the plan footprint of that roof volume in mm; x/y are its centre. overhang extends the eaves. Use one segment per wing/volume. Do not use roof/roof_trim/gable/carport on a polygon. The old auto roof on a non-rectangular plan is not used.
)";

constexpr const char* kOpenings = R"(HOUSE-DECL REFERENCE — openings and stoops
On a rectangle: window front 1000 1200 1200 900 (side, offset, width, height, sill). Side is front/right/back/left.
On a polygon: window wall N 500 1200 1200 900; door wall N 500 1000 2100 0. N is the 0-based wall index in the declared outline order. Side forms are not accepted on a polygon.
Optional window properties: frame 50, columns 2, rows 2, layers 2, curtain.
Stoop on a rectangle: stoop front offset 500 width 2000 depth 1200 top 300 thickness 150 steps 3.
Stoop on a polygon: stoop wall N offset 500 width 2000 depth 1200 top 300 thickness 150 steps 3. It is an uncovered deck with steps, not a covered porch.
)";

constexpr const char* kMaterials = R"(HOUSE-DECL REFERENCE — materials
Add material <slot> <material_id> for every visible surface. colors are only fallback.
Valid slots: wall, roof, panel, plinth, slab, trim, window_frame, glass, wood_frame, accent.
Valid material ids: plaster_beige, brick_red, roof_gray, wood_honey, stone_beige, paving_gray, white_paint, glass_clear.
There is no door slot: the entry door uses wood_frame. Example:
material wall plaster_beige
material roof roof_gray
material panel wood_honey
material plinth stone_beige
material trim white_paint
material window_frame white_paint
material glass glass_clear
material wood_frame wood_honey
)";

constexpr const char* kLimitations = R"(HOUSE-DECL REFERENCE — limited features
Quoins/pilasters are supported with `quoins` (optional `quoins size 400`). Plinth and chimney are supported on polygon. Not supported: a covered porch on a polygon and arbitrary per-door color. State unsupported details as assumptions instead of inventing commands. A covered front porch is supported on a rectangular plan (JSON field `porch`); a left-side carport is supported on a rectangle via `carport` and includes columns (and stone bases when attached), but requires a roof. Neither is supported on a polygon. A hip roof is supported only through roof_segment hip on a polygon; auto roof is for rectangles. Do not claim a detail was built if it is only a color guess.
)";

constexpr const char* kModelJson = R"(HOUSE-DECL REFERENCE — structured model JSON
Call set_house_model with {"model":{...}}. Example U model:
{"house":"u","footprint":{"points":[[0,0],[4000,0],[4000,3000],[7000,3000],[7000,0],[11000,0],[11000,8000],[0,8000]]},"walls":{"height":3000,"thickness":250,"finish":"plaster"},"openings":[{"kind":"window","wall":0,"offset":500,"width":1200,"height":1200,"sill":900}],"stoops":[{"wall":4,"offset":500,"width":2000,"depth":1200,"top":300,"thickness":150,"steps":3}],"roof_segments":[{"kind":"hip","x":5500,"y":4000,"width":11000,"depth":8000,"rise":1500,"overhang":450}],"materials":{"wall":"plaster_beige","roof":"roof_gray"},"photo":{"sky":"partly_cloudy","light":"daylight","grass":"mixed","trees":3,"fence":true,"garden":true,"environment":"garden"}}
)";

constexpr const char* kScene = R"(HOUSE-DECL REFERENCE — scene objects
Use photo for background presets: photo sky partly_cloudy|clear; photo light daylight|golden|overcast; photo grass mixed|lush|olive|dry|dark; photo trees 0..8; photo fence on|off; photo garden on|off; photo environment garden|none.
Use explicit scene objects for hero objects, coordinates in plan millimetres, rotation in degrees:
scene tree x 3000 y -5000 scale 1.2 rotation 30
scene shrub x 2000 y -4000 scale 0.8
scene boulder x 1500 y -3500 scale 0.7
scene path x 0 y -2500 width 3000 depth 1200 rotation 5
scene fence x 0 y 5000 width 10000 rotation 90
scene garden x 2000 y -1500 width 3000 depth 800
)";

}  // namespace

bool valid_house_decl_reference_section(std::string_view section) {
  for (const std::string_view name :
       {"overview", "model_json", "examples", "roofs", "openings", "materials",
        "limitations", "scene"}) {
    if (section == name) return true;
  }
  return false;
}

std::string house_decl_reference_text(std::string_view section) {
  if (section == "overview") return kOverview;
  if (section == "model_json") return kModelJson;
  if (section == "examples") return kExamples;
  if (section == "roofs") return kRoofs;
  if (section == "openings") return kOpenings;
  if (section == "materials") return kMaterials;
  if (section == "limitations") return kLimitations;
  if (section == "scene") return kScene;
  return {};
}

}  // namespace sketchcad::house_ai
