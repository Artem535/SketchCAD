#include "sketchcad/house_object_library.h"

#include <cmath>
#include <set>

namespace sketchcad {
namespace {

HouseObjectParameter parameter(const char* id, const char* unit, double value,
                               double minimum = 0.0) {
  return HouseObjectParameter{id, unit, value, minimum};
}

HouseObjectType type(const char* id, const char* title,
                     HouseObjectFamily family, HouseObjectPlacement placement,
                     const char* symbol, const char* builder,
                     bool cuts_opening = false) {
  HouseObjectType value;
  value.id = id;
  value.title = title;
  value.family = family;
  value.placement = placement;
  value.symbol = symbol;
  value.builder = builder;
  value.cuts_opening = cuts_opening;
  return value;
}

std::vector<HouseObjectType> make_library() {
  std::vector<HouseObjectType> library;

  HouseObjectType window = type("window", "Окно", HouseObjectFamily::kOpening,
                                HouseObjectPlacement::kWall, "window", "window",
                                true);
  window.parameters = {parameter("width", "mm", 1400.0),
                       parameter("height", "mm", 1200.0),
                       parameter("sill", "mm", 900.0)};
  library.push_back(window);

  HouseObjectType window_arch =
      type("window_arch", "Арочное окно", HouseObjectFamily::kOpening,
           HouseObjectPlacement::kWall, "window", "window", true);
  window_arch.parameters = {parameter("width", "mm", 1400.0),
                            parameter("height", "mm", 1600.0),
                            parameter("sill", "mm", 900.0)};
  library.push_back(window_arch);

  HouseObjectType glazing =
      type("glazing", "Остекление", HouseObjectFamily::kOpening,
           HouseObjectPlacement::kWall, "window", "window_glass");
  glazing.parameters = {parameter("width", "mm", 1400.0),
                        parameter("height", "mm", 1200.0),
                        parameter("sill", "mm", 900.0)};
  library.push_back(glazing);

  HouseObjectType glazing_arch =
      type("glazing_arch", "Арочное остекление", HouseObjectFamily::kOpening,
           HouseObjectPlacement::kWall, "window", "window_glass");
  glazing_arch.parameters = {parameter("width", "mm", 1400.0),
                             parameter("height", "mm", 1600.0),
                             parameter("sill", "mm", 900.0)};
  library.push_back(glazing_arch);

  HouseObjectType window_curtain =
      type("window_curtain", "Занавески окна", HouseObjectFamily::kFinish,
           HouseObjectPlacement::kWall, "window", "window_curtain");
  window_curtain.parameters = {parameter("width", "mm", 1400.0),
                               parameter("height", "mm", 1200.0),
                               parameter("sill", "mm", 900.0)};
  library.push_back(window_curtain);

  HouseObjectType window_trim =
      type("window_trim", "Наличник окна", HouseObjectFamily::kFinish,
           HouseObjectPlacement::kWall, "window", "window_trim");
  window_trim.parameters = {parameter("width", "mm", 1600.0),
                            parameter("height", "mm", 1300.0),
                            parameter("sill", "mm", 850.0)};
  library.push_back(window_trim);

  HouseObjectType window_trim_arch =
      type("window_trim_arch", "Арочный наличник", HouseObjectFamily::kFinish,
           HouseObjectPlacement::kWall, "window", "window_trim");
  window_trim_arch.parameters = {parameter("width", "mm", 1600.0),
                                 parameter("height", "mm", 1800.0),
                                 parameter("sill", "mm", 850.0)};
  library.push_back(window_trim_arch);

  HouseObjectType door_trim =
      type("door_trim", "Наличник двери", HouseObjectFamily::kFinish,
           HouseObjectPlacement::kWall, "door", "door_trim");
  door_trim.parameters = {parameter("width", "mm", 2800.0),
                          parameter("height", "mm", 2300.0),
                          parameter("sill", "mm", 0.0)};
  library.push_back(door_trim);

  HouseObjectType window_sill =
      type("window_sill", "Подоконник", HouseObjectFamily::kFinish,
           HouseObjectPlacement::kWall, "window", "window_sill");
  window_sill.parameters = {parameter("width", "mm", 1600.0),
                            parameter("height", "mm", 100.0),
                            parameter("sill", "mm", 800.0)};
  library.push_back(window_sill);

  HouseObjectType door = type("door", "Дверь", HouseObjectFamily::kOpening,
                              HouseObjectPlacement::kWall, "door", "door", true);
  door.parameters = {parameter("width", "mm", 2400.0),
                     parameter("height", "mm", 2100.0)};
  library.push_back(door);

  HouseObjectType entry_door =
      type("entry_door", "Входная дверь", HouseObjectFamily::kOpening,
           HouseObjectPlacement::kWall, "door", "entry_door", true);
  entry_door.parameters = {parameter("width", "mm", 1000.0),
                           parameter("height", "mm", 2100.0),
                           parameter("thickness", "mm", 80.0)};
  library.push_back(entry_door);

  HouseObjectType column =
      type("column", "Колонна", HouseObjectFamily::kColumn,
           HouseObjectPlacement::kFloorPlan, "column", "column");
  column.parameters = {parameter("width", "mm", 250.0),
                       parameter("depth", "mm", 250.0),
                       parameter("height", "mm", 3000.0)};
  library.push_back(column);

  HouseObjectType column_base =
      type("column_base", "Тумба колонны", HouseObjectFamily::kStructure,
           HouseObjectPlacement::kFloorPlan, "column", "column_base");
  column_base.parameters = {parameter("width", "mm", 320.0),
                            parameter("depth", "mm", 320.0),
                            parameter("height", "mm", 450.0)};
  library.push_back(column_base);

  HouseObjectType roof = type("roof", "Кровля", HouseObjectFamily::kRoof,
                              HouseObjectPlacement::kRoof, "roof", "hip_roof");
  roof.parameters = {parameter("height", "mm", 2800.0),
                     parameter("overhang", "mm", 700.0)};
  library.push_back(roof);

  HouseObjectType roof_gable =
      type("roof_gable", "Двускатная кровля", HouseObjectFamily::kRoof,
           HouseObjectPlacement::kRoof, "roof", "roof_gable");
  roof_gable.parameters = {parameter("width", "mm", 9000.0),
                           parameter("depth", "mm", 10000.0),
                           parameter("height", "mm", 2200.0)};
  library.push_back(roof_gable);

  HouseObjectType gable_panel =
      type("gable_panel", "Фронтон-панель", HouseObjectFamily::kFinish,
           HouseObjectPlacement::kRoof, "roof", "gable_panel");
  gable_panel.parameters = {parameter("width", "mm", 9000.0),
                            parameter("depth", "mm", 100.0),
                            parameter("height", "mm", 2200.0),
                            parameter("center", "mm", 0.0)};
  library.push_back(gable_panel);

  HouseObjectType gable_band =
      type("gable_band", "Пояс фронтона", HouseObjectFamily::kFinish,
           HouseObjectPlacement::kFloorPlan, "roof", "gable_band");
  gable_band.parameters = {parameter("width", "mm", 5640.0),
                           parameter("depth", "mm", 120.0),
                           parameter("height", "mm", 80.0)};
  library.push_back(gable_band);

  HouseObjectType gable_infill =
      type("gable_infill", "Фронтон", HouseObjectFamily::kFinish,
           HouseObjectPlacement::kWall, "roof", "gable_infill");
  gable_infill.parameters = {parameter("width", "mm", 9000.0),
                             parameter("height", "mm", 2200.0),
                             parameter("sill", "mm", 3000.0)};
  library.push_back(gable_infill);

  HouseObjectType shed_infill =
      type("shed_infill", "Высокая стена крыши", HouseObjectFamily::kFinish,
           HouseObjectPlacement::kWall, "roof", "gable_infill");
  shed_infill.parameters = {parameter("width", "mm", 9000.0),
                            parameter("height", "mm", 1800.0),
                            parameter("sill", "mm", 3000.0)};
  library.push_back(shed_infill);

  HouseObjectType gable_segment_infill =
      type("gable_segment_infill", "Стеновой фронтон сегмента",
           HouseObjectFamily::kOther, HouseObjectPlacement::kWall, "roof",
           "gable_segment_infill");
  gable_segment_infill.parameters = {parameter("width", "mm", 9000.0),
                                     parameter("height", "mm", 2200.0),
                                     parameter("sill", "mm", 3000.0)};
  library.push_back(gable_segment_infill);

  HouseObjectType gable_segment_wall_x =
      type("gable_segment_wall_x", "Фронтон сегмента X",
           HouseObjectFamily::kOther, HouseObjectPlacement::kRoof, "roof",
           "gable_segment_wall_x");
  gable_segment_wall_x.parameters = {parameter("width", "mm", 9000.0),
                                     parameter("height", "mm", 2200.0),
                                     parameter("thickness", "mm", 100.0)};
  library.push_back(gable_segment_wall_x);

  HouseObjectType gable_segment_wall_y =
      type("gable_segment_wall_y", "Фронтон сегмента Y",
           HouseObjectFamily::kOther, HouseObjectPlacement::kRoof, "roof",
           "gable_segment_wall_y");
  gable_segment_wall_y.parameters = {parameter("width", "mm", 9000.0),
                                     parameter("height", "mm", 2200.0),
                                     parameter("thickness", "mm", 100.0)};
  library.push_back(gable_segment_wall_y);

  HouseObjectType gable_infill_flush =
      type("gable_infill_flush", "Фронтон заподлицо",
           HouseObjectFamily::kFinish, HouseObjectPlacement::kWall, "roof",
           "gable_infill_flush");
  gable_infill_flush.parameters = {parameter("width", "mm", 9000.0),
                                   parameter("height", "mm", 2200.0),
                                   parameter("sill", "mm", 3000.0)};
  library.push_back(gable_infill_flush);

  HouseObjectType shed_infill_flush =
      type("shed_infill_flush", "Высокая стена крыши заподлицо",
           HouseObjectFamily::kFinish, HouseObjectPlacement::kWall, "roof",
           "shed_infill_flush");
  shed_infill_flush.parameters = {parameter("width", "mm", 9000.0),
                                  parameter("height", "mm", 1800.0),
                                  parameter("sill", "mm", 3000.0)};
  library.push_back(shed_infill_flush);

  HouseObjectType roof_gable_x =
      type("roof_gable_x", "Двускатная кровля вдоль X",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "roof_gable_x");
  roof_gable_x.parameters = {parameter("width", "mm", 9000.0),
                             parameter("depth", "mm", 10000.0),
                             parameter("height", "mm", 2600.0),
                             parameter("overhang", "mm", 500.0),
                             parameter("thickness", "mm", 180.0)};
  library.push_back(roof_gable_x);

  HouseObjectType roof_gable_y =
      type("roof_gable_y", "Двускатная кровля вдоль Y",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "roof_gable_y");
  roof_gable_y.parameters = {parameter("width", "mm", 9000.0),
                             parameter("depth", "mm", 10000.0),
                             parameter("height", "mm", 2800.0),
                             parameter("overhang", "mm", 450.0),
                             parameter("thickness", "mm", 180.0)};
  library.push_back(roof_gable_y);

  HouseObjectType roof_trim_gable_y =
      type("roof_trim_gable_y", "Трим двускатной кровли",
           HouseObjectFamily::kFinish, HouseObjectPlacement::kRoof, "roof",
           "roof_trim_gable_y");
  roof_trim_gable_y.parameters = {parameter("width", "mm", 7000.0),
                                  parameter("depth", "mm", 9000.0),
                                  parameter("height", "mm", 4000.0),
                                  parameter("overhang", "mm", 500.0),
                                  parameter("thickness", "mm", 180.0),
                                  parameter("drop", "mm", 100.0),
                                  parameter("board", "mm", 60.0),
                                  parameter("protrusion", "mm", 20.0),
                                  parameter("soffit", "mm", 30.0)};
  library.push_back(roof_trim_gable_y);

  HouseObjectType roof_trim_gable_carport =
      type("roof_trim_gable_carport", "Трим двускатной кровли с навесом",
           HouseObjectFamily::kFinish, HouseObjectPlacement::kRoof, "roof",
           "roof_trim_gable_carport");
  roof_trim_gable_carport.parameters = {
      parameter("width", "mm", 5640.0), parameter("depth", "mm", 10000.0),
      parameter("height", "mm", 1500.0), parameter("overhang", "mm", 500.0),
      parameter("center", "mm", 0.0), parameter("thickness", "mm", 140.0),
      parameter("carport_width", "mm", 2300.0), parameter("drop", "mm", 60.0),
      parameter("board", "mm", 60.0), parameter("protrusion", "mm", 20.0),
      parameter("soffit", "mm", 30.0)};
  library.push_back(roof_trim_gable_carport);

  HouseObjectType roof_lean_to =
      type("roof_lean_to", "Односкатная кровля навеса",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "roof_lean_to");
  roof_lean_to.parameters = {parameter("width", "mm", 3350.0),
                             parameter("depth", "mm", 7000.0),
                             parameter("rise", "mm", 700.0),
                             parameter("overhang", "mm", 350.0),
                             parameter("thickness", "mm", 140.0)};
  library.push_back(roof_lean_to);

  HouseObjectType roof_lean_to_flip =
      type("roof_lean_to_flip", "Односкатная кровля зеркальная",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "roof_lean_to_flip");
  roof_lean_to_flip.parameters = {parameter("width", "mm", 3350.0),
                                  parameter("depth", "mm", 7000.0),
                                  parameter("rise", "mm", 700.0),
                                  parameter("overhang", "mm", 350.0),
                                  parameter("thickness", "mm", 140.0)};
  library.push_back(roof_lean_to_flip);

  HouseObjectType roof_lean_to_x_flip =
      type("roof_lean_to_x_flip", "Односкатная кровля X зеркальная",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "roof_lean_to_x_flip");
  roof_lean_to_x_flip.parameters = {parameter("width", "mm", 3350.0),
                                    parameter("depth", "mm", 7000.0),
                                    parameter("rise", "mm", 700.0),
                                    parameter("overhang", "mm", 350.0),
                                    parameter("thickness", "mm", 140.0)};
  library.push_back(roof_lean_to_x_flip);

  HouseObjectType roof_lean_to_x =
      type("roof_lean_to_x", "Односкатная кровля X",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "roof_lean_to");
  roof_lean_to_x.parameters = {parameter("width", "mm", 3350.0),
                               parameter("depth", "mm", 7000.0),
                               parameter("rise", "mm", 700.0),
                               parameter("overhang", "mm", 350.0),
                               parameter("thickness", "mm", 140.0)};
  library.push_back(roof_lean_to_x);

  HouseObjectType roof_trim_lean_to =
      type("roof_trim_lean_to", "Трим односкатной кровли",
           HouseObjectFamily::kFinish, HouseObjectPlacement::kRoof, "roof",
           "roof_trim_lean_to");
  roof_trim_lean_to.parameters = {parameter("width", "mm", 3350.0),
                                  parameter("depth", "mm", 7000.0),
                                  parameter("rise", "mm", 700.0),
                                  parameter("overhang", "mm", 350.0),
                                  parameter("thickness", "mm", 140.0),
                                  parameter("drop", "mm", 80.0),
                                  parameter("board", "mm", 50.0),
                                  parameter("protrusion", "mm", 15.0),
                                  parameter("soffit", "mm", 30.0)};
  library.push_back(roof_trim_lean_to);

  HouseObjectType side_roof_shed_right =
      type("side_roof_shed_right", "Кровля бокового крыльца справа",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "side_roof_shed_right");
  side_roof_shed_right.parameters = {parameter("width", "mm", 3350.0),
                                     parameter("depth", "mm", 7000.0),
                                     parameter("rise", "mm", 700.0),
                                     parameter("overhang", "mm", 350.0),
                                     parameter("thickness", "mm", 140.0)};
  library.push_back(side_roof_shed_right);

  HouseObjectType side_roof_shed_left =
      type("side_roof_shed_left", "Кровля бокового крыльца слева",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "roof_lean_to");
  side_roof_shed_left.parameters = {parameter("width", "mm", 3350.0),
                                    parameter("depth", "mm", 7000.0),
                                    parameter("rise", "mm", 700.0),
                                    parameter("overhang", "mm", 350.0),
                                    parameter("thickness", "mm", 140.0)};
  library.push_back(side_roof_shed_left);

  HouseObjectType dormer_window =
      type("dormer_window", "Окно слухового окна",
           HouseObjectFamily::kOpening, HouseObjectPlacement::kRoof, "window",
           "dormer_window");
  dormer_window.parameters = {parameter("width", "mm", 792.0),
                              parameter("height", "mm", 825.0),
                              parameter("depth", "mm", 80.0),
                              parameter("frame_width", "mm", 60.0),
                              parameter("bar_width", "mm", 60.0)};
  library.push_back(dormer_window);

  HouseObjectType dormer_glazing =
      type("dormer_glazing", "Стекло слухового окна",
           HouseObjectFamily::kOpening, HouseObjectPlacement::kRoof, "window",
           "dormer_glazing");
  dormer_glazing.parameters = {parameter("width", "mm", 792.0),
                               parameter("height", "mm", 825.0),
                               parameter("depth", "mm", 10.0)};
  library.push_back(dormer_glazing);

  HouseObjectType porch_roof_shed =
      type("porch_roof_shed", "Односкатная кровля крыльца по глубине",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "porch_roof_shed");
  porch_roof_shed.parameters = {parameter("width", "mm", 3350.0),
                                parameter("depth", "mm", 7000.0),
                                parameter("rise", "mm", 700.0),
                                parameter("overhang", "mm", 350.0),
                                parameter("thickness", "mm", 140.0)};
  library.push_back(porch_roof_shed);

  HouseObjectType porch_roof_trim_shed =
      type("porch_roof_trim_shed", "Трим односкатной кровли крыльца",
           HouseObjectFamily::kFinish, HouseObjectPlacement::kRoof, "roof",
           "porch_roof_trim_shed");
  porch_roof_trim_shed.parameters = {parameter("width", "mm", 3350.0),
                                     parameter("depth", "mm", 7000.0),
                                     parameter("rise", "mm", 700.0),
                                     parameter("overhang", "mm", 350.0),
                                     parameter("thickness", "mm", 140.0),
                                     parameter("drop", "mm", 80.0),
                                     parameter("board", "mm", 50.0),
                                     parameter("protrusion", "mm", 15.0),
                                     parameter("soffit", "mm", 30.0)};
  library.push_back(porch_roof_trim_shed);

  HouseObjectType roof_gable_carport =
      type("roof_gable_carport", "Двускатная кровля с навесом",
           HouseObjectFamily::kRoof, HouseObjectPlacement::kRoof, "roof",
           "roof_gable_carport");
  roof_gable_carport.parameters = {
      parameter("width", "mm", 5640.0), parameter("depth", "mm", 10000.0),
      parameter("height", "mm", 840.0), parameter("overhang", "mm", 350.0),
      parameter("center", "mm", 300.0), parameter("thickness", "mm", 180.0),
      parameter("carport_width", "mm", 3000.0)};
  library.push_back(roof_gable_carport);

  HouseObjectType carport_roof =
      type("carport_roof", "Навес", HouseObjectFamily::kRoof,
           HouseObjectPlacement::kRoof, "roof", "carport_roof");
  carport_roof.parameters = {parameter("width", "mm", 4500.0),
                             parameter("depth", "mm", 6000.0),
                             parameter("height", "mm", 600.0)};
  library.push_back(carport_roof);

  HouseObjectType porch = type("porch", "Крыльцо", HouseObjectFamily::kPorch,
                               HouseObjectPlacement::kFloorPlan, "porch",
                               "porch");
  porch.parameters = {parameter("width", "mm", 4500.0),
                      parameter("depth", "mm", 2500.0),
                      parameter("height", "mm", 3000.0)};
  library.push_back(porch);

  HouseObjectType porch_deck =
      type("porch_deck", "Площадка крыльца", HouseObjectFamily::kPorch,
           HouseObjectPlacement::kFloorPlan, "porch", "porch_deck");
  porch_deck.parameters = {parameter("width", "mm", 3800.0),
                           parameter("depth", "mm", 2400.0),
                           parameter("height", "mm", 500.0)};
  library.push_back(porch_deck);

  HouseObjectType step = type("step", "Ступень", HouseObjectFamily::kPorch,
                              HouseObjectPlacement::kFloorPlan, "step", "step");
  step.parameters = {parameter("width", "mm", 4500.0),
                     parameter("depth", "mm", 300.0)};
  library.push_back(step);

  HouseObjectType porch_step =
      type("porch_step", "Ступень крыльца", HouseObjectFamily::kPorch,
           HouseObjectPlacement::kFloorPlan, "step", "porch_step");
  porch_step.parameters = {parameter("width", "mm", 3800.0),
                           parameter("depth", "mm", 300.0),
                           parameter("height", "mm", 170.0)};
  library.push_back(porch_step);

  HouseObjectType railing = type("railing", "Перила", HouseObjectFamily::kPorch,
                                 HouseObjectPlacement::kFloorPlan, "railing",
                                 "railing");
  railing.parameters = {parameter("height", "mm", 1000.0)};
  library.push_back(railing);

  HouseObjectType porch_railing =
      type("porch_railing", "Перила крыльца", HouseObjectFamily::kPorch,
           HouseObjectPlacement::kFloorPlan, "railing", "porch_railing");
  porch_railing.parameters = {parameter("length", "mm", 2200.0),
                              parameter("height", "mm", 1000.0),
                              parameter("thickness", "mm", 100.0),
                              parameter("post_width", "mm", 100.0),
                              parameter("rail_height", "mm", 120.0)};
  library.push_back(porch_railing);

  HouseObjectType porch_railing_x =
      type("porch_railing_x", "Боковые перила крыльца",
           HouseObjectFamily::kPorch, HouseObjectPlacement::kFloorPlan,
           "railing", "porch_railing");
  porch_railing_x.parameters = {parameter("length", "mm", 2200.0),
                                parameter("height", "mm", 1000.0),
                                parameter("thickness", "mm", 100.0),
                                parameter("post_width", "mm", 100.0),
                                parameter("rail_height", "mm", 120.0)};
  library.push_back(porch_railing_x);

  HouseObjectType porch_column =
      type("porch_column", "Колонна крыльца", HouseObjectFamily::kColumn,
           HouseObjectPlacement::kFloorPlan, "column", "porch_column");
  porch_column.parameters = {parameter("width", "mm", 220.0),
                             parameter("depth", "mm", 220.0),
                             parameter("height", "mm", 2500.0)};
  library.push_back(porch_column);

  HouseObjectType paving =
      type("paving", "Отмостка", HouseObjectFamily::kStructure,
           HouseObjectPlacement::kFloorPlan, "plinth", "paving");
  paving.parameters = {parameter("width", "mm", 11400.0),
                       parameter("depth", "mm", 12900.0),
                       parameter("height", "mm", 80.0)};
  library.push_back(paving);

  HouseObjectType plinth =
      type("plinth", "Цоколь", HouseObjectFamily::kStructure,
           HouseObjectPlacement::kHouse, "plinth", "plinth");
  plinth.parameters = {parameter("height", "mm", 500.0),
                       parameter("thickness", "mm", 90.0)};
  library.push_back(plinth);

  HouseObjectType gutter = type("gutter", "Жёлоб", HouseObjectFamily::kDrainage,
                                HouseObjectPlacement::kRoof, "gutter", "gutter");
  gutter.parameters = {parameter("width", "mm", 140.0)};
  library.push_back(gutter);

  HouseObjectType downspout =
      type("downspout", "Водосточная труба", HouseObjectFamily::kDrainage,
           HouseObjectPlacement::kFacade, "downspout", "downspout");
  downspout.parameters = {parameter("diameter", "mm", 90.0)};
  library.push_back(downspout);

  HouseObjectType gutter_y =
      type("gutter_y", "Жёлоб вдоль Y", HouseObjectFamily::kDrainage,
           HouseObjectPlacement::kRoof, "gutter", "gutter");
  gutter_y.parameters = {parameter("width", "mm", 140.0)};
  library.push_back(gutter_y);

  HouseObjectType gutter_funnel =
      type("gutter_funnel", "Воронка водостока", HouseObjectFamily::kDrainage,
           HouseObjectPlacement::kRoof, "gutter", "gutter_funnel");
  gutter_funnel.parameters = {parameter("width", "mm", 300.0),
                              parameter("depth", "mm", 300.0),
                              parameter("height", "mm", 200.0)};
  library.push_back(gutter_funnel);

  HouseObjectType downspout_elbow =
      type("downspout_elbow", "Отвод водостока",
           HouseObjectFamily::kDrainage, HouseObjectPlacement::kFacade,
           "gutter", "downspout_elbow");
  downspout_elbow.parameters = {parameter("width", "mm", 300.0),
                                parameter("depth", "mm", 300.0),
                                parameter("height", "mm", 300.0)};
  library.push_back(downspout_elbow);

  HouseObjectType chimney =
      type("chimney", "Дымоход", HouseObjectFamily::kChimney,
           HouseObjectPlacement::kRoof, "chimney", "chimney");
  chimney.parameters = {parameter("width", "mm", 500.0),
                        parameter("depth", "mm", 500.0),
                        parameter("height", "mm", 800.0)};
  library.push_back(chimney);

  HouseObjectType chimney_cap =
      type("chimney_cap", "Колпак дымохода", HouseObjectFamily::kChimney,
           HouseObjectPlacement::kRoof, "chimney", "chimney_cap");
  chimney_cap.parameters = {parameter("width", "mm", 700.0),
                            parameter("depth", "mm", 700.0),
                            parameter("height", "mm", 200.0)};
  library.push_back(chimney_cap);

  for (const auto& finish :
       {std::pair<const char*, const char*>("facade_panels", "Фасад: панели"),
        std::pair<const char*, const char*>("facade_plaster",
                                             "Фасад: штукатурка"),
        std::pair<const char*, const char*>("facade_brick", "Фасад: кирпич"),
        std::pair<const char*, const char*>("facade_stone", "Фасад: камень"),
        std::pair<const char*, const char*>("facade_wood", "Фасад: дерево")}) {
    HouseObjectType finish_type =
        type(finish.first, finish.second, HouseObjectFamily::kFinish,
             HouseObjectPlacement::kFacade, "finish", "wall_finish");
    finish_type.parameters = {parameter("thickness", "mm", 300.0),
                              parameter("module", "mm", 1200.0)};
    library.push_back(finish_type);
  }

  HouseObjectType script_object =
      type("script_object", "Скриптовый объект", HouseObjectFamily::kOther,
           HouseObjectPlacement::kFloorPlan, "column", "script");
  script_object.parameters = {parameter("width", "mm", 1000.0),
                              parameter("depth", "mm", 1000.0),
                              parameter("height", "mm", 1000.0)};
  library.push_back(script_object);
  HouseObjectType script_wall_object =
      type("script_wall_object", "Скриптовый объект на стене",
           HouseObjectFamily::kOther, HouseObjectPlacement::kWall, "column",
           "script");
  script_wall_object.parameters = {parameter("width", "mm", 1000.0),
                                   parameter("depth", "mm", 100.0),
                                   parameter("height", "mm", 1000.0)};
  library.push_back(script_wall_object);

  for (HouseObjectType& type : library) {
    type.source = "house-objects/" + type.id + ".sketchcad";
  }
  return library;
}

}  // namespace

const std::vector<HouseObjectType>& house_object_library() {
  static const std::vector<HouseObjectType> library = make_library();
  return library;
}

const HouseObjectType* find_house_object_type(std::string_view id) {
  if (id.empty()) return nullptr;
  for (const HouseObjectType& type : house_object_library()) {
    if (type.id == id) return &type;
  }
  return nullptr;
}

bool valid_house_plan_object(const HousePlanObject& object) {
  if (object.type_id.empty()) return false;
  const HouseObjectType* type = find_house_object_type(object.type_id);
  if (!type) return false;
  if (!std::isfinite(object.offset) || !std::isfinite(object.width) ||
      !std::isfinite(object.height) || !std::isfinite(object.sill) ||
      !std::isfinite(object.x) || !std::isfinite(object.y) ||
      !std::isfinite(object.depth) || object.width <= 0.0 ||
      object.height <= 0.0)
    return false;
  if (object.label.size() > 200 ||
      object.parameter_overrides.size() > 128)
    return false;
  const bool is_script_object =
      object.type_id == "script_object" ||
      object.type_id == "script_wall_object" ||
      object.type_id == "gable_segment_infill";
  if (is_script_object) {
    if (object.script.empty() || object.script.size() > 262144) return false;
  } else if (!object.script.empty()) {
    return false;
  }
  for (const auto& [name, expression] : object.parameter_overrides) {
    if (name.empty() || name.size() > 64 || expression.empty() ||
        expression.size() > 256)
      return false;
  }
  if (type->placement == HouseObjectPlacement::kWall) {
    if (object.wall < 0 || object.offset < 0.0 || object.sill < 0.0)
      return false;
    return true;
  }
  if (type->placement == HouseObjectPlacement::kFloorPlan ||
      type->placement == HouseObjectPlacement::kRoof ||
      type->placement == HouseObjectPlacement::kFacade ||
      type->placement == HouseObjectPlacement::kHouse) {
    if (object.wall != -1 || object.depth <= 0.0) return false;
    return true;
  }
  return false;
}

bool valid_house_object_type(const HouseObjectType& type) {
  if (type.id.empty() || type.title.empty() || type.symbol.empty() ||
      type.builder.empty() || type.source.empty() ||
      type.source.size() < 10 ||
      type.source.compare(type.source.size() - 10, 10, ".sketchcad") != 0)
    return false;
  std::set<std::string> parameter_ids;
  for (const HouseObjectParameter& parameter : type.parameters) {
    if (parameter.id.empty() || parameter.unit.empty() ||
        !std::isfinite(parameter.default_value) ||
        !std::isfinite(parameter.min_value) ||
        parameter.default_value < parameter.min_value ||
        !parameter_ids.insert(parameter.id).second)
      return false;
  }
  return true;
}

}  // namespace sketchcad
