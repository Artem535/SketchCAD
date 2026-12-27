#pragma once

#include <array>
#include <string>
#include <vector>

namespace sketchcad {

// Axis-aligned face element of the hinged facade. Coordinates are millimetres:
// X across the wall, Y up from the ground, Z out of the wall face (z = 0).
enum class FacadeBoxKind {
  kWall,
  kBatten,
  kFraming,
  kPanel,
  kCorner,
  kJProfile,
  kDripCap,
  // Presentation-only metal NFS profile and bracket (not produced by the
  // Yafasad layout itself; HouseController expands batten envelopes into them).
  kProfile,
  kBracket,
  // House-concept elements; not part of the Yafasad facade layout.
  kRoof,
  kSlab,
  // Presentation-only NFS fastener (rivet heads) from the instruction.
  kFastener,
  // Plan opening inserts: frame, window glass, door leaf.
  kWindowFrame,
  kGlass,
  kDoor,
  kPlinth,
  kGutter,
  kAccent,
  // Porch/balcony columns: separate from window/door frames.
  kColumn,
};

struct FacadeTriangle {
  FacadeBoxKind kind = FacadeBoxKind::kRoof;
  double v[3][3] = {};
};

struct FacadeBox {
  FacadeBoxKind kind = FacadeBoxKind::kWall;
  double x0 = 0;
  double y0 = 0;
  double z0 = 0;
  double x1 = 0;
  double y1 = 0;
  double z1 = 0;
  // 0 front, 1 right, 2 back, 3 left for a house wall; -1 for a flat wall.
  int wall = -1;
};

// Rectangular opening in the wall plane (window, door, ...).
struct FacadeOpening {
  double x = 0;
  double y = 0;
  double width = 0;
  double height = 0;
};

// Parameters of the Yafasad facade layout. Defaults describe the 6 x 3 m wall
// requested for the colleague's demonstration and the rules of the mounting
// instruction pages 13-15 (sections 9.3-9.9, 10, 11.1-11.5, 6.1, 6.9, 6.10).
struct FacadeParams {
  // Wall.
  double wall_width = 6000;
  double wall_height = 3000;
  double wall_thickness = 200;

  // Vertical battens (obreshetka).
  double batten_width = 45;
  double batten_depth = 45;
  // Metal NFS G-profile may be 40x40/40x60; wooden battens need at least 45.
  // Standard layout calls keep the wooden default; HouseController selects
  // the NFS default explicitly.
  bool metal_profile = false;
  double max_batten_step = 400;
  double bottom_gap = 30;
  double vent_gap = 50;

  // Yafasad panels. Useful sizes depend on the collection; 1536 x 306 mm is
  // the "Baltic brick" default, not a rule from pages 13-15.
  double panel_length = 1536;
  double panel_height = 306;
  double panel_thickness = 8;
  double row_offset = 200;

  // Outer corners, top J-profile and drip cap.
  double corner_width = 100;
  double corner_thickness = 8;
  double expansion_gap = 8;
  double j_profile_size = 25;
  double j_profile_thickness = 4;
  double drip_cap_depth = 80;
  double drip_cap_height = 12;

  // Solid wide battens around openings.
  double framing_width = 120;

  std::vector<FacadeOpening> openings;
};

struct FacadeLayout {
  // Empty on success; otherwise a stable key from house-facade.adoc.
  std::string error;
  std::vector<FacadeBox> boxes;
  // Presentation-only triangles (hip roof in the Filament plan render).
  std::vector<FacadeTriangle> triangles;
  // Set by layout_house; zero for a single flat wall.
  double house_width = 0.0;
  double house_depth = 0.0;
  int batten_count = 0;
  int framing_count = 0;
  int panel_count = 0;
  int row_count = 0;
  double step = 0;
};

// Deterministic, Qt/OCCT-free layout of the Yafasad facade on a flat wall.
// Returns an error key and no boxes when a parameter breaks the instruction
// limits; no partially built layout is returned.
FacadeLayout layout_facade(const FacadeParams& params);

// Outer walls of a rectangular house footprint. Order matches the public
// openings array and the error prefixes used by layout_house.
enum class HouseWall {
  kFront = 0,  // +Z
  kRight = 1,  // +X
  kBack = 2,   // -Z
  kLeft = 3,   // -X
};

// Rectangular plan house. The footprint spans X [0, width] and Z [0, depth];
// Y is up from the ground. The shared facade parameters supply battens,
// panels, corners, J-profile and drip cap; wall_width/wall_height/
// wall_thickness and openings are overridden per wall. Front/back walls use
// width, right/left walls use depth. Openings are local to a wall: X runs
// from its left edge as seen from outside and Y from the ground.
struct HouseParams {
  double width = 6000;
  double depth = 8000;
  double wall_height = 3000;
  double wall_thickness = 200;
  FacadeParams facade;
  std::array<std::vector<FacadeOpening>, 4> openings;
};

// Complete facade parameters for one wall of the house.
FacadeParams house_wall_params(const HouseParams& house, HouseWall wall);

// Lays out all four outer facades in world coordinates. Each wall is
// validated and the first error is returned with a wall prefix
// (`front_`, `right_`, `back_`, `left_`). Counters sum over the walls;
// row_count and step are the maximum across the walls.
FacadeLayout layout_house(const HouseParams& house);

}  // namespace sketchcad
