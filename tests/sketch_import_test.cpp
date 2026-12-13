#include "sketchcad/sketch_import.h"

#include <gtest/gtest.h>

#include <cmath>

namespace sketchcad {
namespace {

const char* kDxf = R"(0
SECTION
2
ENTITIES
0
CIRCLE
10
10
20
20
40
5
0
LINE
10
0
20
0
11
30
21
0
0
LWPOLYLINE
90
4
70
1
10
0
20
0
10
10
20
0
10
10
20
10
10
0
20
10
0
ENDSEC
0
EOF
)";

TEST(SketchImport, DxfReadsCircleLineAndPolyline) {
  const auto result = import_dxf(kDxf);
  ASSERT_TRUE(std::holds_alternative<Sketch>(result))
      << std::get<std::string>(result);
  const auto& sketch = std::get<Sketch>(result);
  EXPECT_EQ(sketch.entities().size(), std::size_t(13));
}

TEST(SketchImport, DxfAppliesScale) {
  const std::string dxf = R"(0
SECTION
2
ENTITIES
0
CIRCLE
10
10
20
0
40
5
0
ENDSEC
0
EOF
)";
  const auto result = import_dxf(dxf, ImportOptions{2.0, false});
  ASSERT_TRUE(std::holds_alternative<Sketch>(result));
  const auto& sketch = std::get<Sketch>(result);
  bool found = false;
  for (const auto& [id, entity] : sketch.entities()) {
    (void)id;
    if (const auto* circle = std::get_if<SketchCircle>(&entity)) {
      EXPECT_NEAR(circle->radius, 10.0, 1e-9);
      found = true;
    }
  }
  EXPECT_TRUE(found);
}

TEST(SketchImport, SvgReadsPathAndCircle) {
  const std::string svg = R"(<svg xmlns="http://www.w3.org/2000/svg">
<path d="M 0 0 L 10 0 L 10 10 Z"/>
<circle cx="20" cy="20" r="5"/>
</svg>)";
  const auto result = import_svg(svg);
  ASSERT_TRUE(std::holds_alternative<Sketch>(result))
      << std::get<std::string>(result);
  const auto& sketch = std::get<Sketch>(result);
  EXPECT_GE(sketch.entities().size(), std::size_t(5));
}

TEST(SketchImport, RejectsGarbage) {
  EXPECT_TRUE(std::holds_alternative<std::string>(import_dxf("not a dxf")));
  EXPECT_TRUE(std::holds_alternative<std::string>(import_svg("<svg>")));
}


TEST(SketchImport, AppendMergesEntities) {
  Sketch target;
  const auto target_point = target.create_point({0, 0});
  ASSERT_TRUE(target_point);
  ASSERT_TRUE(target.create_circle(*target_point, 2));
  Sketch source;
  const auto source_point = source.create_point({10, 0});
  ASSERT_TRUE(source_point);
  ASSERT_TRUE(source.create_circle(*source_point, 3));
  ASSERT_TRUE(append_sketch(target, source));
  EXPECT_EQ(target.entities().size(), std::size_t(4));
}
}  // namespace
}  // namespace sketchcad
