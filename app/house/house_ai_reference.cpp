#include "house/house_ai_reference.h"

#include <array>
#include <string>

namespace sketchcad::house_ai {
namespace {

constexpr const char* kOverview = R"(HOUSE-DECL REFERENCE — overview
house-decl is the only house authoring language. set_house_declaration is the only design tool; this reference is read-only.
Sizes are millimetres and plan coordinates are millimetres. A declaration replaces the whole house.
Commands: house "name"; units mm; footprint W D or footprint polygon x0 y0 x1 y1 ...; walls; window/door; stoop; roof; roof_segment; gable; roof_trim; gutters; carport; porch; paving; plinth; quoins; chimney; material; colors; photo; scene; view. An attached carport or porch is not part of the enclosed footprint: keep footprint W D and use carport/porch, not footprint polygon. For the standard gable-carport reference use the carport continuation (no separate); separate is only for a visibly different roof plane. For a low three-quarter reference use view photo_left or photo_right matching the side; for a high three-quarter reference use photo_left_high or photo_right_high; for a nearly frontal reference with a narrow visible side wall use photo_front_left or photo_front_right; not iso. For a straight-on front elevation use view front. porch supports roof gable|shed|shed_x|hip|none, roof_rise R, roof_overhang O, steps_side left|right|center and steps_width W; choose from the reference. Use shed_x for a clearly pitched porch shed roof (high edge at the wall, low edge at the outer posts); plain shed keeps the legacy shallow plate. Repeat porch, stoop and balcony lines for more than one; each creates its own element. Steps may be at one end, not always centred.
Structural proportions: windows are usually 1200-1800 wide and 1100-1600 tall, not narrow tall slits; use columns 1 for a narrow window. Roof rise is eave-to-ridge (about 0.18-0.35 of the span for 20-35 degrees), overhang 400-700. Chimney height is the stack above the eave; a chimney that rises above the ridge uses height = roof_rise + 200..500 (the cap is added on top), not the total building height. Add porch railing along the open porch edges (leave the stair gap) and balcony railing when the reference shows them. Materials are secondary to these proportions.
Rectangles use side forms and may use roof_segment (for example a hip roof) without becoming a polygon. Use storeys N (1..10) for floors stacked at the wall height; add floor INDEX footprint W D for a centred smaller upper floor on a rectangular house (the main gable roof, trim and gable panel follow the top-floor footprint; use roof_segment for a different upper roof). Window/door sills are measured from ground and roof/chimney/gable objects belong to the top floor. An attic is not a storey: one storey plus attic uses a tall gable roof, gable wall sides and windows with sill above the eave; add a standalone `attic` line to declare the attic; hip attics can use roof_segment hip plus `dormer front offset width depth rise sill`. Each dormer automatically includes a centered framed front window; do not add a separate high window. When the catalog brief says 1 storey plus attic, treat the house as attic even if the title says two-storey. Use `window ... arch` for a semicircular arched window and `door ... arch` for a round-headed door (the wall opening remains rectangular and the frame plate fills it). Mark an actual terrace/veranda with the optional `terrace` token on its porch/stoop/balcony line; do not mark entry-only porches/stoops. Use the optional `brackets` token on a porch when the canopy is carried by brackets instead of full columns. A hip attic keeps storeys 1 with a tall hip (rise at least 2000) plus dormer lines and/or windows with sill above the eave; without them it reads as one storey. Do not use storeys 2 for an attic. A gable roof closes both ends: use gable front plus gable back (or gable left/right); an unmentioned gable end is open. A plain wall gable uses gable wall front; gable wall front closes a plain wall gable with wall material, while gable front adds a wooden panel only when the reference shows one. For a raised porch (top > 0) a door behind a raised porch must use sill = top; column_height must clear the door. For compact cottages 250-400 overhang and 120-160 thickness are normal; not a default 600/180. Horizontal boards = finish siding; do not use finish brick for a brown board wall. The compact_cottage section has a complete compact cottage example. For a low three-quarter reference use view photo_left or photo_right matching the side; for a high three-quarter reference use photo_left_high or photo_right_high; for a nearly frontal reference with a narrow visible side wall use photo_front_left or photo_front_right; not iso. For a straight-on front elevation use view front. Use `canopy front offset width depth top rise [roof gable|shed|hip]` for a small door canopy without a deck or posts. For a pitched porch shed roof use `roof shed_x`; plain `roof shed` keeps the legacy shallow plate. On a vertical side wall, `porch wall N ... roof shed_x` adds a lean-to canopy from the wall to the outer posts; vertical side wall with roof none or shed_x is supported (other side roofs are rejected). U/L/composite, chamfered and other non-rectilinear plans use footprint polygon, wall-index openings/stoops and explicit roof_segment; polygon plans cannot use roof, roof_trim, gable, gutters, carport or paving, but a polygon may use porch front when wall 0 is a full-width horizontal front wall at y=0, or porch wall N on a horizontal front-facing segment at y=0.
Use only the provided tools; do not return a JSON house schema.
)";

constexpr const char* kGableCarportExample = R"(house "gable-carport"
units mm
view photo_left
footprint 5640 10000
walls height 3500 thickness 250 finish plaster
roof gable ridge y rise 1500 overhang 500 thickness 140
roof_trim
gutters
colors wall #efe4d4 roof #4d4b48 trim #f8f4ec panel #9f6938 plinth #b09f86
gable front
gable back
plinth 500
window front 650 1400 1600 700 frame 110 columns 2 rows 1 layers 2
window front 3590 1400 1600 700 frame 110 columns 2 rows 1 layers 2
chimney 1900 7000 600 600 2300 900 240
door left 4500 1000 2100 0
carport left 3600 10000 5000 4
material wall plaster_beige
material roof roof_gray
material panel wood_honey
material plinth stone_beige
material slab paving_gray
material trim white_paint
material window_frame white_paint
material glass glass_clear
material wood_frame wood_honey
photo sky partly_cloudy
photo light golden
photo grass mixed
photo trees 3
photo fence on
photo garden on
photo environment garden
)";

constexpr const char* kCompactCottageExample = R"(house "compact-cottage"
units mm
view photo_left
footprint 5000 5800
walls height 2700 thickness 250 finish siding
window front 600 1500 1300 850 frame 110 columns 2 rows 1 layers 2
door front offset 3400 width 950 height 2050 sill 400
window left 1400 1200 1200 850 frame 110 columns 2 rows 1 layers 2
porch front offset 3000 width 1900 depth 1200 top 400 thickness 150 column_height 1800 steps 3 railing steps_side right steps_width 1000 roof gable roof_rise 450 roof_overhang 250
roof gable ridge y rise 1600 overhang 300 thickness 130
roof_trim
gable wall front
gable back
plinth 300
material wall brick_brown
material roof roof_brown
material panel wood_honey
material plinth paving_gray
material slab wood_honey
material trim wood_honey
material window_frame wood_honey
material glass glass_clear
material wood_frame wood_honey
colors wall #6b4a3a roof #5a4a40 trim #c79a5b panel #c79a5b
photo sky clear
photo light daylight
photo grass lush
photo trees 0
photo fence off
photo garden off
photo environment none
)";

constexpr const char* kExamples = R"(HOUSE-DECL REFERENCE — examples

Brick house:
house "brick"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish brick
roof gable ridge y rise 1800 overhang 500 thickness 180

Siding house:
house "siding"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish siding
roof gable ridge y rise 1800 overhang 500 thickness 180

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

Rectangle with hip roof and porch:
house "hip-porch"
units mm
footprint 10840 10190
walls height 3000 thickness 250 finish plaster
window front 1000 1500 1500 900
door front 4500 1000 2100 0
porch front offset 4000 width 2200 depth 1500 top 300 thickness 150 column_height 2400 steps 2 railing
roof_segment hip x 5420 y 5095 width 10840 depth 10190 rise 1800 overhang 500 thickness 180
material wall plaster_beige
material roof roof_gray
material trim white_paint

Two-storey house with storeys 2:
house "two"
units mm
storeys 2
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
window front offset 1000 width 1200 height 1200 sill 900
window front offset 1000 width 1200 height 1200 sill 3900
door front offset 4500 width 1000 height 2100 sill 0
balcony front offset 3000 width 3000 depth 1200 top 3300 thickness 150 railing
roof gable ridge y rise 1800 overhang 500 thickness 180
material wall plaster_beige
material roof roof_gray

One-storey house with attic:
house "attic"
units mm
footprint 8000 7000
walls height 3000 thickness 250 finish plaster
window front 1000 1200 1200 900
door front 4500 1000 2100 0
roof gable ridge y rise 3000 overhang 500 thickness 180
gable wall left
gable wall right
window left offset 1500 width 800 height 1000 sill 3300
material wall plaster_beige

A polygon may use porch front only when wall 0 is a full-width horizontal front wall at y=0, or porch wall N on a horizontal front-facing segment at y=0.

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

Chamfered non-rectilinear plan:
house "chamfer"
units mm
footprint polygon 0 0 6000 0 6000 4000 5000 5000 0 5000
walls height 3000 thickness 250 finish plaster
window wall 0 1000 1500 1500 900
door wall 0 3500 1000 2100 0
stoop wall 0 offset 3500 width 1800 depth 1200 top 300 thickness 150 steps 2
roof_segment hip x 3000 y 2500 width 6000 depth 5000 rise 1500 overhang 400
plinth 400
material wall plaster_beige

Full photo house with a continuous carport roof:
)";

constexpr const char* kRoofs = R"(HOUSE-DECL REFERENCE — roofs and roof details
On a rectangle: roof gable ridge x|y rise R overhang OH center C thickness T. A hip roof alone does not require a polygon: a rectangle can use roof_segment hip|gable|lean-to x X y Y width W depth D rise R overhang O [thickness T] while keeping footprint W D, side forms and porch.
On a polygon or composite plan: roof_segment hip|gable|lean-to x X y Y width W depth D rise R overhang O [thickness T] (for lean-to, ridge y slopes along x; ridge x slopes along y; close the high side with `shed wall left` for ridge y or `shed wall front` for ridge x). width/depth are the plan footprint of that roof volume; x/y are its centre. Use one segment per wing/volume. Do not mix roof_segment with roof, roof_trim, gable, gutters or carport.
gable left|right|front|back adds a gable face. gable front adds the wooden front gable panel and its band; gable wall front closes a plain wall gable with wall material; gable front only when the reference shows a wooden panel. A gable requires a roof. gable left/right/back add gable infill. A gable roof closes both ends: use gable front plus gable back (or gable left/right); an unmentioned gable end is open.
roof_trim adds fascia and soffit; it requires a main roof with ridge y. gutters adds gutters and downspouts; it requires a roof and is not supported with a separate carport.
)";

constexpr const char* kOpenings = R"(HOUSE-DECL REFERENCE — openings and stoops
On a rectangle: window front 1000 1200 1200 900 (side, offset, width, height, sill). Side is front/right/back/left.
On a polygon: window wall N 500 1200 1200 900; door wall N 500 1000 2100 0. N is the 0-based wall index in the declared outline order. Side forms are not accepted on a polygon.
Optional window properties: frame 50, columns 2, rows 2, layers 2, curtain. columns is 2..8, rows is 1..8, layers is 1..3, frame is 10..200.
Stoop on a rectangle: stoop front offset 500 width 2000 depth 1200 top 300 thickness 150 steps 3.
Stoop on a polygon: stoop wall N offset 500 width 2000 depth 1200 top 300 thickness 150 steps 3. It is an uncovered deck with steps, not a covered porch.
)";

constexpr const char* kMaterials = R"(HOUSE-DECL REFERENCE — materials
Add material <slot> <material_id> for every visible surface. colors are only fallback.
Valid slots: wall, roof, panel, plinth, slab, trim, window_frame, glass, wood_frame, accent, column.
Valid material ids: plaster_beige, brick_red, brick_brown, roof_gray, roof_brown, wood_honey, stone_beige, paving_gray, white_paint, glass_clear.
There is no door slot: the entry door uses wood_frame. Example:
material wall plaster_beige
material roof roof_gray
material panel wood_honey
material plinth stone_beige
material trim white_paint
material window_frame white_paint
material glass glass_clear
material wood_frame wood_honey
Match the reference: use white_paint frames only when the frames are white;
for beige/wood frames use wood_honey for window_frame and wood_frame. roof_gray
is cool gray; for a warm brown roof use colors roof #5a4a40 and do not assign
material roof. Match mullions with columns/rows (2x2 grid: columns 2 rows 2).
)";

constexpr const char* kLimitations = R"(HOUSE-DECL REFERENCE — limitations
Quoins/pilasters are supported on a rectangle or polygon with `quoins` (optional `quoins size 400`). Plinth and chimney are supported on a polygon.
Not supported on a polygon: roof, roof_trim, gable, gutters, carport, paving. `porch front` is supported on a polygon when wall 0 is a full-width horizontal front at y=0; `porch wall N` is supported on a horizontal front-facing segment at y=0 or a vertical side wall with roof none or shed_x (shed_x is the lean-to canopy). Otherwise use roof_segment, wall-index windows/doors/stoops, plinth, chimney, quoins and scene. There is no per-door arbitrary color; the entry door uses wood_frame.
A carport requires a main gable roof with ridge y and is only supported on a rectangle. Without separate it continues the main roof slope and must not set rise/overhang/thickness; with separate it is an independent lean-to and those properties are allowed. gutters cannot be combined with a separate carport.
State unsupported details as assumptions; do not invent commands and do not claim a detail was built if it is only a color guess.
)";

constexpr const char* kCarport = R"(HOUSE-DECL REFERENCE — carport
A left-side carport on a rectangular plan uses:
carport left width depth centerY columns
The main roof must be `roof gable ridge y ...` and the carport requires that roof.

Continuation (the gable-carport reference): omit `separate`. The left slope of the main roof continues as one plane over the carport. Do not set rise, overhang or thickness on a continuation carport; they inherit the main roof. This is the typical photo-reference mode.
Separate: add `separate`. The carport gets its own lean-to roof and may set rise R, overhang O and thickness T. Use it only when the reference clearly shows an independent roof. gutters are not supported with a separate carport.
Columns and their stone bases are generated automatically for an attached carport. Carport is not supported on a polygon plan.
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
       {"overview", "examples", "roofs", "openings", "materials",
        "limitations", "scene", "carport", "gable_carport",
        "compact_cottage"}) {
    if (section == name) return true;
  }
  return false;
}

std::string house_decl_reference_text(std::string_view section) {
  if (section == "overview") return kOverview;
  if (section == "examples")
    return std::string(kExamples) + "\n" + kGableCarportExample;
  if (section == "roofs") return kRoofs;
  if (section == "openings") return kOpenings;
  if (section == "materials") return kMaterials;
  if (section == "limitations") return kLimitations;
  if (section == "scene") return kScene;
  if (section == "carport") return kCarport;
  if (section == "gable_carport") return kGableCarportExample;
  if (section == "compact_cottage") return kCompactCottageExample;
  return {};
}

}  // namespace sketchcad::house_ai
