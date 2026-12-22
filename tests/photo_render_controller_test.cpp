#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QtTest>

#include "house/house_controller.h"
#include "photo/photo_render_controller.h"
#include "sketchcad/house_declarative.h"

namespace {

bool compile_gable_carport(HouseController* house, QString* error) {
  QFile source(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/photo-house-gable-carport.house"));
  if (!source.open(QIODevice::ReadOnly)) {
    if (error) *error = QStringLiteral("cannot open example");
    return false;
  }
  const auto compiled =
      sketchcad::compile_house_declaration(source.readAll().toStdString());
  if (!compiled.ok) {
    if (error) *error = QString::fromStdString(compiled.error);
    return false;
  }
  house->set_house_project(compiled.house);
  return house->error().isEmpty();
}

}  // namespace

class PhotoRenderControllerTest : public QObject {
  Q_OBJECT
 private slots:
  void renders_mitsuba_photo_through_controller() {
#ifdef SKETCHCAD_WITH_MITSUBA_EMBED
    HouseController house;
    QString error;
    QVERIFY2(compile_gable_carport(&house, &error), qPrintable(error));
    PhotoRenderController controller(house);
    QSignalSpy changed(&controller, &PhotoRenderController::changed);
    controller.render(640, 360, 128, QStringLiteral("mitsuba-embedded"));
    QTRY_VERIFY_WITH_TIMEOUT(!controller.running(), 120000);
    QVERIFY2(controller.image_url().startsWith(
                 QStringLiteral("data:image/png;base64,")),
             qPrintable(controller.error()));
    const QString path =
        QDir(QDir::tempPath()).filePath(QStringLiteral("photo-render-controller-test.png"));
    QVERIFY(controller.save(path));
    QImage image(path);
    QVERIFY(!image.isNull());
    QCOMPARE(image.width(), 640);
    QCOMPARE(image.height(), 360);
    int non_sky = 0;
    for (int y = 0; y < image.height(); y += 4) {
      for (int x = 0; x < image.width(); x += 4) {
        const QColor pixel = image.pixelColor(x, y);
        if (pixel.red() > pixel.blue() + 8) ++non_sky;
      }
    }
    QVERIFY2(non_sky > 50, "camera must see the house, not only sky");
    QFile::remove(path);
    Q_UNUSED(changed);
#else
    QSKIP("mitsuba-embedded was not compiled into this build");
#endif
  }
};

QTEST_MAIN(PhotoRenderControllerTest)
#include "photo_render_controller_test.moc"
