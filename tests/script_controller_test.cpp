#include "script_controller.h"

#include <QFileInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

#include <cmath>

namespace {
const QString kLayoutScript = QStringLiteral(R"scad(
module cut_block() {
    difference() {
        cube([20, 10, 10]);
        translate([5, 0, 5]) cube([10, 10, 5]);
    }
}
cut_block();
translate([0, 20, 0]) cut_block();
translate([0, 40, 0]) cube([20, 10, 10]);
)scad");
}

class ScriptControllerTest : public QObject {
  Q_OBJECT
 private slots:
  void builds_and_exports_a_multi_body_layout() {
    ScriptController controller;
    QVERIFY(controller.build(kLayoutScript));
    QCOMPARE(controller.solids(), 3);
    QVERIFY(controller.built());
    QVERIFY(controller.error().isEmpty());
    const double cut_block = 20.0 * 10.0 * 10.0 - 10.0 * 10.0 * 5.0;
    const double solid_block = 20.0 * 10.0 * 10.0;
    QVERIFY(std::abs(controller.volume() - (2.0 * cut_block + solid_block)) <
            0.5);
    QVERIFY(controller.status().contains(QStringLiteral("3")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("plate.stl");
    QVERIFY(controller.export_stl(kLayoutScript, path));
    QFileInfo file(path);
    QVERIFY(file.exists());
    QVERIFY(file.size() > 84);
    QVERIFY(controller.status().contains(path));
  }

  void exposes_and_edits_top_level_parameters() {
    ScriptController controller;
    const QString source = QStringLiteral(
        "width = 80;\nheight = 20;\ncube([width, height, 10]);\n");
    QVERIFY(controller.build(source));
    QCOMPARE(controller.parameters().size(), 2);
    const auto width = controller.parameters()[0].toMap();
    QCOMPARE(width.value("name").toString(), QStringLiteral("width"));
    QCOMPARE(width.value("expression").toString(), QStringLiteral("80"));
    QCOMPARE(width.value("value").toDouble(), 80.0);
    const double before = controller.volume();
    QVERIFY(controller.set_parameter(QStringLiteral("width"),
                                     QStringLiteral("40")));
    QVERIFY(controller.code().contains(QStringLiteral("width = 40;")));
    QVERIFY(std::abs(controller.volume() - before / 2.0) < 1e-3);
    QCOMPARE(controller.parameters()[0].toMap().value("value").toDouble(),
             40.0);
    const QString good_code = controller.code();
    QVERIFY(!controller.set_parameter(QStringLiteral("width"),
                                      QStringLiteral("1/0")));
    QVERIFY(!controller.error().isEmpty());
    QCOMPARE(controller.code(), good_code);
    QCOMPARE(controller.parameters()[0].toMap().value("value").toDouble(),
             40.0);
  }

  void accepts_file_urls_for_export() {
    ScriptController controller;
    QTemporaryDir dir;
    const QString path = dir.filePath("cube.stl");
    const QString url = QUrl::fromLocalFile(path).toString();
    QVERIFY(controller.export_stl(QStringLiteral("cube([10, 10, 10]);"), url));
    QVERIFY(QFileInfo::exists(path));
  }

  void errors_keep_the_last_good_model() {
    ScriptController controller;
    QVERIFY(controller.build(QStringLiteral("cube([10, 10, 10]);")));
    QCOMPARE(controller.solids(), 1);
    QVERIFY(!controller.build(QStringLiteral("cube([1, 2, 3);")));
    QVERIFY(controller.error().contains(QStringLiteral("line")));
    QCOMPARE(controller.solids(), 1);
    QVERIFY(controller.built());
    QVERIFY(!controller.build(
        QStringLiteral("difference() { cube([1,1,1]); cube([2,2,2]); }")));
    QVERIFY(!controller.error().isEmpty());
    QCOMPARE(controller.solids(), 1);
    QVERIFY(controller.build(QStringLiteral("cube([20, 10, 10]);")));
    QVERIFY(controller.error().isEmpty());
    QCOMPARE(controller.solids(), 1);
  }

  void rejects_empty_and_unknown_code() {
    ScriptController controller;
    QVERIFY(!controller.build(QString()));
    QVERIFY(!controller.built());
    QCOMPARE(controller.solids(), 0);
    QVERIFY(!controller.build(QStringLiteral("missing_module();")));
    QVERIFY(controller.error().contains(QStringLiteral("missing_module")));
    QVERIFY(!controller.built());
  }
};

QTEST_GUILESS_MAIN(ScriptControllerTest)
#include "script_controller_test.moc"
