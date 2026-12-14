#include "drawing_image.h"

#include <QImage>
#include <QtTest>

#include "sketchcad/model_builder.h"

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
