#include "sketchcad/facade_layout.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace sketchcad {
namespace {

struct Rect {
  double x0 = 0;
  double y0 = 0;
  double x1 = 0;
  double y1 = 0;
};

bool finite(double value) { return std::isfinite(value); }

bool positive_finite(double value) { return finite(value) && value > 0; }

bool overlaps(const Rect& a, const Rect& b) {
  return a.x0 < b.x1 && b.x0 < a.x1 && a.y0 < b.y1 && b.y0 < a.y1;
}

// Removes `cut` from every rectangle, producing up to four rectangles per
// input rectangle. Used instead of OCCT booleans so the layout stays pure data.
std::vector<Rect> subtract_rect(const std::vector<Rect>& rects, const Rect& cut) {
  std::vector<Rect> result;
  for (const Rect& rect : rects) {
    if (!overlaps(rect, cut)) {
      result.push_back(rect);
      continue;
    }
    if (cut.x0 > rect.x0) {
      Rect left{rect.x0, rect.y0, std::min(cut.x0, rect.x1), rect.y1};
      if (left.x1 > left.x0) result.push_back(left);
    }
    if (cut.x1 < rect.x1) {
      Rect right{std::max(cut.x1, rect.x0), rect.y0, rect.x1, rect.y1};
      if (right.x1 > right.x0) result.push_back(right);
    }
    const double middle_x0 = std::max(rect.x0, cut.x0);
    const double middle_x1 = std::min(rect.x1, cut.x1);
    if (middle_x1 > middle_x0) {
      if (cut.y0 > rect.y0) {
        Rect bottom{middle_x0, rect.y0, middle_x1, std::min(cut.y0, rect.y1)};
        if (bottom.y1 > bottom.y0) result.push_back(bottom);
      }
      if (cut.y1 < rect.y1) {
        Rect top{middle_x0, std::max(cut.y1, rect.y0), middle_x1, rect.y1};
        if (top.y1 > top.y0) result.push_back(top);
      }
    }
  }
  return result;
}

std::vector<Rect> subtract_openings(std::vector<Rect> rects,
                                    const std::vector<Rect>& openings) {
  for (const Rect& opening : openings)
    rects = subtract_rect(rects, opening);
  return rects;
}

void append_box(FacadeLayout& layout, FacadeBoxKind kind, const Rect& rect,
                double z0, double z1) {
  if (rect.x1 <= rect.x0 || rect.y1 <= rect.y0 || z1 <= z0) return;
  layout.boxes.push_back(
      FacadeBox{kind, rect.x0, rect.y0, z0, rect.x1, rect.y1, z1});
}

}  // namespace

FacadeLayout layout_facade(const FacadeParams& params) {
  FacadeLayout layout;

  if (!positive_finite(params.wall_width) ||
      !positive_finite(params.wall_height) ||
      !positive_finite(params.wall_thickness))
    layout.error = "wall_invalid";
  else if (!positive_finite(params.batten_width) ||
           params.batten_width < (params.metal_profile ? 40.0 : 45.0) ||
           !positive_finite(params.batten_depth) ||
           params.batten_depth < (params.metal_profile ? 40.0 : 45.0))
    layout.error = "batten_too_small";
  else if (!positive_finite(params.max_batten_step) ||
           params.max_batten_step > 400)
    layout.error = "step_too_large";
  else if (!finite(params.bottom_gap) || params.bottom_gap < 30)
    layout.error = "bottom_gap_too_small";
  else if (!finite(params.vent_gap) || params.vent_gap < 50)
    layout.error = "vent_gap_too_small";
  else if (params.batten_depth > params.vent_gap)
    layout.error = "batten_too_deep";
  else if (!finite(params.expansion_gap) || params.expansion_gap < 6 ||
           params.expansion_gap > 10)
    layout.error = "expansion_gap_out_of_range";
  else if (!finite(params.row_offset) || params.row_offset < 0 ||
           (params.row_offset > 0 && params.row_offset < 200))
    layout.error = "row_offset_too_small";
  else if (!positive_finite(params.panel_length) ||
           !positive_finite(params.panel_height) ||
           !positive_finite(params.panel_thickness))
    layout.error = "panel_invalid";
  else if (!positive_finite(params.corner_width) ||
           !positive_finite(params.corner_thickness) ||
           !positive_finite(params.j_profile_size) ||
           !positive_finite(params.j_profile_thickness) ||
           !positive_finite(params.drip_cap_depth) ||
           !positive_finite(params.drip_cap_height) ||
           !positive_finite(params.framing_width))
    layout.error = "profile_invalid";
  if (!layout.error.empty()) return layout;

  // Openings must be finite, inside the wall and pairwise disjoint.
  for (const FacadeOpening& opening : params.openings) {
    if (!finite(opening.x) || !finite(opening.y) ||
        !positive_finite(opening.width) || !positive_finite(opening.height) ||
        opening.x < 0 || opening.y < 0 ||
        opening.x + opening.width > params.wall_width ||
        opening.y + opening.height > params.wall_height) {
      layout.error = "opening_invalid";
      return layout;
    }
  }
  for (std::size_t i = 0; i < params.openings.size(); ++i) {
    const Rect a{params.openings[i].x, params.openings[i].y,
                 params.openings[i].x + params.openings[i].width,
                 params.openings[i].y + params.openings[i].height};
    for (std::size_t j = i + 1; j < params.openings.size(); ++j) {
      const Rect b{params.openings[j].x, params.openings[j].y,
                   params.openings[j].x + params.openings[j].width,
                   params.openings[j].y + params.openings[j].height};
      if (overlaps(a, b)) {
        layout.error = "openings_overlap";
        return layout;
      }
    }
  }
  if (!params.openings.empty() &&
      (params.framing_width < 100 || params.framing_width > 150)) {
    layout.error = "framing_width_out_of_range";
    return layout;
  }

  const double wall_width = params.wall_width;
  const double wall_height = params.wall_height;
  const double panel_left = params.corner_width;
  const double panel_right = wall_width - params.corner_width;
  const double panel_bottom = params.bottom_gap;
  const double panel_top = wall_height - params.j_profile_size;
  const double batten_usable = wall_width - params.batten_width;
  if (panel_right <= panel_left || panel_top <= panel_bottom ||
      batten_usable <= 0) {
    layout.error = "panel_field_empty";
    return layout;
  }

  std::vector<Rect> opening_rects;
  opening_rects.reserve(params.openings.size());
  for (const FacadeOpening& opening : params.openings)
    opening_rects.push_back(Rect{opening.x, opening.y,
                                 opening.x + opening.width,
                                 opening.y + opening.height});

  // --- Wall -----------------------------------------------------------------
  layout.boxes = {};
  {
    std::vector<Rect> wall_rects{Rect{0, 0, wall_width, wall_height}};
    wall_rects = subtract_openings(wall_rects, opening_rects);
    for (const Rect& rect : wall_rects)
      append_box(layout, FacadeBoxKind::kWall, rect, -params.wall_thickness, 0);
  }

  const double panel_back = params.vent_gap;
  const double panel_front = params.vent_gap + params.panel_thickness;
  const double batten_back = params.vent_gap - params.batten_depth;

  // --- Vertical battens -----------------------------------------------------
  // n battens with n-1 equal axes; the first and last sit at the wall edges.
  const double gaps = std::ceil(batten_usable / params.max_batten_step);
  const int count = static_cast<int>(gaps) + 1;
  layout.step = count > 1 ? batten_usable / static_cast<double>(count - 1) : 0;
  for (int i = 0; i < count; ++i) {
    const double x0 = params.batten_width / 2 + i * layout.step -
                      params.batten_width / 2;
    const double x1 = x0 + params.batten_width;
    // Regular battens give way to the wide framing around every opening.
    bool replaced = false;
    for (const FacadeOpening& opening : params.openings) {
      const double left = opening.x - params.framing_width;
      const double right = opening.x + opening.width + params.framing_width;
      if (x0 < right && left < x1) {
        replaced = true;
        break;
      }
    }
    if (replaced) continue;
    std::vector<Rect> rects{Rect{x0, params.bottom_gap, x1, wall_height}};
    rects = subtract_openings(rects, opening_rects);
    for (const Rect& rect : rects) {
      append_box(layout, FacadeBoxKind::kBatten, rect, batten_back,
                 params.vent_gap);
      ++layout.batten_count;
    }
  }

  // --- Wide framing around openings ----------------------------------------
  for (const FacadeOpening& opening : params.openings) {
    const double left = opening.x;
    const double right = opening.x + opening.width;
    const double bottom = opening.y;
    const double top = opening.y + opening.height;
    // Vertical framing battens on both sides; clip to the wall, subtract any
    // other opening that might reach them.
    std::vector<Rect> vertical{
        Rect{std::max(0.0, left - params.framing_width), params.bottom_gap,
             left, wall_height},
        Rect{right, params.bottom_gap,
             std::min(wall_width, right + params.framing_width), wall_height},
    };
    vertical = subtract_openings(vertical, opening_rects);
    for (const Rect& rect : vertical) {
      append_box(layout, FacadeBoxKind::kFraming, rect, batten_back,
                 params.vent_gap);
      ++layout.framing_count;
    }
    // Horizontal framing above and below; inside the opening's X span.
    std::vector<Rect> horizontal{
        Rect{left, std::max(params.bottom_gap, bottom - params.framing_width),
             right, bottom},
        Rect{left, top, right,
             std::min(wall_height, top + params.framing_width)},
    };
    horizontal = subtract_openings(horizontal, opening_rects);
    for (const Rect& rect : horizontal) {
      append_box(layout, FacadeBoxKind::kFraming, rect, batten_back,
                 params.vent_gap);
      ++layout.framing_count;
    }
  }

  // --- Panels ---------------------------------------------------------------
  const double field_height = panel_top - panel_bottom;
  layout.row_count =
      static_cast<int>(std::ceil(field_height / params.panel_height));
  for (int row = 0; row < layout.row_count; ++row) {
    const double y0 = panel_bottom + row * params.panel_height;
    const double y1 = std::min(y0 + params.panel_height, panel_top);
    const double offset = (row % 2 == 0) ? 0 : params.row_offset;
    double start = panel_left - offset;
    // Start one tile earlier if the shifted start leaves a gap at the field.
    while (start > panel_left) start -= params.panel_length;
    for (; start < panel_right; start += params.panel_length) {
      const double x0 = std::max(start, panel_left);
      const double x1 = std::min(start + params.panel_length, panel_right);
      if (x1 <= x0) continue;
      std::vector<Rect> rects{Rect{x0, y0, x1, y1}};
      rects = subtract_openings(rects, opening_rects);
      for (const Rect& rect : rects) {
        append_box(layout, FacadeBoxKind::kPanel, rect, panel_back,
                   panel_front);
        ++layout.panel_count;
      }
    }
  }

  // --- Outer corners --------------------------------------------------------
  const double corner_y0 = params.bottom_gap + params.expansion_gap;
  const double corner_y1 = wall_height - params.expansion_gap;
  {
    // Left corner: front leg plus side return.
    std::vector<Rect> front{Rect{0, corner_y0, params.corner_width, corner_y1}};
    front = subtract_openings(front, opening_rects);
    for (const Rect& rect : front)
      append_box(layout, FacadeBoxKind::kCorner, rect, panel_front,
                 panel_front + params.corner_thickness);
    append_box(layout, FacadeBoxKind::kCorner,
               Rect{-params.corner_thickness, corner_y0, 0, corner_y1},
               -params.wall_thickness, panel_front + params.corner_thickness);
    // Right corner.
    std::vector<Rect> right_front{Rect{panel_right, corner_y0, wall_width,
                                       corner_y1}};
    right_front = subtract_openings(right_front, opening_rects);
    for (const Rect& rect : right_front)
      append_box(layout, FacadeBoxKind::kCorner, rect, panel_front,
                 panel_front + params.corner_thickness);
    append_box(layout, FacadeBoxKind::kCorner,
               Rect{wall_width, corner_y0, wall_width + params.corner_thickness,
                    corner_y1},
               -params.wall_thickness, panel_front + params.corner_thickness);
  }

  // --- Top J-profile and bottom drip cap ------------------------------------
  append_box(layout, FacadeBoxKind::kJProfile,
             Rect{panel_left, panel_top, panel_right, wall_height}, panel_front,
             panel_front + params.j_profile_thickness);
  append_box(layout, FacadeBoxKind::kDripCap,
             Rect{0, 0, wall_width, params.drip_cap_height}, 0,
             panel_front + params.drip_cap_depth);

  return layout;
}

namespace {

FacadeBox transform_house_box(const FacadeBox& box, HouseWall wall,
                              double width, double depth) {
  FacadeBox result = box;
  result.wall = static_cast<int>(wall);
  switch (wall) {
    case HouseWall::kFront:
      result.z0 = depth + box.z0;
      result.z1 = depth + box.z1;
      break;
    case HouseWall::kBack:
      result.x0 = width - box.x1;
      result.x1 = width - box.x0;
      result.z0 = -box.z1;
      result.z1 = -box.z0;
      break;
    case HouseWall::kRight:
      result.x0 = width + box.z0;
      result.x1 = width + box.z1;
      result.z0 = depth - box.x1;
      result.z1 = depth - box.x0;
      break;
    case HouseWall::kLeft:
      result.x0 = -box.z1;
      result.x1 = -box.z0;
      result.z0 = box.x0;
      result.z1 = box.x1;
      break;
  }
  return result;
}

const char* wall_prefix(HouseWall wall) {
  switch (wall) {
    case HouseWall::kFront:
      return "front_";
    case HouseWall::kRight:
      return "right_";
    case HouseWall::kBack:
      return "back_";
    case HouseWall::kLeft:
      return "left_";
  }
  return "";
}

}  // namespace

FacadeParams house_wall_params(const HouseParams& house, HouseWall wall) {
  FacadeParams params = house.facade;
  const int index = static_cast<int>(wall);
  const bool side = wall == HouseWall::kRight || wall == HouseWall::kLeft;
  params.wall_width = side ? house.depth : house.width;
  params.wall_height = house.wall_height;
  params.wall_thickness = house.wall_thickness;
  params.openings = house.openings[index];
  return params;
}

FacadeLayout layout_house(const HouseParams& house) {
  FacadeLayout result;
  result.house_width = house.width;
  result.house_depth = house.depth;
  std::vector<FacadeBox> boxes;
  for (const HouseWall wall :
       {HouseWall::kFront, HouseWall::kRight, HouseWall::kBack,
        HouseWall::kLeft}) {
    const FacadeParams params = house_wall_params(house, wall);
    FacadeLayout wall_layout = layout_facade(params);
    if (!wall_layout.error.empty()) {
      result.error = std::string(wall_prefix(wall)) + wall_layout.error;
      return result;
    }
    for (const FacadeBox& box : wall_layout.boxes)
      boxes.push_back(
          transform_house_box(box, wall, house.width, house.depth));
    result.batten_count += wall_layout.batten_count;
    result.framing_count += wall_layout.framing_count;
    result.panel_count += wall_layout.panel_count;
    result.row_count = std::max(result.row_count, wall_layout.row_count);
    result.step = std::max(result.step, wall_layout.step);
  }
  result.boxes = std::move(boxes);
  return result;
}

}  // namespace sketchcad
