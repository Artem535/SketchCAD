#include "sketchcad/sketch_import.h"

#include <gtest/gtest.h>

#include <cmath>
#include <variant>

#include "sketchcad/sketch_profile.h"
#include "sketchcad/sketch_view.h"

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


const ImportedRegion* region_with(const std::vector<ImportedRegion>& regions,
                                  const std::string& color) {
  for (const auto& region : regions)
    if (region.color == color) return &region;
  return nullptr;
}

TEST(SketchImport, SvgCurvesBecomeSplines) {
  const std::string svg = R"SVG(<svg xmlns="http://www.w3.org/2000/svg">
<path d="M 0 0 C 0 10 10 10 10 0 Q 15 -10 20 0 L 20 10 L 0 10 Z"/>
</svg>)SVG";
  const auto result = import_svg(svg);
  ASSERT_TRUE(std::holds_alternative<Sketch>(result))
      << std::get<std::string>(result);
  const auto& sketch = std::get<Sketch>(result);
  int splines = 0;
  int lines = 0;
  for (const auto& [id, entity] : sketch.entities()) {
    (void)id;
    if (std::get_if<SketchSpline>(&entity)) ++splines;
    if (std::get_if<SketchLine>(&entity)) ++lines;
  }
  EXPECT_EQ(splines, 2);
  EXPECT_EQ(lines, 3);
  EXPECT_TRUE(analyze_profiles(sketch).ready_for_extrude());
}

TEST(SketchImport, SvgRegionsKeepCurves) {
  const std::string svg = R"SVG(<svg xmlns="http://www.w3.org/2000/svg">
<path fill="#FF0000" d="M 0 0 C 0 10 10 10 10 0 L 0 0 Z"/>
</svg>)SVG";
  const auto result = import_svg_regions(svg);
  ASSERT_TRUE(std::holds_alternative<std::vector<ImportedRegion>>(result))
      << std::get<std::string>(result);
  const auto& regions = std::get<std::vector<ImportedRegion>>(result);
  ASSERT_EQ(regions.size(), std::size_t(1));
  EXPECT_EQ(regions.front().color, "#ff0000");
  int splines = 0;
  for (const auto& [id, entity] : regions.front().sketch.entities()) {
    (void)id;
    if (std::get_if<SketchSpline>(&entity)) ++splines;
  }
  EXPECT_GE(splines, 1);
}

TEST(SketchImport, SvgRegionsSplitByFillAndSkipNone) {
  const std::string svg = R"SVG(<svg xmlns="http://www.w3.org/2000/svg">
<g fill="#FF0000">
  <path d="M 0 0 L 10 0 L 10 10 L 0 10 Z"/>
  <path style="fill:#0000FF" d="M 50 0 L 60 0 L 60 10 L 50 10 Z"/>
</g>
<g fill="#00FF00"><circle cx="80" cy="80" r="5"/></g>
<path fill="none" d="M 0 50 L 10 50 L 10 60 Z"/>
<defs><path fill="#123456" d="M 0 0 L 1 0 L 1 1 Z"/></defs>
<clipPath id="clip"><rect fill="#654321" x="0" y="0" width="2" height="2"/></clipPath>
</svg>)SVG";
  const auto result = import_svg_regions(svg);
  ASSERT_TRUE(std::holds_alternative<std::vector<ImportedRegion>>(result))
      << std::get<std::string>(result);
  const auto& regions = std::get<std::vector<ImportedRegion>>(result);
  ASSERT_EQ(regions.size(), std::size_t(3));
  EXPECT_EQ(regions[0].color, "#ff0000");
  EXPECT_EQ(regions[1].color, "#0000ff");
  EXPECT_EQ(regions[2].color, "#00ff00");
  const auto red = region_with(regions, "#ff0000");
  const auto blue = region_with(regions, "#0000ff");
  const auto green = region_with(regions, "#00ff00");
  ASSERT_TRUE(red && blue && green);
  EXPECT_EQ(analyze_profiles(red->sketch).faces.size(), std::size_t(1));
  EXPECT_EQ(analyze_profiles(blue->sketch).faces.size(), std::size_t(1));
  EXPECT_EQ(analyze_profiles(green->sketch).faces.size(), std::size_t(1));
  EXPECT_EQ(region_with(regions, "#123456"), nullptr);
  EXPECT_EQ(region_with(regions, "#654321"), nullptr);
}

TEST(SketchImport, SvgRegionsApplyNestedAndElementTransforms) {
  const std::string svg = R"SVG(<svg xmlns="http://www.w3.org/2000/svg">
<g transform="translate(10,20)">
  <g transform="scale(2)">
    <rect fill="#111111" x="0" y="0" width="5" height="5"/>
  </g>
</g>
<g transform="rotate(90)">
  <path fill="#222222" d="M 0 0 L 10 0 L 10 10 L 0 10 Z"/>
</g>
<g transform="matrix(1 0 0 1 5 6)">
  <circle fill="#333333" cx="0" cy="0" r="5"/>
</g>
<rect fill="#444444" transform="translate(30,40)" x="0" y="0" width="5" height="5"/>
</svg>)SVG";
  const auto result = import_svg_regions(svg, ImportOptions{1.0, false});
  ASSERT_TRUE(std::holds_alternative<std::vector<ImportedRegion>>(result))
      << std::get<std::string>(result);
  const auto& regions = std::get<std::vector<ImportedRegion>>(result);
  ASSERT_EQ(regions.size(), std::size_t(4));
  const auto translated = region_with(regions, "#111111");
  const auto rotated = region_with(regions, "#222222");
  const auto matrix = region_with(regions, "#333333");
  const auto element = region_with(regions, "#444444");
  ASSERT_TRUE(translated && rotated && matrix && element);
  auto box = bounds(translated->sketch);
  ASSERT_TRUE(box);
  EXPECT_NEAR(box->min.x, 10.0, 1e-9);
  EXPECT_NEAR(box->max.x, 20.0, 1e-9);
  EXPECT_NEAR(box->min.y, 20.0, 1e-9);
  EXPECT_NEAR(box->max.y, 30.0, 1e-9);
  box = bounds(rotated->sketch);
  ASSERT_TRUE(box);
  EXPECT_NEAR(box->min.x, -10.0, 1e-9);
  EXPECT_NEAR(box->max.x, 0.0, 1e-9);
  EXPECT_NEAR(box->min.y, 0.0, 1e-9);
  EXPECT_NEAR(box->max.y, 10.0, 1e-9);
  box = bounds(matrix->sketch);
  ASSERT_TRUE(box);
  EXPECT_NEAR(box->min.x, 0.0, 1e-9);
  EXPECT_NEAR(box->max.x, 10.0, 1e-9);
  EXPECT_NEAR(box->min.y, 1.0, 1e-9);
  EXPECT_NEAR(box->max.y, 11.0, 1e-9);
  box = bounds(element->sketch);
  ASSERT_TRUE(box);
  EXPECT_NEAR(box->min.x, 30.0, 1e-9);
  EXPECT_NEAR(box->max.x, 35.0, 1e-9);
  EXPECT_NEAR(box->min.y, 40.0, 1e-9);
  EXPECT_NEAR(box->max.y, 45.0, 1e-9);
}

TEST(SketchImport, SvgRegionsRejectMissingShapes) {
  EXPECT_TRUE(std::holds_alternative<std::string>(
      import_svg_regions("<svg></svg>")));
  EXPECT_TRUE(std::holds_alternative<std::string>(
      import_svg_regions(R"SVG(<svg><path fill="none" d="M0 0 L1 0"/></svg>)SVG")));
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
