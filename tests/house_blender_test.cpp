#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QString>
#include <QtTest>

#include "house/house_controller.h"
#include "sketchcad/house_declarative.h"

namespace {

QString output_dir() {
  const QString dir = QStringLiteral(SKETCHCAD_TEST_OUTPUT_DIR);
  QDir().mkpath(dir);
  return dir;
}

QString scene_path() {
  return output_dir() + QStringLiteral("/photo-house-gable-carport-scene.json");
}

bool compile_gable_carport(HouseController* house, QString* error) {
  QFile source(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/photo-house-gable-carport.house"));
  if (!source.open(QIODevice::ReadOnly)) {
    if (error) *error = QStringLiteral("cannot open gable-carport example");
    return false;
  }
  const auto compiled =
      sketchcad::compile_house_declaration(source.readAll().toStdString());
  if (!compiled.ok) {
    if (error) *error = QString::fromStdString(compiled.error);
    return false;
  }
  house->set_house_project(compiled.house);
  if (!house->error().isEmpty()) {
    if (error) *error = house->error();
    return false;
  }
  return true;
}

}  // namespace

class HouseBlenderTest : public QObject {
  Q_OBJECT

 private slots:
  void exports_a_scene_with_geometry_and_camera() {
    HouseController house;
    QString error;
    QVERIFY2(compile_gable_carport(&house, &error), qPrintable(error));
    QVERIFY(house.set_view_preset(QStringLiteral("photo_left")));
    QVERIFY2(house.export_render_scene(scene_path(), &error),
             qPrintable(error));
    QFile scene(scene_path());
    QVERIFY(scene.open(QIODevice::ReadOnly));
    const QJsonDocument document = QJsonDocument::fromJson(scene.readAll());
    QVERIFY(document.isObject());
    const QJsonObject root = document.object();
    QCOMPARE(root.value(QStringLiteral("format")).toString(),
             QStringLiteral("sketchcad-house-scene-v1"));
    QVERIFY(root.value(QStringLiteral("boxes")).toArray().size() > 0 ||
            root.value(QStringLiteral("triangles")).toArray().size() > 0);
    QVERIFY(root.value(QStringLiteral("kind_colors")).toArray().size() >= 18);
    QVERIFY(root.value(QStringLiteral("materials")).toArray().size() >= 8);
    QCOMPARE(root.value(QStringLiteral("kind_materials")).toArray().at(0).toString(),
             QStringLiteral("plaster_beige"));
    QVERIFY(root.value(QStringLiteral("bounds")).isObject());
    QCOMPARE(root.value(QStringLiteral("view_preset")).toString(),
             QStringLiteral("photo_left"));
  }

  void gable_carport_house_renders_in_cycles() {
    HouseController house;
    QString error;
    QVERIFY2(compile_gable_carport(&house, &error), qPrintable(error));
    QVERIFY(house.set_view_preset(QStringLiteral("photo_left")));
    QVERIFY2(house.export_render_scene(scene_path(), &error),
             qPrintable(error));

    const QString image_path =
        output_dir() +
        QStringLiteral("/photo-house-gable-carport-blender.png");
    QProcess blender;
    const QStringList arguments = {
        QStringLiteral("--background"),
        QStringLiteral("--factory-startup"),
        QStringLiteral("--python"),
        QStringLiteral(SKETCHCAD_BLENDER_SCRIPT),
        QStringLiteral("--"),
        QStringLiteral("--scene"),
        scene_path(),
        QStringLiteral("--output"),
        image_path,
        QStringLiteral("--hdri"),
        QStringLiteral(SKETCHCAD_SOURCE_DIR) +
            QStringLiteral("/assets/hdri/kloofendal_48d_partly_cloudy_puresky_1k.hdr"),
        QStringLiteral("--width"),
        QStringLiteral("1280"),
        QStringLiteral("--height"),
        QStringLiteral("720"),
        QStringLiteral("--samples"),
        QStringLiteral("64")};
    blender.start(QStringLiteral(SKETCHCAD_BLENDER_EXECUTABLE), arguments);
    QVERIFY2(blender.waitForStarted(30000),
             "Blender executable did not start");
    QVERIFY2(blender.waitForFinished(600000), "Blender render timed out");
    QVERIFY2(blender.exitStatus() == QProcess::NormalExit &&
                 blender.exitCode() == 0,
             qPrintable(QStringLiteral("Blender failed (%1):\n%2")
                            .arg(blender.exitCode())
                            .arg(QString::fromLocal8Bit(blender.readAllStandardError()))));
    const QImage image(image_path);
    QVERIFY2(!image.isNull(), "Blender did not write the PNG");
    QCOMPARE(image.size(), QSize(1280, 720));
    int non_black = 0;
    int warm = 0;
    int cool = 0;
    for (int y = 0; y < image.height(); y += 16) {
      for (int x = 0; x < image.width(); x += 16) {
        const QColor color = image.pixelColor(x, y);
        if (color.red() + color.green() + color.blue() > 40) ++non_black;
        if (color.red() > color.blue() + 8) ++warm;
        if (color.blue() > color.red() + 8) ++cool;
      }
    }
    QVERIFY2(non_black > 500, qPrintable(QString::number(non_black)));
    QVERIFY2(warm > 50, qPrintable(QString::number(warm)));
    QVERIFY2(cool > 50, qPrintable(QString::number(cool)));
  }
};

QTEST_GUILESS_MAIN(HouseBlenderTest)
#include "house_blender_test.moc"
