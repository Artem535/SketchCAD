#include "house/house_ai_plan.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtTest>

class HouseAiPlanTest : public QObject {
  Q_OBJECT
 private slots:
  void filtersPlanOnlyFields() {
    QJsonObject raw;
    raw[QStringLiteral("wall_width")] = 12000.0;
    raw[QStringLiteral("house_depth")] = 8000.0;
    raw[QStringLiteral("roof_type")] = QStringLiteral("hip");
    raw[QStringLiteral("openings")] = QJsonArray();
    raw[QStringLiteral("terrace")] = QJsonObject();
    const QJsonObject plan = sketchcad::house_ai::plan_only_json(raw);
    QCOMPARE(plan.value(QStringLiteral("wall_width")).toDouble(), 12000.0);
    QCOMPARE(plan.value(QStringLiteral("roof_type")).toString(),
             QStringLiteral("hip"));
    QVERIFY(!plan.contains(QStringLiteral("openings")));
    QVERIFY(!plan.contains(QStringLiteral("terrace")));
  }

  void mergeKeepsPlanGeometry() {
    QJsonObject plan;
    plan[QStringLiteral("wall_width")] = 12000.0;
    plan[QStringLiteral("house_depth")] = 8000.0;
    QJsonObject details;
    details[QStringLiteral("wall_width")] = 9000.0;
    details[QStringLiteral("openings")] =
        QJsonArray{QJsonObject{{QStringLiteral("x"), 1000.0}}};
    details[QStringLiteral("wall_color")] = QStringLiteral("#efe2c9");
    const QJsonObject merged =
        sketchcad::house_ai::merge_detail_json(plan, details);
    QCOMPARE(merged.value(QStringLiteral("wall_width")).toDouble(), 12000.0);
    QVERIFY(merged.contains(QStringLiteral("openings")));
    QCOMPARE(merged.value(QStringLiteral("wall_color")).toString(),
             QStringLiteral("#efe2c9"));
  }

  void rendersTopDownPlanWithWalls() {
    QJsonObject floor;
    floor[QStringLiteral("width")] = 12000.0;
    floor[QStringLiteral("depth")] = 8000.0;
    floor[QStringLiteral("height")] = 3000.0;
    QJsonArray walls;
    for (const QJsonObject& wall :
         {QJsonObject{{QStringLiteral("x0"), 0.0},
                      {QStringLiteral("y0"), 2500.0},
                      {QStringLiteral("x1"), 0.0},
                      {QStringLiteral("y1"), 8000.0}},
          QJsonObject{{QStringLiteral("x0"), 0.0},
                      {QStringLiteral("y0"), 8000.0},
                      {QStringLiteral("x1"), 12000.0},
                      {QStringLiteral("y1"), 8000.0}},
          QJsonObject{{QStringLiteral("x0"), 12000.0},
                      {QStringLiteral("y0"), 8000.0},
                      {QStringLiteral("x1"), 12000.0},
                      {QStringLiteral("y1"), 0.0}},
          QJsonObject{{QStringLiteral("x0"), 12000.0},
                      {QStringLiteral("y0"), 0.0},
                      {QStringLiteral("x1"), 4500.0},
                      {QStringLiteral("y1"), 0.0}},
          QJsonObject{{QStringLiteral("x0"), 4500.0},
                      {QStringLiteral("y0"), 0.0},
                      {QStringLiteral("x1"), 4500.0},
                      {QStringLiteral("y1"), 2500.0}},
          QJsonObject{{QStringLiteral("x0"), 4500.0},
                      {QStringLiteral("y0"), 2500.0},
                      {QStringLiteral("x1"), 0.0},
                      {QStringLiteral("y1"), 2500.0}}}) {
      walls.append(wall);
    }
    floor[QStringLiteral("walls")] = walls;
    QJsonObject plan;
    plan[QStringLiteral("floors")] = QJsonArray{floor};
    const QImage image = sketchcad::house_ai::render_plan_image(plan, 512);
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(512, 512));
    int dark = 0;
    for (int y = 0; y < image.height(); ++y) {
      for (int x = 0; x < image.width(); ++x) {
        if (qGray(image.pixel(x, y)) < 90) ++dark;
      }
    }
    QVERIFY(dark > 100);
    QVERIFY(sketchcad::house_ai::plan_image_data_url(plan, 256)
                .startsWith(QStringLiteral("data:image/png;base64,")));
  }
};

QTEST_MAIN(HouseAiPlanTest)
#include "house_ai_plan_test.moc"
