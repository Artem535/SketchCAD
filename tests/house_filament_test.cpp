#include <QDir>
#include <QImage>
#include <QSize>
#include <QString>
#include <QUrl>
#include <QtTest>

#include "house/house_controller.h"
#include "house/house_filament_image.h"
#include "sketchcad/facade_layout.h"

namespace {

struct PixelCounts {
  int warm = 0;
  int cool = 0;
  int non_black = 0;
};

PixelCounts count_pixels(const QImage& image) {
  PixelCounts counts;
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      const QColor color = image.pixelColor(x, y);
      if (color.red() + color.green() + color.blue() > 30) ++counts.non_black;
      if (color.red() > color.blue() + 10) ++counts.warm;
      if (color.blue() > color.red() + 10) ++counts.cool;
    }
  }
  return counts;
}

QString output_dir() {
  const QString dir = QStringLiteral(SKETCHCAD_TEST_OUTPUT_DIR);
  QDir().mkpath(dir);
  return dir;
}

}  // namespace

class HouseFilamentTest : public QObject {
  Q_OBJECT
 private slots:
  void renders_house_with_environment_light() {
    sketchcad::HouseParams house;
    const sketchcad::FacadeLayout layout = sketchcad::layout_house(house);
    QVERIFY2(layout.error.empty(), layout.error.c_str());

    QString error;
    const QImage image =
        render_house_filament_image(layout, 640, 360, QString(), &error);
    QVERIFY2(!image.isNull(), qPrintable(error));
    QCOMPARE(image.size(), QSize(640, 360));
    QCOMPARE(image.format(), QImage::Format_RGBA8888);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    const PixelCounts counts = count_pixels(image);
    QVERIFY2(counts.non_black > 640 * 360 / 10,
             qPrintable(QStringLiteral("non_black=%1").arg(counts.non_black)));
    QVERIFY2(counts.warm > 100,
             qPrintable(QStringLiteral("warm=%1").arg(counts.warm)));
    QVERIFY2(counts.cool > 100,
             qPrintable(QStringLiteral("cool=%1").arg(counts.cool)));
    QVERIFY(image.save(output_dir() + QStringLiteral("/house.png")));
  }

  void flat_wall_differs_from_house() {
    sketchcad::HouseParams house;
    const sketchcad::FacadeLayout house_layout = sketchcad::layout_house(house);
    sketchcad::FacadeParams wall;
    const sketchcad::FacadeLayout wall_layout = sketchcad::layout_facade(wall);
    QVERIFY2(wall_layout.error.empty(), wall_layout.error.c_str());

    QString error;
    const QImage house_image =
        render_house_filament_image(house_layout, 640, 360, QString(), &error);
    QVERIFY2(!house_image.isNull(), qPrintable(error));
    const QImage wall_image =
        render_house_filament_image(wall_layout, 640, 360, QString(), &error);
    QVERIFY2(!wall_image.isNull(), qPrintable(error));
    QVERIFY(house_image != wall_image);
    QVERIFY(wall_image.save(output_dir() + QStringLiteral("/wall.png")));
  }

  void controller_saves_full_size_png() {
    HouseController house;
    QVERIFY(house.filament_available());
    const QString path = output_dir() + QStringLiteral("/controller.png");
    QVERIFY2(house.render_filament(path), qPrintable(house.filament_error()));
    QVERIFY(house.filament_error().isEmpty());
    const QImage image(path);
    QCOMPARE(image.size(), QSize(1600, 900));
  }

  void controller_previews_filament_before_save() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    QVERIFY(!house.preview_url().isEmpty());
    const QImage preview(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!preview.isNull());
    QCOMPARE(preview.size(), QSize(1600, 900));
    const QString path = output_dir() + QStringLiteral("/preview-filament.png");
    QVERIFY2(house.save_preview(path), qPrintable(house.preview_error()));
    const QImage saved(path);
    QVERIFY(!saved.isNull());
    QCOMPARE(saved.size(), QSize(1600, 900));
    house.clear_preview();
    QVERIFY(house.preview_url().isEmpty());
  }

  void rejects_empty_layout_and_bad_hdri() {
    QString error;
    const sketchcad::FacadeLayout empty;
    const QImage no_layout =
        render_house_filament_image(empty, 640, 360, QString(), &error);
    QVERIFY(no_layout.isNull());
    QVERIFY(!error.isEmpty());

    sketchcad::HouseParams house;
    const sketchcad::FacadeLayout layout = sketchcad::layout_house(house);
    error.clear();
    const QImage bad_hdri = render_house_filament_image(
        layout, 640, 360, QStringLiteral("/nonexistent/house.hdr"), &error);
    QVERIFY(bad_hdri.isNull());
    QVERIFY(!error.isEmpty());
  }
};

QTEST_GUILESS_MAIN(HouseFilamentTest)
#include "house_filament_test.moc"
