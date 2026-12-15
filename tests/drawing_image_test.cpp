#include "drawing_image.h"

#include <QImage>
#include <QtTest>

#include "sketchcad/model_builder.h"

#include <algorithm>
#include <string>

namespace {

sketchcad::ModelSession air_part() {
  sketchcad::ModelSession session;
  session.apply(sketchcad::CreateSketchTool{
      "S1", sketchcad::SketchSupportRef::plane(sketchcad::SketchPlane::kXy)});
  session.apply(sketchcad::AddRectangleTool{"S1", -40, -30, 80, 60});
  session.apply(sketchcad::ExtrudeTool{"S1", "B1", 20});
  session.apply(sketchcad::CreateSketchTool{
      "Holes", sketchcad::SketchSupportRef::body_face(
                   "B1", sketchcad::BodyFace::kTop)});
  session.apply(sketchcad::AddCircleTool{"Holes", -20, -10, 4});
  const auto pattern =
      session.apply(sketchcad::SketchPatternTool{"Holes", 3, 2, 20, 20});
  if (pattern.ok)
    session.apply(sketchcad::CutThroughTool{pattern.name, "VentCut"});
  session.apply(
      sketchcad::TextTool{"AIR", 6, 1, true, sketchcad::BodyFace::kFront, ""});
  return session;
}

}  // namespace

class DrawingImageTest : public QObject {
  Q_OBJECT
 private slots:
  void renders_orthographic_sheet_with_dimensions() {
    sketchcad::ModelSession session;
    QVERIFY(session.apply(sketchcad::CreateSketchTool{
                "S1", sketchcad::SketchSupportRef::plane(
                          sketchcad::SketchPlane::kXy)}).ok);
    QVERIFY(session.apply(
                sketchcad::AddRectangleTool{"S1", -40, -30, 80, 60}).ok);
    QVERIFY(session.apply(
                sketchcad::ExtrudeTool{"S1", "B1", 20}).ok);
    const auto drawing =
        sketchcad::render_part_drawing(session.definition(), 1200, 850);
    QVERIFY(drawing);
    QCOMPARE(drawing->image.size(), QSize(1200, 850));
    QVERIFY(!drawing->image.isNull());
    QVERIFY(drawing->image.save(QCoreApplication::applicationDirPath() +
                                "/drawing_image_test.png"));
    int ink = 0;
    for (int y = 0; y < drawing->image.height(); ++y)
      for (int x = 0; x < drawing->image.width(); ++x)
        if (drawing->image.pixelColor(x, y) != QColor(Qt::white)) ++ink;
    QVERIFY(ink > 5000);
    const auto dimensions = sketchcad::collect_dimensions(
        session.definition(), {}, drawing->bounds);
    const auto find = [&](std::string_view kind, std::string_view label) {
      for (const auto& dimension : dimensions)
        if (dimension.kind == kind && dimension.label == label)
          return dimension.value;
      return -1.0;
    };
    QCOMPARE(find("overall_x", "X"), 80.0);
    QCOMPARE(find("overall_y", "Y"), 60.0);
    QCOMPARE(find("overall_z", "Z"), 20.0);
  }

  void renders_a_part_with_pattern_holes_and_text() {
    const auto session = air_part();
    const auto drawing =
        sketchcad::render_part_drawing(session.definition(), 1200, 850);
    QVERIFY(drawing);
    QVERIFY(drawing->image.save(QCoreApplication::applicationDirPath() +
                                "/drawing_air_test.png"));
    const auto dimensions = sketchcad::collect_dimensions(
        session.definition(), {}, drawing->bounds);
    bool has_diameter = false;
    double overall_y = -1.0;
    for (const auto& dimension : dimensions) {
      if (dimension.kind == "circle" && dimension.label == "diameter" &&
          std::abs(dimension.value - 8.0) < 1e-9)
        has_diameter = true;
      if (dimension.kind == "overall_y" && dimension.label == "Y")
        overall_y = dimension.value;
    }
    QVERIFY(has_diameter);
    QVERIFY2(std::abs(overall_y - 61.0) < 1e-6,
             qPrintable(QStringLiteral("overall_y=%1").arg(overall_y)));
  }

  void renders_a_perforated_cover_with_text() {
    sketchcad::ModelSession session;
    QVERIFY(session.apply(sketchcad::CreateSketchTool{
                "S1", sketchcad::SketchSupportRef::plane(
                          sketchcad::SketchPlane::kXy)}).ok);
    QVERIFY(session.apply(sketchcad::AddRectangleTool{
                "S1", -40, -30, 80, 60}).ok);
    QVERIFY(session.apply(sketchcad::ExtrudeTool{"S1", "B1", 6}).ok);
    QVERIFY(session.apply(sketchcad::CreateSketchTool{
                "Boundary", sketchcad::SketchSupportRef::body_face(
                                "B1", sketchcad::BodyFace::kTop)}).ok);
    QVERIFY(session.apply(sketchcad::AddRectangleTool{
                "Boundary", -35, -25, 70, 50}).ok);
    const auto fill = session.apply(sketchcad::SketchFillTool{
        "Boundary", 12, 12, 6, 6, 2});
    QVERIFY2(fill.ok, fill.error.c_str());
    const auto cut = session.apply(sketchcad::CutThroughTool{
        fill.name, "VentCut"});
    QVERIFY2(cut.ok, cut.error.c_str());
    QVERIFY(session.apply(sketchcad::TextTool{
                "AIR", 5, 1, true, sketchcad::BodyFace::kFront, ""}).ok);
    const auto drawing =
        sketchcad::render_part_drawing(session.definition(), 1200, 850);
    QVERIFY(drawing);
    QVERIFY(drawing->image.save(QCoreApplication::applicationDirPath() +
                                "/drawing_cover_test.png"));
    QVERIFY(drawing->bounds[3] - drawing->bounds[0] > 79.0);
    QVERIFY(drawing->bounds[4] - drawing->bounds[1] > 60.0);
    QVERIFY(drawing->bounds[5] - drawing->bounds[2] > 5.9);
    bool diamond_width = false, diamond_height = false;
    for (const auto& dimension : sketchcad::collect_dimensions(
             session.definition(), {}, drawing->bounds)) {
      if (dimension.kind != "diamond") continue;
      if (dimension.label == "width" &&
          std::abs(dimension.value - 6.0) < 1e-9) {
        diamond_width = true;
        QVERIFY(dimension.detail.find("count=15") != std::string::npos);
        QVERIFY(dimension.detail.find("pitch_x=12") != std::string::npos);
        QVERIFY(dimension.detail.find("pitch_y=12") != std::string::npos);
      }
      if (dimension.label == "height" &&
          std::abs(dimension.value - 6.0) < 1e-9)
        diamond_height = true;
    }
    QVERIFY(diamond_width);
    QVERIFY(diamond_height);
    const auto has_rhombus_note = std::any_of(
        drawing->notes.begin(), drawing->notes.end(), [](const auto& note) {
          return note.find("Rhombus width 6.0 mm") != std::string::npos &&
                 note.find("count=15") != std::string::npos;
        });
    QVERIFY(has_rhombus_note);
    // The rhombus dimensions stay first; the sheet now adds B-Rep feature
    // dimensions after them.
    QVERIFY(drawing->view_dimensions.size() >= 2);
    QCOMPARE(drawing->view_dimensions[0], std::string("6"));
    QCOMPARE(drawing->view_dimensions[1], std::string("6"));
  }

  void dimensions_stepped_geometry_and_holes() {
    // The script is a deliberately method-independent part: a base plate, a
    // boss and a through hole. The drawing must derive dimensions from the
    // final B-Rep, not from feature metadata alone.
    sketchcad::PartDefinition part{{{1, sketchcad::PartScriptBody{
        "difference() {\n"
        "  union() {\n"
        "    cube([80, 60, 10]);\n"
        "    translate([30, 20, 10]) cube([20, 20, 20]);\n"
        "  }\n"
        "  translate([40, 30, -1]) cylinder(h = 12, d = 10);\n"
        "}\n",
        0}}}};
    const auto drawing = sketchcad::render_part_drawing(part, 1200, 850);
    QVERIFY(drawing);
    QVERIFY(drawing->image.save(QCoreApplication::applicationDirPath() +
                                "/drawing_stepped_test.png"));
    const auto has = [&](const std::string& token) {
      return std::find(drawing->view_dimensions.begin(),
                       drawing->view_dimensions.end(),
                       token) != drawing->view_dimensions.end();
    };
    QVERIFY2(has("Ø10"),
             qPrintable(QStringLiteral("view_dimensions=%1")
                            .arg(QString::fromStdString(
                                [&] {
                                  std::string all;
                                  for (const auto& item :
                                       drawing->view_dimensions) {
                                    if (!all.empty()) all += ",";
                                    all += item;
                                  }
                                  return all;
                                }()))));
    QVERIFY(has("20"));
    QVERIFY(has("30"));
    QVERIFY(has("10"));
  }

  void dimensions_hole_centre_positions_inside_overall_bounds() {
    sketchcad::PartDefinition part{{{1, sketchcad::PartScriptBody{
        "difference() { cube([80, 60, 20]); "
        "translate([10, 15, -1]) cylinder(h = 22, d = 6); }",
        0}}}};
    const auto drawing = sketchcad::render_part_drawing(part, 1200, 850);
    QVERIFY(drawing);
    QVERIFY(drawing->image.save(QCoreApplication::applicationDirPath() +
                                "/drawing_hole_centre_test.png"));
    const auto has = [&](const std::string& token) {
      return std::find(drawing->view_dimensions.begin(),
                       drawing->view_dimensions.end(),
                       token) != drawing->view_dimensions.end();
    };
    // The two-plane overall chain is not duplicated; inserting the hole centre
    // creates 10 + 70 on X and 15 + 45 on Y.
    QVERIFY(has("10"));
    QVERIFY(has("70"));
    QVERIFY(has("15"));
    QVERIFY(has("45"));
    QVERIFY(has("Ø6"));
  }

  void returns_a_png_data_url() {
    sketchcad::PartDefinition part{{{1, sketchcad::PartScriptBody{
        "cube([80, 60, 20]);", 0}}}};
    const auto url = sketchcad::render_part_drawing_data_url(part, 900, 640);
    QVERIFY(url);
    const std::string prefix = "data:image/png;base64,";
    QCOMPARE(url->compare(0, prefix.size(), prefix), 0);
    const QByteArray bytes = QByteArray::fromBase64(
        QByteArray::fromStdString(url->substr(prefix.size())));
    QImage image;
    QVERIFY(image.loadFromData(bytes, "PNG"));
    QCOMPARE(image.size(), QSize(900, 640));
  }

  void rejects_an_empty_definition() {
    QVERIFY(!sketchcad::render_part_drawing(sketchcad::PartDefinition{}));
    QVERIFY(!sketchcad::render_part_drawing_data_url(
        sketchcad::PartDefinition{}));
  }
};

QTEST_MAIN(DrawingImageTest)
#include "drawing_image_test.moc"
