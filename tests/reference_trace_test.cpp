#include "reference_trace.h"

#include "sketchcad/model_builder.h"
#include "sketchcad/part_rebuild.h"

#include <QImage>
#include <QPainter>
#include <QTemporaryDir>
#include <QtTest>

#include <algorithm>
#include <cmath>

class ReferenceTraceTest : public QObject {
  Q_OBJECT
 private slots:
  void traces_synthetic_silhouette_and_hole() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QImage image(200, 150, QImage::Format_RGB32);
    image.fill(QColor(20, 20, 20));
    {
      QPainter painter(&image);
      painter.setRenderHint(QPainter::Antialiasing, true);
      painter.setBrush(QColor(220, 210, 190));
      painter.setPen(Qt::NoPen);
      painter.drawRoundedRect(40, 30, 120, 90, 22, 22);
      painter.setBrush(QColor(20, 20, 20));
      painter.drawEllipse(90, 60, 30, 22);
    }
    const QString path = dir.filePath("keychain.png");
    QVERIFY(image.save(path));

    const auto contours = trace_reference_image(path, 50);
    QVERIFY(contours);
    QVERIFY(contours->outer.size() >= 8);
    QVERIFY(!contours->holes.empty());
    double min_x = contours->outer.front().x, max_x = min_x;
    double min_y = contours->outer.front().y, max_y = min_y;
    for (const auto& point : contours->outer) {
      min_x = std::min(min_x, point.x);
      max_x = std::max(max_x, point.x);
      min_y = std::min(min_y, point.y);
      max_y = std::max(max_y, point.y);
    }
    QVERIFY(std::abs((max_x - min_x) - 50) < 1e-6);
    QVERIFY(std::abs(min_x + max_x) < 1e-6);
    QVERIFY(std::abs(min_y + max_y) < 1e-6);
  }

  void traces_a_reference_image_when_requested() {
    const QString path = qEnvironmentVariable("TRACE_IMAGE");
    if (path.isEmpty()) QSKIP("TRACE_IMAGE is not set");
    const auto contours = trace_reference_image(path, 45);
    QVERIFY(contours);
    QVERIFY(contours->outer.size() >= 10);
    qInfo() << "outer" << contours->outer.size() << "holes"
            << contours->holes.size();
    for (const auto& hole : contours->holes)
      qInfo() << "hole" << hole.size();

    sketchcad::ModelSession session;
    session.set_trace_provider([path](double width) {
      return trace_reference_image(path, width);
    });
    QVERIFY(session.apply(sketchcad::CreateSketchTool{
                "S1", sketchcad::SketchSupportRef::plane(
                          sketchcad::SketchPlane::kXy)})
                .ok);
    const auto traced = session.apply(sketchcad::TraceImageTool{"S1", 45});
    QVERIFY2(traced.ok, traced.error.c_str());
    const auto extruded = session.apply(sketchcad::ExtrudeTool{"S1", "B1", 4});
    QVERIFY2(extruded.ok, extruded.error.c_str());
    const auto built = sketchcad::rebuild_part(session.definition());
    QVERIFY(std::holds_alternative<sketchcad::PartBuild>(built));
    const auto& body = std::get<sketchcad::PartBuild>(built).body;
    qInfo() << "volume" << body.volume;
    QVERIFY(body.volume > 0);
  }
};

QTEST_MAIN(ReferenceTraceTest)
#include "reference_trace_test.moc"
