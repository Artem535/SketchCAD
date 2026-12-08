#include "part_snapshot.h"

#include <QImage>
#include <QtTest>

#include <string>

#include "sketchcad/part_definition.h"

class PartSnapshotTest : public QObject {
  Q_OBJECT
 private slots:
  void renders_a_primitive_first_part() {
    sketchcad::PartDefinition part{{
        {1, sketchcad::PartEllipsoidPrimitive{
                0, {0, 0, 10}, {8, 6, 7}, false}},
    }};
    QVERIFY(sketchcad::valid_part_definition(part));
    const auto snapshot = render_part_snapshot(part, 256);
    QVERIFY(snapshot);
    const std::string prefix = "data:image/png;base64,";
    QCOMPARE(snapshot->compare(0, prefix.size(), prefix), 0);
    const QByteArray bytes = QByteArray::fromBase64(
        QByteArray::fromStdString(snapshot->substr(prefix.size())));
    QImage image;
    QVERIFY(image.loadFromData(bytes, "PNG"));
    QCOMPARE(image.size(), QSize(256, 256));
    QVERIFY(image.save(QCoreApplication::applicationDirPath() +
                       "/part_snapshot_test.png"));
    int non_background = 0;
    for (int y = 0; y < image.height(); ++y)
      for (int x = 0; x < image.width(); ++x)
        if (image.pixelColor(x, y) != QColor(244, 247, 251)) ++non_background;
    QVERIFY(non_background > 1000);
  }

  void wool_coat_renders_as_a_solid_ball() {
    sketchcad::PartDefinition part{{
        {1, sketchcad::PartEllipsoidPrimitive{
                0, {0, 0, 20}, {16, 14, 16}, false}},
        {2, sketchcad::PartWoolPrimitive{
                1, {0, 0, 20}, {16, 14, 16}, 2.5, 5, 8}},
    }};
    QVERIFY(sketchcad::valid_part_definition(part));
    const auto snapshot = render_part_snapshot(part, 256);
    QVERIFY(snapshot);
    const std::string prefix = "data:image/png;base64,";
    const QByteArray bytes = QByteArray::fromBase64(
        QByteArray::fromStdString(snapshot->substr(prefix.size())));
    QImage image;
    QVERIFY(image.loadFromData(bytes, "PNG"));
    const QColor background(244, 247, 251);
    int left = image.width(), right = -1, top = image.height(), bottom = -1;
    int filled = 0;
    for (int y = 0; y < image.height(); ++y) {
      for (int x = 0; x < image.width(); ++x) {
        if (image.pixelColor(x, y) == background) continue;
        ++filled;
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
      }
    }
    QVERIFY(right > left && bottom > top);
    const double area = double(right - left + 1) * (bottom - top + 1);
    const double coverage = filled / area;
    QVERIFY2(coverage > 0.6,
             qPrintable(QStringLiteral("wool coat coverage %1").arg(coverage)));
  }

  void rejects_an_empty_definition() {
    QVERIFY(!render_part_snapshot(sketchcad::PartDefinition{}));
  }
};

QTEST_MAIN(PartSnapshotTest)
#include "part_snapshot_test.moc"
