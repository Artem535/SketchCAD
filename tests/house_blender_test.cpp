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
    const QJsonObject photo = root.value(QStringLiteral("photo")).toObject();
    QCOMPARE(photo.value(QStringLiteral("sky")).toString(),
             QStringLiteral("partly_cloudy"));
    QCOMPARE(photo.value(QStringLiteral("light")).toString(),
             QStringLiteral("golden"));
    QCOMPARE(photo.value(QStringLiteral("trees")).toInt(), 3);
    QCOMPARE(root.value(QStringLiteral("view_preset")).toString(),
             QStringLiteral("photo_left"));
    QCOMPARE(root.value(QStringLiteral("footprint")).toArray().size(), 4);
    const QJsonObject camera = root.value(QStringLiteral("camera")).toObject();
    QVERIFY(camera.value(QStringLiteral("eye")).isArray());
    QVERIFY(camera.value(QStringLiteral("eye")).toArray().size() == 3);
    QVERIFY(camera.value(QStringLiteral("target")).isArray());
    QVERIFY(camera.value(QStringLiteral("fov_y")).toDouble() > 0.0);
  }

  void ai_photo_snapshot_renders_through_controller() {
    HouseController house;
    QString error;
    QVERIFY2(compile_gable_carport(&house, &error), qPrintable(error));
    QVERIFY2(house.export_render_scene(scene_path(), &error),
             qPrintable(error));
    const QString snapshot = house.render_photo_snapshot(scene_path());
    QVERIFY(snapshot.startsWith(QStringLiteral("data:image/png;base64,")));
    const QByteArray bytes =
        QByteArray::fromBase64(snapshot.mid(snapshot.indexOf(',') + 1).toLatin1());
    QVERIFY(bytes.size() > 1000);
    QImage image;
    QVERIFY(image.loadFromData(bytes, "PNG"));
    QCOMPARE(image.width(), 640);
    QCOMPARE(image.height(), 360);
  }

  void luxcore_photo_snapshot_renders_through_controller() {
    const QString python = QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                           QStringLiteral("/build/luxcore-venv/bin/python");
    if (!QFileInfo::exists(python)) QSKIP("LuxCore venv is not installed");
    HouseController house;
    QString error;
    QVERIFY2(compile_gable_carport(&house, &error), qPrintable(error));
    QVERIFY2(house.export_render_scene(scene_path(), &error), qPrintable(error));
    qputenv("SKETCHCAD_PHOTO_BACKEND", "luxcore");
    qputenv("SKETCHCAD_LUXCORE_PYTHON", python.toUtf8());
    const QString snapshot = house.render_photo_snapshot(scene_path());
    qunsetenv("SKETCHCAD_PHOTO_BACKEND");
    qunsetenv("SKETCHCAD_LUXCORE_PYTHON");
    QVERIFY(snapshot.startsWith(QStringLiteral("data:image/png;base64,")));
    const QByteArray bytes = QByteArray::fromBase64(
        snapshot.mid(snapshot.indexOf(',') + 1).toLatin1());
    QImage image;
    QVERIFY(image.loadFromData(bytes, "PNG"));
    QCOMPARE(image.width(), 640);
    QCOMPARE(image.height(), 360);
  }

  void mitsuba_photo_snapshot_renders_through_controller() {
    const QString python = QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                           QStringLiteral("/build/mitsuba-venv/bin/python");
    if (!QFileInfo::exists(python)) QSKIP("Mitsuba venv is not installed");
    HouseController house;
    QString error;
    QVERIFY2(compile_gable_carport(&house, &error), qPrintable(error));
    QVERIFY2(house.export_render_scene(scene_path(), &error), qPrintable(error));
    qputenv("SKETCHCAD_PHOTO_BACKEND", "mitsuba");
    qputenv("SKETCHCAD_MITSUBA_PYTHON", python.toUtf8());
    const QString snapshot = house.render_photo_snapshot(scene_path());
    qunsetenv("SKETCHCAD_PHOTO_BACKEND");
    qunsetenv("SKETCHCAD_MITSUBA_PYTHON");
    QVERIFY(snapshot.startsWith(QStringLiteral("data:image/png;base64,")));
    const QByteArray bytes = QByteArray::fromBase64(
        snapshot.mid(snapshot.indexOf(',') + 1).toLatin1());
    QImage image;
    QVERIFY(image.loadFromData(bytes, "PNG"));
    QCOMPARE(image.width(), 640);
    QCOMPARE(image.height(), 360);
  }



  void polygon_footprint_and_roof_segments_render() {
#ifdef SKETCHCAD_WITH_MITSUBA_EMBED
    const auto compiled = sketchcad::compile_house_declaration(R"(
house "u-photo"
units mm
footprint polygon 0 0 4000 0 4000 3000 7000 3000 7000 0 11000 0 11000 8000 0 8000
walls height 3000 thickness 250 finish plaster
window wall 0 500 1200 1200 900
window wall 2 500 1200 1200 900
door wall 4 500 1000 2100 0
stoop wall 4 offset 500 width 2000 depth 1200 top 300 thickness 150 steps 3
roof_segment hip x 5500 y 4000 width 11000 depth 8000 rise 1500 overhang 450
plinth 800
chimney 2000 6000 500 500 2200 800 240
quoins
)");
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    const QString path =
        output_dir() + QStringLiteral("/photo-u-house.json");
    QString error;
    QVERIFY2(house.export_render_scene(path, &error), qPrintable(error));
    QFile scene(path);
    QVERIFY(scene.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(scene.readAll()).object();
    QCOMPARE(root.value(QStringLiteral("footprint")).toArray().size(), 8);
    qputenv("SKETCHCAD_PHOTO_BACKEND", "mitsuba-embedded");
    const QString data = house.render_photo_image(path, 640, 360, 128);
    qunsetenv("SKETCHCAD_PHOTO_BACKEND");
    QVERIFY(data.startsWith(QStringLiteral("data:image/png;base64,")));
    const QByteArray bytes = QByteArray::fromBase64(
        data.mid(data.indexOf(',') + 1).toLatin1());
    QImage image;
    QVERIFY(image.loadFromData(bytes, "PNG"));
    QCOMPARE(image.width(), 640);
    QCOMPARE(image.height(), 360);
    image.save(output_dir() + QStringLiteral("/photo-u-house.png"));
#else
    QSKIP("mitsuba-embedded was not compiled into this build");
#endif
  }

  void explicit_scene_objects_are_exported_and_rendered() {
#ifdef SKETCHCAD_WITH_MITSUBA_EMBED
    const auto compiled = sketchcad::compile_house_declaration(R"(
house "scene-objects"
units mm
footprint 9000 8000
walls height 3000 thickness 250 finish plaster
photo environment garden
scene tree x 3000 y -5000 scale 1.2 rotation 30
scene shrub x 2000 y -4000 scale 0.8
scene boulder x 1500 y -3500 scale 0.7
scene path x 0 y -2500 width 3000 depth 1200 rotation 5
scene fence x 0 y 5000 width 10000 rotation 90
scene garden x 2000 y -1500 width 3000 depth 800
)");
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    const QString path =
        output_dir() + QStringLiteral("/photo-scene-objects.json");
    QString error;
    QVERIFY2(house.export_render_scene(path, &error), qPrintable(error));
    QFile scene(path);
    QVERIFY(scene.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(scene.readAll()).object();
    const QJsonObject photo = root.value(QStringLiteral("photo")).toObject();
    QCOMPARE(photo.value(QStringLiteral("objects")).toArray().size(), 6);
    qputenv("SKETCHCAD_PHOTO_BACKEND", "mitsuba-embedded");
    const QString data = house.render_photo_image(path, 640, 360, 128);
    qunsetenv("SKETCHCAD_PHOTO_BACKEND");
    QVERIFY(data.startsWith(QStringLiteral("data:image/png;base64,")));
    const QByteArray bytes = QByteArray::fromBase64(
        data.mid(data.indexOf(',') + 1).toLatin1());
    QImage image;
    QVERIFY(image.loadFromData(bytes, "PNG"));
    QCOMPARE(image.width(), 640);
    QCOMPARE(image.height(), 360);
    image.save(output_dir() + QStringLiteral("/photo-scene-objects.png"));
#else
    QSKIP("mitsuba-embedded was not compiled into this build");
#endif
  }

  void mitsuba_embedded_photo_snapshot_renders_through_controller() {
#ifdef SKETCHCAD_WITH_MITSUBA_EMBED
    HouseController house;
    QString error;
    QVERIFY2(compile_gable_carport(&house, &error), qPrintable(error));
    QVERIFY2(house.export_render_scene(scene_path(), &error), qPrintable(error));
    qputenv("SKETCHCAD_PHOTO_BACKEND", "mitsuba-embedded");
    const QString snapshot = house.render_photo_snapshot(scene_path());
    qunsetenv("SKETCHCAD_PHOTO_BACKEND");
    QVERIFY(snapshot.startsWith(QStringLiteral("data:image/png;base64,")));
    const QByteArray bytes = QByteArray::fromBase64(
        snapshot.mid(snapshot.indexOf(',') + 1).toLatin1());
    QImage image;
    QVERIFY(image.loadFromData(bytes, "PNG"));
    QCOMPARE(image.width(), 640);
    QCOMPARE(image.height(), 360);
    qputenv("SKETCHCAD_PHOTO_BACKEND", "mitsuba-embedded");
    const QString final_image = house.render_photo_image(scene_path(), 640, 360, 128);
    qunsetenv("SKETCHCAD_PHOTO_BACKEND");
    QVERIFY(final_image.startsWith(QStringLiteral("data:image/png;base64,")));
    const QByteArray final_bytes = QByteArray::fromBase64(
        final_image.mid(final_image.indexOf(',') + 1).toLatin1());
    QImage final_decoded;
    QVERIFY(final_decoded.loadFromData(final_bytes, "PNG"));
    QCOMPARE(final_decoded.width(), 640);
    QCOMPARE(final_decoded.height(), 360);
#else
    QSKIP("mitsuba-embedded was not compiled into this build");
#endif
  }

  void environment_assets_are_present() {
    const QString root = QStringLiteral(SKETCHCAD_SOURCE_DIR) + "/assets/";
    for (const QString& file : {
             "hdri/kloofendal_48d_partly_cloudy_puresky_4k.hdr",
             "hdri/kloofendal_43d_clear_puresky_4k.hdr",
             "environment/lawn/albedo.jpg",
             "environment/lawn/normal.jpg",
             "environment/lawn/roughness.jpg",
             "environment/brown_mud/albedo.jpg",
             "environment/grass_patch/grass_patch_a.glb",
             "environment/grass_patch/grass_patch_b.glb",
             "environment/grass_patch/grass_patch_c.glb",
             "environment/grass_patch/grass_patch_d.glb",
             "environment/island_tree_02/island_tree_02.gltf",
             "environment/island_tree_02/island_tree_02.bin",
             "environment/shrub_02/shrub_02.gltf",
             "environment/shrub_02/shrub_02.bin",
             "environment/boulder_01/boulder_01.gltf",
             "environment/boulder_01/boulder_01.bin",
         }) {
      QVERIFY2(QFileInfo::exists(root + file), qPrintable(file));
    }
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
            QStringLiteral("/assets/hdri/kloofendal_48d_partly_cloudy_puresky_4k.hdr"),
        QStringLiteral("--environment"),
        QStringLiteral("garden"),
        QStringLiteral("--hdri-rotation"),
        QStringLiteral("180"),
        QStringLiteral("--world-strength"),
        QStringLiteral("0.5"),
        QStringLiteral("--exposure"),
        QStringLiteral("-0.15"),
        QStringLiteral("--report"),
        output_dir() + QStringLiteral("/photo-house-gable-carport-environment.json"),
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
    QFile report_file(output_dir() +
                      QStringLiteral("/photo-house-gable-carport-environment.json"));
    QVERIFY(report_file.open(QIODevice::ReadOnly));
    const QJsonObject report =
        QJsonDocument::fromJson(report_file.readAll()).object();
    QCOMPARE(report.value(QStringLiteral("environment")).toString(),
             QStringLiteral("garden"));
    QVERIFY(report.value(QStringLiteral("grass_pbr")).toBool());
    QCOMPARE(report.value(QStringLiteral("grass_model")).toString(),
             QStringLiteral("grass_patch"));
    QVERIFY(report.value(QStringLiteral("grass_patches")).toInt() >= 80);
    QVERIFY(report.value(QStringLiteral("grass_blades")).toInt() >= 96000);
    QVERIFY(report.value(QStringLiteral("grass_variants")).toInt() >= 3);
    QVERIFY(report.value(QStringLiteral("tree_instances")).toInt() >= 3);
    QVERIFY(report.value(QStringLiteral("shrub_instances")).toInt() >= 2);
    QVERIFY(report.value(QStringLiteral("shrubs")).toInt() > 0);
    QVERIFY(report.value(QStringLiteral("boulders")).toInt() > 0);
    QVERIFY(report.value(QStringLiteral("fence_segments")).toInt() > 0);
    QVERIFY(report.value(QStringLiteral("garden_bed")).toBool());
  }
};

QTEST_GUILESS_MAIN(HouseBlenderTest)
#include "house_blender_test.moc"
