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
       "printed speaker enclosure split for a 220 mm bed, with internal flanges, insert holes, a port and a baffle with driver and mounting holes",
       {"speaker", "колонк", "корпус", "enclosure", "динамик", "baffle", "баффл",
        "port", "порт", "печат", "printed", "flange", "футорк", "динамик"},
       {{"script_import", R"json({"script": "w=160; h=120; d=200; wall=6; fl=8; ft=10; front=12; ins=4.2; ih=8;\ndrv=90; cb=104; cbd=3; sd=96; ps=30; pw=2; pm=18;\nmodule sec1() {\n difference() {\n  union() {\n   difference() {\n    cube([w,h,d/2]);\n    translate([wall,wall,wall]) cube([w-2*wall,h-2*wall,d/2-wall+1]);\n    translate([front,front,-1]) cube([w-2*front,h-2*front,front+1]);\n   }\n   translate([wall,wall,d/2-ft]) difference() {\n    cube([w-2*wall,h-2*wall,ft]);\n    translate([fl,fl,-1]) cube([w-2*wall-2*fl,h-2*wall-2*fl,ft+2]);\n   }\n  }\n  for (x=[front/2,w/2,w-front/2]) for (y=[front/2,h-front/2])\n   translate([x,y,-1]) cylinder(h=ih+1,d=ins);\n  for (y=[h/2]) for (x=[front/2,w-front/2])\n   translate([x,y,-1]) cylinder(h=ih+1,d=ins);\n  for (x=[wall+fl/2,w-wall-fl/2]) for (y=[wall+fl/2,h-wall-fl/2])\n   translate([x,y,d/2-ih]) cylinder(h=ih+1,d=ins);\n }\n}\nmodule sec2() {\n difference() {\n  union() {\n   difference() {\n    cube([w,h,d/2]);\n    translate([wall,wall,wall]) cube([w-2*wall,h-2*wall,d/2-wall+1]);\n   }\n   translate([wall,wall,d/2-ft]) difference() {\n    cube([w-2*wall,h-2*wall,ft]);\n    translate([fl,fl,-1]) cube([w-2*wall-2*fl,h-2*wall-2*fl,ft+2]);\n   }\n  }\n  for (x=[wall+fl/2,w-wall-fl/2]) for (y=[wall+fl/2,h-wall-fl/2])\n   translate([x,y,d/2-ft-1]) cylinder(h=ft+2,d=ins);\n  translate([wall+pm,wall+pm,-1]) cylinder(h=wall+2,d=ps+0.3);\n  translate([w-wall-pm,w-wall-pm,-1]) cylinder(h=wall+2,d=10);\n }\n}\nmodule baffle() {\n difference() {\n  cube([w,w,wall]);\n  translate([w/2,w/2,-1]) cylinder(h=wall+2,d=drv);\n  translate([w/2,w/2,wall-cbd]) cylinder(h=cbd+1,d=cb);\n  for (x=[w/2-sd/2,w/2+sd/2]) for (y=[w/2-sd/2,w/2+sd/2])\n   translate([x,y,-1]) cylinder(h=wall+2,d=ins);\n  for (x=[front/2,w/2,w-front/2]) for (y=[front/2,w-front/2])\n   translate([x,y,-1]) cylinder(h=wall+2,d=ins);\n  for (y=[w/2]) for (x=[front/2,w-front/2])\n   translate([x,y,-1]) cylinder(h=wall+2,d=ins);\n }\n}\nmodule port() {\n difference() {\n  union() { cylinder(h=60,d=ps); cylinder(h=2,d=ps+6); }\n  translate([0,0,-1]) cylinder(h=62,d=ps-2*pw);\n }\n}\nsec1(); translate([w+20,0,0]) sec2(); translate([2*(w+20),0,0]) baffle(); translate([3*(w+20),0,0]) port();\n", "all": true, "count": 4})json"}}},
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
