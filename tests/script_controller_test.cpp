#include "script_controller.h"

#include <QFileInfo>
#include <QTemporaryDir>
#include <QUrl>
#include <QtTest>

namespace {
const QString kSpeakerScript = QStringLiteral(R"scad(
module section2() {
    difference() {
        cube([215, 150, 215]);
        translate([12, 0, 12]) cube([191, 138, 191]);
    }
}
module section1() {
    difference() {
        cube([215, 150, 215]);
        translate([12, -1, 12]) cube([191, 152, 191]);
    }
}
module baffle() {
    difference() {
        cube([215, 12, 215]);
        translate([107.5, -1, 107.5]) rotate([-90, 0, 0]) cylinder(h=14, d=147);
    }
}
section2();
translate([0, 160, 0]) section1();
translate([0, 320, 0]) baffle();
)scad");
}

class ScriptControllerTest : public QObject {
  Q_OBJECT
 private slots:
  void builds_and_exports_the_speaker_layout() {
    ScriptController controller;
    QVERIFY(controller.build(kSpeakerScript));
    QCOMPARE(controller.solids(), 3);
    QVERIFY(controller.built());
    QVERIFY(controller.error().isEmpty());
    const double section2 = 215.0 * 150.0 * 215.0 - 191.0 * 138.0 * 191.0;
    const double section1 = 215.0 * 150.0 * 215.0 - 191.0 * 191.0 * 150.0;
    const double baffle =
        215.0 * 12.0 * 215.0 - 3.14159265358979323846 * 73.5 * 73.5 * 12.0;
    QVERIFY(std::abs(controller.volume() - (section2 + section1 + baffle)) <
            0.5);
    QVERIFY(controller.status().contains(QStringLiteral("3")));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("plate.stl");
    QVERIFY(controller.export_stl(kSpeakerScript, path));
    QFileInfo file(path);
    QVERIFY(file.exists());
    QVERIFY(file.size() > 84);
    QVERIFY(controller.status().contains(path));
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
