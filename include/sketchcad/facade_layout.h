#pragma once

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
};

struct FacadeBox {
  FacadeBoxKind kind = FacadeBoxKind::kWall;
  double x0 = 0;
  double y0 = 0;
  double z0 = 0;
  double x1 = 0;
  double y1 = 0;
  double z1 = 0;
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

}  // namespace sketchcad
