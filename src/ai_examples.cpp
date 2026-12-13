#include "sketchcad/ai_examples.h"

#include <algorithm>
#include <cctype>
#include <string>

namespace sketchcad {
namespace {

std::string lowercase(std::string_view value) {
  std::string result(value);
  for (std::size_t i = 0; i < result.size(); ++i) {
    const auto first = static_cast<unsigned char>(result[i]);
    if (first == 0xD0 && i + 1 < result.size()) {
      const auto second = static_cast<unsigned char>(result[i + 1]);
      if (second >= 0x90 && second <= 0x9F) {
        result[i + 1] = static_cast<char>(second + 0x20);  // А..П -> а..п
        ++i;
        continue;
      }
      if (second >= 0xA0 && second <= 0xAF) {
        result[i] = static_cast<char>(0xD1);
        result[i + 1] = static_cast<char>(second - 0x20);  // Р..Я -> р..я
        ++i;
        continue;
      }
      if (second == 0x81) {
        result[i] = static_cast<char>(0xD1);
        result[i + 1] = static_cast<char>(0x91);  // Ё -> ё
        ++i;
        continue;
      }
    }
    if (first < 0x80 && std::isupper(first))
      result[i] = static_cast<char>(std::tolower(first));
  }
  return result;
}

}  // namespace

const std::vector<AiExample>& ai_examples() {
  static const std::vector<AiExample> examples = {
      {"plate",
       "60 x 40 x 16 mm plate with a centered 12 mm through hole",
       {"plate", "пластина", "плита", "отверстие", "hole", "отверстия"},
       {{"sketch_create", R"({"name":"S1","plane":"xy"})"},
        {"sketch_rectangle",
         R"({"sketch":"S1","x":-30,"y":-20,"width":60,"height":40})"},
        {"feature_extrude", R"({"sketch":"S1","height":16,"name":"B1"})"},
        {"sketch_create_on_body",
         R"({"name":"S2","body":"B1","face":"top"})"},
        {"sketch_circle", R"({"sketch":"S2","x":0,"y":0,"radius":6})"},
        {"feature_cut_through", R"({"sketch":"S2","name":"C1"})"}}},
      {"rounded cube",
       "30 mm cube with R3 all-edge fillet and a 12 mm side hole",
       {"cube", "куб", "rounded", "скругл", "fillet", "фаска", "кубик"},
       {{"sketch_create", R"({"name":"S1","plane":"xy"})"},
        {"sketch_rectangle",
         R"({"sketch":"S1","x":-15,"y":-15,"width":30,"height":30})"},
        {"feature_extrude", R"({"sketch":"S1","height":30,"name":"B1"})"},
        {"feature_fillet_all", R"({"radius":3,"name":"F1"})"},
        {"sketch_create_on_body",
         R"({"name":"S2","body":"F1","face":"right"})"},
        {"sketch_circle", R"({"sketch":"S2","x":0,"y":0,"radius":6})"},
        {"feature_cut_through", R"({"sketch":"S2","name":"C1"})"}}},
      {"flat keychain",
       "flat keychain or sign from a reference photo",
       {"keychain", "брелок", "ключница", "контур", "trace", "трассиров",
        "фото", "плоск", "sign", "знак"},
       {{"sketch_create", R"({"name":"S1","plane":"xy"})"},
        {"sketch_trace", R"({"sketch":"S1","width":45})"},
        {"feature_extrude", R"({"sketch":"S1","height":4,"name":"B1"})"}}},
      {"parametric plate",
       "Parametric 60 x 40 mm plate whose height is twice the named parameter h",
       {"parametric", "parameter", "parameters", "formula", "adjustable",
        "параметр", "параметрическая", "формула"},
       {{"set_parameter", R"({"name":"h","expression":"8"})"},
        {"sketch_create", R"({"name":"S1","plane":"xy"})"},
        {"sketch_rectangle",
         R"({"sketch":"S1","x":-30,"y":-20,"width":60,"height":40})"},
        {"feature_extrude", R"({"sketch":"S1","height":"h*2","name":"B1"})"}}},
      {"toy animal",
       "stylized 35 mm animal toy from primitives",
       {"toy", "игрушка", "animal", "животное", "зверь", "фигурка"},
       {{"solid_primitive",
         R"({"shape":"ellipsoid","x":0,"y":0,"z":20,"rx":14,"ry":11,"rz":13})"},
        {"solid_primitive",
         R"({"shape":"ellipsoid","x":0,"y":-11,"z":22,"rx":8,"ry":7,"rz":9})"},
        {"solid_primitive",
         R"({"shape":"ellipsoid","x":-12,"y":-8,"z":27,"rx":5,"ry":3,"rz":4})"},
        {"solid_primitive",
         R"({"shape":"ellipsoid","x":12,"y":-8,"z":27,"rx":5,"ry":3,"rz":4})"},
        {"solid_primitive",
         R"({"shape":"cylinder","x":-5,"y":-4,"z":0,"radius":2.2,"height":9})"},
        {"solid_primitive",
         R"({"shape":"cylinder","x":5,"y":-4,"z":0,"radius":2.2,"height":9})"},
        {"solid_primitive",
         R"({"shape":"cylinder","x":-5,"y":4,"z":0,"radius":2.2,"height":9})"},
        {"solid_primitive",
         R"({"shape":"cylinder","x":5,"y":4,"z":0,"radius":2.2,"height":9})"},
        {"solid_primitive",
         R"({"shape":"torus","x":0,"y":0,"z":33,"major_radius":4,"minor_radius":1.2,"axis":"y"})"}}},
      {"sheep keychain",
       "40 mm sheep keychain: fluffy ball body, flat head mask on the front, "
       "ears at the head sides, four short legs, ring on top and a small tail",
       {"sheep", "баран", "овца", "wool", "шерсть", "ягнёнок", "барашек"},
       {{"solid_primitive",
         R"({"shape":"ellipsoid","x":0,"y":0,"z":20,"rx":13,"ry":12,"rz":13})"},
        {"solid_primitive",
         R"({"shape":"ellipsoid","x":0,"y":-13.5,"z":23,"rx":7,"ry":4,"rz":7})"},
        {"solid_primitive",
         R"({"shape":"ellipsoid","x":-8,"y":-13,"z":27,"rx":4.5,"ry":2.5,"rz":3,"rot_y":-15})"},
        {"solid_mirror", R"({"axis":"x"})"},
        {"solid_primitive",
         R"({"shape":"cylinder","x":-4.5,"y":-3.5,"z":0,"radius":2.4,"height":8})"},
        {"solid_pattern",
         R"({"count_x":2,"count_y":2,"step_x":9,"step_y":7})"},
        {"solid_primitive",
         R"({"shape":"cylinder","x":0,"y":-2,"z":31,"radius":1.6,"height":5})"},
        {"solid_primitive",
         R"({"shape":"torus","x":0,"y":-2,"z":36,"major_radius":3.6,"minor_radius":1,"axis":"y"})"},
        {"solid_primitive",
         R"({"shape":"ellipsoid","x":0,"y":11,"z":19,"rx":3,"ry":2.5,"rz":3})"},
        {"solid_primitive",
         R"({"shape":"wool","x":0,"y":0,"z":20,"rx":13,"ry":12,"rz":13,"bump_radius":2.0,"rings":6,"segments":9})"}}},
      {"printed enclosure",
       "210 x 300 x 210 mm printed speaker enclosure split into two sections for a 220 mm bed, with 12 mm walls, M4 12x6 insert holes, internal 20 mm flanges, recessed M4 bolt heads, a centered round 75 mm terminal seat with a boss, a corner port seat, and a baffle with the driver cutout",
       {"speaker", "колонк", "корпус", "enclosure", "динамик", "baffle", "баффл",
        "port", "порт", "печат", "printed", "flange", "футорк", "колонка", "терминал"},
       {{"script_import", R"json({"script": "// ============================================================\n// Корпус колонки DL Audio Anaconda 165 Coax, handoff v3.0\n// Печатная ориентация: секции открытой стороной вверх,\n// баффл плашмя, порты вертикально. Все размеры в мм.\n// ============================================================\n\nepsilon = 0.1;\nover = 1;                 // запас для булевых вычитаний\n\nouter = 210;              // X: ширина, Y: высота\nsec_d = 150;              // Z: глубина одной секции\nwall = 12;                // толщина стенки\ninner = outer - 2*wall;   // 186\n\nflange_w = 20;            // ширина внутренних полок\nflange_t = 15;            // толщина полок на стыке\nfront_frame = 20;         // рамка под баффл (8 футорок по периметру)\nfront_open = outer - 2*front_frame; // 170\n\ninsert_d = 5.9;           // отверстие под футорку M4 12x6 (PETG, тест!)\ninsert_h = 12;            // глубина футорки (длина 12 мм)\nbolt_d = 4.5;             // винт M4 сквозь ответный фланец\nhead_d = 8.2;             // углубление под головку M4 (внутр. шестигранник)\nhead_h = 4.2;             // глубина углубления под головку\n\nport_d = 37;\nport_clearance = 0.3;     // свободная посадка порта в отверстие\nport_wall = 2;\nport_seat_d = 45.5;       // посадочное гнездо под буртик порта Ø45\nport_seat_depth = 3;\nport_margin = 35;         // центр порта от внутренней стенки\nport_cx = wall + port_margin;        // 47\nport_cy = wall + port_margin;\nterm_cx = outer/2;                   // терминал по центру задней стенки\nterm_cy = outer/2;\nterm_seat_d = 76;         // гнездо под круглый терминал 1-727G (корпус 75)\nterm_seat_depth = 2.5;    // глубина утопления\nterm_wire_d = 49;         // вырез под корпус терминала (TME CC-215: 49 мм)\nterm_pitch = 44;          // квадрат 4 винтов (TME CC-215: 44 x 44)\nterm_insert_h = 12;       // футорка 12x6\nterm_boss_h = 5;          // внутренний бобышка под длинную футорку\n\ndriver_d = 147;\nflange_d = 166;           // корзина Ø165 + 0.5 мм зазор на сторону\nflange_depth = 4;\nscrew_dist = 156;         // квадрат винтов динамика\ndriver_screw_d = 4.5;\nperimeter_hole = 15;      // отверстия баффла/передней рамки\n\n// ------------------------------------------------------------\n// Секция 1: передняя. Спереди рамка под баффл, сзади стык.\n// ------------------------------------------------------------\nmodule section1() {\n    difference() {\n        union() {\n            difference() {\n                cube([outer, outer, sec_d]);\n                // внутренняя полость, открытая сверху (стык)\n                translate([wall, wall, wall])\n                    cube([inner, inner, sec_d - wall + over]);\n                // окно под динамик в передней рамке\n                translate([front_frame, front_frame, -over])\n                    cube([front_open, front_open, front_frame + 2*over]);\n            }\n            // полка на стыке: снаружи 186, окно 146, глубина 15\n            translate([wall, wall, sec_d - flange_t])\n                difference() {\n                    cube([inner, inner, flange_t]);\n                    translate([flange_w, flange_w, -over])\n                        cube([inner - 2*flange_w, inner - 2*flange_w,\n                              flange_t + 2*over]);\n                }\n        }\n        // 8 отверстий под футорки баффла (в передней рамке):\n        // 3 сверху + 3 снизу + 2 по бокам\n        for (x = [perimeter_hole, outer/2, outer - perimeter_hole])\n            for (y = [perimeter_hole, outer - perimeter_hole])\n                translate([x, y, -over])\n                    cylinder(h = insert_h + over, d = insert_d, $fn = 32);\n        for (y = [outer/2])\n            for (x = [perimeter_hole, outer - perimeter_hole])\n                translate([x, y, -over])\n                    cylinder(h = insert_h + over, d = insert_d, $fn = 32);\n        // 4 сквозных отверстия M4 в полке стыка + углубление под головку.\n        // Болт вставляется из секции 1 (доступ через переднее окно) в\n        // футорки секции 2; головка утоплена в полку.\n        for (x = [front_frame + 5, outer - front_frame - 5])\n            for (y = [front_frame + 5, outer - front_frame - 5]) {\n                translate([x, y, sec_d - flange_t - over])\n                    cylinder(h = flange_t + 2*over, d = bolt_d, $fn = 32);\n                translate([x, y, sec_d - flange_t])\n                    cylinder(h = head_h + over, d = head_d, $fn = 32);\n            }\n    }\n}\n\n// ------------------------------------------------------------\n// Секция 2: задняя. Задняя стенка с портом и терминалом.\n// В сборке поворачивается на 180° вокруг Y (z -> 300 - z) и ставится\n// за секцией 1: стык на z=150, задняя стенка на z=288..300.\n// ------------------------------------------------------------\nmodule section2() {\n    difference() {\n        union() {\n            difference() {\n                cube([outer, outer, sec_d]);\n                // полость, открытая сверху (стык); сзади остаётся стенка 12\n                translate([wall, wall, wall])\n                    cube([inner, inner, sec_d - wall + over]);\n            }\n            // полка на стыке\n            translate([wall, wall, sec_d - flange_t])\n                difference() {\n                    cube([inner, inner, flange_t]);\n                    translate([flange_w, flange_w, -over])\n                        cube([inner - 2*flange_w, inner - 2*flange_w,\n                              flange_t + 2*over]);\n                }\n        }\n        // посадочное гнездо под буртик порта (заподлицо с задней стенкой)\n        translate([port_cx, port_cy, -over])\n            cylinder(h = port_seat_depth + over, d = port_seat_d, $fn = 64);\n        // отверстие порта в задней стенке (левый нижний угол)\n        translate([port_cx, port_cy, -over])\n            cylinder(h = wall + 2*over, d = port_d + port_clearance, $fn = 64);\n        // круглое посадочное гнездо терминала 1-727G: Ø76 x 2.5\n        translate([term_cx, term_cy, -over])\n            cylinder(h = term_seat_depth + over, d = term_seat_d, $fn = 64);\n        // внутренний бобышка под футорки 12 мм (стенка 12 + 5)\n        translate([term_cx, term_cy, wall])\n            difference() {\n                cylinder(h = term_boss_h, d = term_seat_d, $fn = 64);\n                translate([0, 0, -over])\n                    cylinder(h = term_boss_h + 2*over, d = term_wire_d,\n                             $fn = 64);\n            }\n        // отверстие под провода\n        translate([term_cx, term_cy, -over])\n            cylinder(h = wall + 2*over, d = term_wire_d, $fn = 64);\n        // 4 футорки M4 по квадрату term_pitch (винты терминала)\n        for (dx = [-term_pitch/2, term_pitch/2])\n            for (dy = [-term_pitch/2, term_pitch/2])\n                translate([term_cx + dx, term_cy + dy, term_seat_depth])\n                    cylinder(h = term_insert_h + over, d = insert_d, $fn = 32);\n        // 4 футорки M4 в полке стыка (открыты со стороны стыка)\n        for (x = [front_frame + 5, outer - front_frame - 5])\n            for (y = [front_frame + 5, outer - front_frame - 5])\n                translate([x, y, sec_d - insert_h])\n                    cylinder(h = insert_h + over, d = insert_d, $fn = 32);\n    }\n}\n\n// ------------------------------------------------------------\n// Баффл 210 x 210 x 12, печать плашмя. Наружная сторона — сверху.\n// ------------------------------------------------------------\nmodule baffle() {\n    difference() {\n        cube([outer, outer, wall]);\n        // сквозной вырез под динамик\n        translate([outer/2, outer/2, -over])\n            cylinder(h = wall + 2*over, d = driver_d, $fn = 128);\n        // зенковка корзины снаружи (сверху)\n        translate([outer/2, outer/2, wall - flange_depth])\n            cylinder(h = flange_depth + over, d = flange_d, $fn = 128);\n        // 4 винта динамика, квадрат 156: сквозные + углубление под головку\n        for (x = [outer/2 - screw_dist/2, outer/2 + screw_dist/2])\n            for (y = [outer/2 - screw_dist/2, outer/2 + screw_dist/2]) {\n                translate([x, y, -over])\n                    cylinder(h = wall + 2*over, d = driver_screw_d, $fn = 32);\n                translate([x, y, wall - head_h])\n                    cylinder(h = head_h + over, d = head_d, $fn = 32);\n            }\n        // 8 отверстий крепления баффла к секции 1: сквозные + головка\n        for (x = [perimeter_hole, outer/2, outer - perimeter_hole])\n            for (y = [perimeter_hole, outer - perimeter_hole]) {\n                translate([x, y, -over])\n                    cylinder(h = wall + 2*over, d = bolt_d, $fn = 32);\n                translate([x, y, wall - head_h])\n                    cylinder(h = head_h + over, d = head_d, $fn = 32);\n            }\n        for (y = [outer/2])\n            for (x = [perimeter_hole, outer - perimeter_hole]) {\n                translate([x, y, -over])\n                    cylinder(h = wall + 2*over, d = bolt_d, $fn = 32);\n                translate([x, y, wall - head_h])\n                    cylinder(h = head_h + over, d = head_d, $fn = 32);\n            }\n    }\n}\n\n// ------------------------------------------------------------\n// Съёмный порт фазоинвертора: Ø37, стенка 2, буртик Ø45 x 3.\n// ------------------------------------------------------------\nport_len = 120;\nmodule port_tube() {\n    difference() {\n        union() {\n            cylinder(h = port_len, d = port_d, $fn = 64);\n            cylinder(h = 3, d = 45, $fn = 64);\n        }\n        translate([0, 0, -over])\n            cylinder(h = port_len + 2*over, d = port_d - 2*port_wall, $fn = 64);\n    }\n}\n\n// ------------------------------------------------------------\n// Печатная раскладка: детали в ряд, без пересечений.\n// Для печати каждая деталь экспортируется отдельно.\n// ------------------------------------------------------------\nsection1();\ntranslate([outer + 30, 0, 0]) section2();\ntranslate([2*(outer + 30), 0, 0]) baffle();\nport_len = 110;\ntranslate([3*(outer + 30), 0, 0]) port_tube();\nport_len = 120;\ntranslate([3*(outer + 30) + 55, 0, 0]) port_tube();\nport_len = 135;\ntranslate([3*(outer + 30) + 110, 0, 0]) port_tube();\n", "all": true, "count": 6})json"}}},
  };
  return examples;
}

std::vector<const AiExample*> select_ai_examples(std::string_view goal,
                                                 std::size_t limit) {
  const std::string text = lowercase(goal);
  struct Scored {
    const AiExample* example;
    std::size_t score;
  };
  std::vector<Scored> scored;
  for (const auto& example : ai_examples()) {
    std::size_t score = 0;
    for (const auto& tag : example.tags) {
      if (text.find(lowercase(tag)) != std::string::npos) score += tag.size();
    }
    if (score > 0) scored.push_back({&example, score});
  }
  std::sort(scored.begin(), scored.end(),
            [](const Scored& a, const Scored& b) {
              return a.score > b.score;
            });
  std::vector<const AiExample*> result;
  for (const auto& item : scored) {
    if (result.size() >= limit) break;
    result.push_back(item.example);
  }
  return result;
}

std::string format_ai_examples(const std::vector<const AiExample*>& examples) {
  if (examples.empty()) return {};
  std::string result =
      "\nFew-shot examples retrieved for this request. Use their tool order "
      "and strategy, but adapt dimensions, coordinates and feature choices to "
      "the actual goal; never copy the example verbatim unless the goal "
      "describes the same object.\n";
  for (const auto* example : examples) {
    result += "\nExample: " + example->name + "\nGoal: " + example->goal +
              "\nCalls:\n";
    for (std::size_t i = 0; i < example->calls.size(); ++i) {
      result += "  " + std::to_string(i + 1) + ". " + example->calls[i].first +
                " " + example->calls[i].second + "\n";
    }
  }
  return result;
}

}  // namespace sketchcad
