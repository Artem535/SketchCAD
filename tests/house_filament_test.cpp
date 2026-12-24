#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSize>
#include <QString>
#include <QUrl>
#include <QtTest>

#include "house/house_controller.h"
#include "house/house_filament_abi.h"
#include "house/house_filament_image.h"
#include "house/house_ai_reference.h"
#include "house/house_measurement.h"
#include "sketchcad/facade_layout.h"
#include "sketchcad/house_declarative.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch.h"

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

  void controller_uses_configured_render_size_and_quality() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage draft(QUrl(house.preview_url()).toLocalFile());
    QCOMPARE(draft.size(), QSize(960, 540));
    QVERIFY(house.set_render_quality(2));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage high(QUrl(house.preview_url()).toLocalFile());
    QCOMPARE(high.size(), QSize(960, 540));
    QVERIFY(draft != high);
    QVERIFY(high.save(output_dir() + QStringLiteral("/render-high.png")));
  }

  void judge_quality_is_brighter_than_draft() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage draft(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!draft.isNull());
    QVERIFY(house.set_render_quality(2));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage judged(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!judged.isNull());
    auto mean_luma = [](const QImage& image) {
      double sum = 0.0;
      for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
          const QColor color = image.pixelColor(x, y);
          sum += 0.2126 * color.red() + 0.7152 * color.green() +
                 0.0722 * color.blue();
        }
      }
      return sum / (image.width() * image.height());
    };
    const double draft_luma = mean_luma(draft);
    const double judge_luma = mean_luma(judged);
    QVERIFY2(judge_luma > draft_luma * 1.10,
             qPrintable(QStringLiteral("draft=%1 judge=%2")
                            .arg(draft_luma)
                            .arg(judge_luma)));
  }

  void material_assignment_colors_are_exported() {
    HouseController house;
    const QString declaration = QStringLiteral(
        "house \"material\"\n"
        "units mm\n"
        "footprint 9000 8000\n"
        "walls height 3000 thickness 250 finish brick\n"
        "material wall brick_red\n");
    QVERIFY2(house.apply_ai_declaration(declaration, QStringLiteral("test")),
             qPrintable(house.error()));
    const QString scene = output_dir() + QStringLiteral("/material-scene.json");
    QString error;
    QVERIFY2(house.export_render_scene(scene, &error), qPrintable(error));
    QFile file(scene);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject root = QJsonDocument::fromJson(file.readAll()).object();
    const QJsonArray colors = root.value(QStringLiteral("kind_colors")).toArray();
    QVERIFY(colors.size() > 0);
    QCOMPARE(colors.at(0).toInt(), 0x7d4a3a);
  }

  void material_assignment_colors_affect_window_frames() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    const QString base = QStringLiteral(
        "house \"frames\"\nunits mm\nfootprint 9000 8000\n"
        "walls height 3000 thickness 250 finish plaster\n"
        "window front 1000 1000 1200 1200\n"
        "material window_frame white_paint\n");
    QVERIFY2(house.apply_ai_declaration(base, QStringLiteral("frames")),
             qPrintable(house.error()));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage white(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!white.isNull());
    QString dark = base;
    dark.replace(QStringLiteral("material window_frame white_paint"),
                 QStringLiteral("material window_frame wood_honey"));
    QVERIFY2(house.apply_ai_declaration(dark, QStringLiteral("frames")),
             qPrintable(house.error()));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage wood(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!wood.isNull());
    QVERIFY(white != wood);
  }

  void controller_saves_full_size_png() {
    HouseController house;
    QVERIFY(house.filament_available());
    const QString path = output_dir() + QStringLiteral("/controller.png");
    QVERIFY2(house.render_filament(path), qPrintable(house.filament_error()));
    QVERIFY(house.filament_error().isEmpty());
    const QImage image(path);
    QCOMPARE(image.size(), QSize(1920, 1080));
  }

  void controller_previews_filament_before_save() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    QVERIFY(!house.preview_url().isEmpty());
    const QImage preview(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!preview.isNull());
    QCOMPARE(preview.size(), QSize(1920, 1080));
    const QString path = output_dir() + QStringLiteral("/preview-filament.png");
    QVERIFY2(house.save_preview(path), qPrintable(house.preview_error()));
    const QImage saved(path);
    QVERIFY(!saved.isNull());
    QCOMPARE(saved.size(), QSize(1920, 1080));
    house.clear_preview();
    QVERIFY(house.preview_url().isEmpty());
  }

  void controller_renders_nfs_frame() {
    HouseController house;
    QVERIFY(house.filament_available());
    QCOMPARE(house.batten_type(), QStringLiteral("nfs"));
    QVERIFY(house.set_facade_layer_visible(QStringLiteral("panel"), false));
    QVERIFY(house.set_facade_layer_visible(QStringLiteral("corner"), false));
    QVERIFY(house.set_facade_layer_visible(QStringLiteral("jprofile"), false));
    QVERIFY(house.set_facade_layer_visible(QStringLiteral("dripcap"), false));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(1920, 1080));
    QVERIFY(image.save(output_dir() + QStringLiteral("/nfs-frame.png")));
  }

  void controller_renders_orthogonal_plan_through_filament() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 4000, 0);
    add_line(4000, 0, 4000, 3000);
    add_line(4000, 3000, 0, 3000);
    add_line(0, 3000, 0, 0);
    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(1920, 1080));
    QVERIFY(image.save(output_dir() + QStringLiteral("/plan-filament.png")));

    sketchcad::Sketch diagonal;
    const auto p0 = diagonal.create_point(sketchcad::Position{0, 0});
    const auto p1 = diagonal.create_point(sketchcad::Position{2000, 1000});
    QVERIFY(p0 && p1);
    QVERIFY(diagonal.create_line(*p0, *p1));
    house.set_plan_provider([&diagonal] { return diagonal; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(!house.render_preview(QStringLiteral("filament")));
    QVERIFY(house.preview_error().contains(
        QStringLiteral("plan_render_requires_orthogonal_walls")));
  }

  void controller_renders_l_shaped_plan_facade_through_filament() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 4000, 0);
    add_line(4000, 0, 4000, 2000);
    add_line(4000, 2000, 2000, 2000);
    add_line(2000, 2000, 2000, 4000);
    add_line(2000, 4000, 0, 4000);
    add_line(0, 4000, 0, 0);
    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_plan_facade_enabled(true));
    QVERIFY(house.error().isEmpty());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(1920, 1080));
    QVERIFY(image.save(output_dir() + QStringLiteral("/plan-facade-l.png")));
  }

  void controller_renders_plan_facade_through_filament() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 4000, 0);
    add_line(4000, 0, 4000, 3000);
    add_line(4000, 3000, 0, 3000);
    add_line(0, 3000, 0, 0);
    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(!house.plan_facade_enabled());
    QVERIFY(house.set_plan_facade_enabled(true));
    QVERIFY(house.error().isEmpty());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(1920, 1080));
    QVERIFY(image.save(output_dir() + QStringLiteral("/plan-facade.png")));
  }

  void controller_renders_multi_storey_openings_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":2,"openings":[)"
        R"({"x":1000,"y":900,"width":1200,"height":1200}]})",
        QStringLiteral("two floors with windows")));
    QVERIFY(house.plan_mode());
    QVERIFY(house.set_plan_facade_enabled(false));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage with_openings(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!with_openings.isNull());
    house.clear_openings();
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage without_openings(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!without_openings.isNull());
    QVERIFY(with_openings != without_openings);
    QVERIFY(with_openings.save(output_dir() + QStringLiteral("/plan-openings.png")));
  }

  void controller_renders_ai_house_roof_and_slab_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"openings":[)"
        R"({"x":1000,"y":900,"width":1200,"height":1200}]})",
        QStringLiteral("house from photo")));
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_roof_enabled());
    QVERIFY(house.plan_slab_enabled());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage with_roof(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!with_roof.isNull());
    QVERIFY(house.set_plan_roof_enabled(false));
    QVERIFY(house.set_plan_slab_enabled(false));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage without_roof(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!without_roof.isNull());
    QVERIFY(with_roof != without_roof);
    QVERIFY(with_roof.save(output_dir() + QStringLiteral("/ai-house-roof.png")));
  }

  void controller_renders_s86_concept_with_roof() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/s86-concept.sketchcad"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto decoded =
        sketchcad::decode_project(file.readAll().toStdString());
    if (!std::holds_alternative<sketchcad::ProjectData>(decoded))
      QFAIL("S86 concept does not decode");
    const auto& project = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(project.house.has_value());
    HouseController house;
    QVERIFY(house.filament_available());
    house.set_house_project(project.house);
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_roof_enabled());
    QVERIFY(house.plan_slab_enabled());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QVERIFY(image.save(output_dir() + QStringLiteral("/s86-roof.png")));
  }

  void controller_renders_chimney_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600,"chimney":{"x":7500,"y":4600,)"
        R"("width":600,"depth":600,"height":500}})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_chimney_enabled());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage with_chimney(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!with_chimney.isNull());
    QVERIFY(house.set_plan_chimney(false, 0, 0, 500, 500, 600));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage without_chimney(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!without_chimney.isNull());
    QVERIFY(with_chimney != without_chimney);
    QVERIFY(with_chimney.save(output_dir() + QStringLiteral("/ai-house-chimney.png")));
  }

  void controller_renders_terrace_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600,"terrace":{"side":"front","offset":1000,)"
        R"("width":5000,"depth":3000,"height":2800,"columns":4}})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_terrace_enabled());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage with_terrace(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!with_terrace.isNull());
    QVERIFY(house.set_plan_terrace(false, QStringLiteral("front"), 0, 4000,
                                   3000, 2800, 4));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage without_terrace(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!without_terrace.isNull());
    QVERIFY(with_terrace != without_terrace);
    QVERIFY(with_terrace.save(output_dir() + QStringLiteral("/ai-house-terrace.png")));
  }

  void controller_renders_finish_colors_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,)"
        R"("wall_color":"#c8b89a","roof_color":"#4a3b33",)"
        R"("panel_color":"#e1d2b5"})",
        QStringLiteral("house from the photo")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage colored(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!colored.isNull());
    QVERIFY(house.set_plan_colors(QStringLiteral("#b9ad99"),
                                  QStringLiteral("#a34d3d"),
                                  QStringLiteral("#d9d0bd")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage defaults(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!defaults.isNull());
    QVERIFY(colored != defaults);
    QVERIFY(colored.save(output_dir() + QStringLiteral("/ai-house-colors.png")));
  }

  void controller_renders_wall_finish_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"wall_finish":"plaster"})",
        QStringLiteral("house from the photo")));
    QCOMPARE(house.plan_wall_finish(), QStringLiteral("plaster"));
    QVERIFY(!house.plan_facade_enabled());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage plaster(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!plaster.isNull());
    QVERIFY(house.set_plan_wall_finish(QStringLiteral("brick")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage brick(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!brick.isNull());
    QVERIFY(plaster != brick);
    QVERIFY(plaster.save(output_dir() + QStringLiteral("/ai-house-plaster.png")));
  }

  void controller_renders_gable_roof_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600,"roof_type":"hip"})",
        QStringLiteral("house from the photo")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage hip(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!hip.isNull());
    QVERIFY(house.set_plan_roof_type(QStringLiteral("gable")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage gable(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!gable.isNull());
    QVERIFY(hip != gable);
    QVERIFY(gable.save(output_dir() + QStringLiteral("/ai-house-gable.png")));
  }

  void controller_renders_plinth_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,)"
        R"("wall_finish":"plaster","plinth":{"height":600,"thickness":100,)"
        R"("color":"#5d564c"}})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_plinth_enabled());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage with_plinth(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!with_plinth.isNull());
    QVERIFY(house.set_plan_plinth(false, 600, 100, QStringLiteral("#5d564c")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage without_plinth(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!without_plinth.isNull());
    QVERIFY(with_plinth != without_plinth);
    QVERIFY(with_plinth.save(output_dir() + QStringLiteral("/ai-house-plinth.png")));
  }

  void controller_renders_gutter_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.set_plan_gutter(true));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage with_gutter(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!with_gutter.isNull());
    QVERIFY(house.set_plan_gutter(false));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage without_gutter(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!without_gutter.isNull());
    QVERIFY(with_gutter != without_gutter);
    QVERIFY(with_gutter.save(output_dir() + QStringLiteral("/ai-house-gutter.png")));
  }

  void controller_renders_terrace_details_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":12000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"terrace":{"side":"front",)"
        R"("offset":1000,"width":5000,"depth":3000,"height":2800,)"
        R"("columns":4,"railing":true,"steps":2}})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_terrace_railing());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage details(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!details.isNull());
    QVERIFY(house.set_plan_terrace_railing(false));
    QVERIFY(house.set_plan_terrace_steps(0));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage plain(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!plain.isNull());
    QVERIFY(details != plain);
    QVERIFY(details.save(output_dir() + QStringLiteral("/ai-house-terrace-details.png")));
  }

  void controller_renders_accent_wall_through_filament() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"wall_finish":"plaster",)"
        R"("accent":{"side":"front","finish":"stone","color":"#7a6b5a"}})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.set_plan_accent(QStringLiteral("front"),
                                  QStringLiteral("stone"),
                                  QStringLiteral("#7a6b5a")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage accent(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!accent.isNull());
    QVERIFY(house.set_plan_accent(QStringLiteral("none"),
                                  QStringLiteral("stone"),
                                  QStringLiteral("#7a6b5a")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage plain(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!plain.isNull());
    QVERIFY(accent != plain);
    QVERIFY(accent.save(output_dir() + QStringLiteral("/ai-house-accent.png")));
  }

  void controller_preview_follows_view_preset_without_view() {
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(960, 540));
    QVERIFY(house.set_render_quality(0));
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.set_view_preset(QStringLiteral("iso")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage right(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!right.isNull());
    QVERIFY(house.set_view_preset(QStringLiteral("iso_left")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage left(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!left.isNull());
    QVERIFY(right != left);
  }

  void reference_l_shaped_house_renders() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/photo-house-l-plan.sketchcad"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto decoded =
        sketchcad::decode_project(file.readAll().toStdString());
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& project = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(project.house.has_value());
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    house.set_house_project(project.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QVERIFY(image.save(output_dir() +
                       QStringLiteral("/photo-house-l-plan.png")));
    const QString referencePath =
        QStringLiteral(SKETCHCAD_SOURCE_DIR) +
        QStringLiteral("/examples/photo-house-reference-photo.png");
    QVERIFY(QFileInfo::exists(referencePath));
    QVERIFY(house.set_reference_photo(referencePath));
    QVERIFY2(house.save_reference_comparison(
                 output_dir() + QStringLiteral("/photo-house-l-comparison.png")),
             qPrintable(house.preview_error()));
    const QImage comparison(
        output_dir() + QStringLiteral("/photo-house-l-comparison.png"));
    QVERIFY(!comparison.isNull());
    QVERIFY(comparison.width() > comparison.height());
  }

  void declarative_gable_carport_house_renders() {
    QFile source(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                 QStringLiteral("/examples/photo-house-gable-carport.house"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto compiled =
        sketchcad::compile_house_declaration(source.readAll().toStdString());
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QVERIFY(image.save(output_dir() +
                       QStringLiteral("/photo-house-declarative.png")));
    const QString reference_path =
        QStringLiteral(SKETCHCAD_SOURCE_DIR) +
        QStringLiteral("/examples/photo-house-gable-carport-photo.png");
    QVERIFY(QFileInfo::exists(reference_path));
    QVERIFY(house.set_reference_photo(reference_path));
    QVERIFY2(house.save_reference_comparison(
                 output_dir() +
                 QStringLiteral("/photo-house-declarative-comparison.png")),
             qPrintable(house.preview_error()));
  }

  void declarative_gable_carport_house_front_renders() {
    QFile source(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                 QStringLiteral("/examples/photo-house-gable-carport.house"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto compiled =
        sketchcad::compile_house_declaration(source.readAll().toStdString());
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.set_view_preset(QStringLiteral("front")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QVERIFY(image.save(output_dir() +
                       QStringLiteral("/photo-house-declarative-front.png")));
  }

  void simple_two_story_baseline_renders() {
    QFile source(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                 QStringLiteral("/examples/simple-two-story.house"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto compiled =
        sketchcad::compile_house_declaration(source.readAll().toStdString());
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QVERIFY(image.save(output_dir() +
                       QStringLiteral("/simple-two-story.png")));
  }

  void two_storey_house_renders_and_compares_with_reference() {
    QFile source(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                 QStringLiteral("/examples/photo-house-two-story.house"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto compiled =
        sketchcad::compile_house_declaration(source.readAll().toStdString());
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QCOMPARE(house.plan_opening_cut_count(), 7);
    QCOMPARE(house.plan_wall_finish(), QStringLiteral("siding"));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QVERIFY(image.save(output_dir() +
                       QStringLiteral("/photo-house-two-story.png")));
    const QString reference_path =
        QStringLiteral(SKETCHCAD_SOURCE_DIR) +
        QStringLiteral("/examples/photo-house-two-story-photo.png");
    QVERIFY(QFileInfo::exists(reference_path));
    QVERIFY(house.set_reference_photo(reference_path));
    QVERIFY2(house.save_reference_comparison(
                 output_dir() +
                 QStringLiteral("/photo-house-two-story-comparison.png")),
             qPrintable(house.preview_error()));
  }

  void reference_gable_carport_house_renders() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/photo-house-gable-carport.sketchcad"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const auto decoded =
        sketchcad::decode_project(file.readAll().toStdString());
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& project = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(project.house.has_value());
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    house.set_house_project(project.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QVERIFY(image.save(output_dir() +
                       QStringLiteral("/photo-house-gable-carport.png")));
    const QString referencePath =
        QStringLiteral(SKETCHCAD_SOURCE_DIR) +
        QStringLiteral("/examples/photo-house-gable-carport-photo.png");
    QVERIFY(QFileInfo::exists(referencePath));
    QVERIFY(house.set_reference_photo(referencePath));
    QVERIFY2(house.save_reference_comparison(
                 output_dir() +
                 QStringLiteral("/photo-house-gable-carport-comparison.png")),
             qPrintable(house.preview_error()));
    const QImage comparison(
        output_dir() +
        QStringLiteral("/photo-house-gable-carport-comparison.png"));
    QVERIFY(!comparison.isNull());
    QVERIFY(comparison.width() > comparison.height());
  }

  void component_house_reference_renders() {
    const std::string declaration =
        sketchcad::house_ai::house_decl_reference_text("component_house");
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.set_view_preset(QStringLiteral("photo_left")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    const PixelCounts counts = count_pixels(image);
    QVERIFY2(counts.non_black > 1000,
             qPrintable(QStringLiteral("non_black=%1").arg(counts.non_black)));
    QVERIFY(image.save(output_dir() + QStringLiteral("/component-house.png")));
  }

  void measurement_baseline_house_renders() {
    sketchcad::house_ai::HouseMeasurementBrief brief;
    brief.width = 6000.0;
    brief.depth = 8000.0;
    brief.wall_height = 3000.0;
    brief.storeys = 1;
    brief.roof_kind = "gable";
    brief.roof_rise = 1400.0;
    brief.roof_overhang = 400.0;
    brief.facade = "siding";
    brief.window_count = 2;
    brief.window_width = 1300.0;
    brief.window_height = 1200.0;
    brief.door_count = 1;
    brief.door_width = 950.0;
    brief.door_height = 2050.0;
    const std::string declaration =
        sketchcad::house_ai::house_declaration_from_measurements(brief);
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.set_view_preset(QStringLiteral("photo_left")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    const PixelCounts counts = count_pixels(image);
    QVERIFY2(counts.non_black > 1000,
             qPrintable(QStringLiteral("non_black=%1").arg(counts.non_black)));
    QVERIFY(image.save(output_dir() + QStringLiteral("/measurement-baseline.png")));
  }

  void component_only_house_renders() {
    const std::string declaration =
        sketchcad::house_ai::house_decl_reference_text("component_only");
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
    QVERIFY(compiled.house.levels.empty());
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.component_mode());
    QVERIFY(house.set_view_preset(QStringLiteral("photo_left")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    const PixelCounts counts = count_pixels(image);
    QVERIFY2(counts.non_black > 1000,
             qPrintable(QStringLiteral("non_black=%1").arg(counts.non_black)));
    HouseController facade;
    QVERIFY(facade.filament_available());
    QVERIFY(facade.set_render_size(1280, 720));
    QVERIFY(facade.set_render_quality(1));
    QVERIFY2(facade.render_preview(QStringLiteral("filament")),
             qPrintable(facade.preview_error()));
    const QImage facade_image(QUrl(facade.preview_url()).toLocalFile());
    QVERIFY(!facade_image.isNull());
    QVERIFY2(image != facade_image,
             "component-only render fell back to the flat facade");
    QVERIFY(image.save(output_dir() + QStringLiteral("/component-only-house.png")));
  }

  void reference_photo_house_fixture_renders() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/photo-house-reference.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    HouseController house;
    QVERIFY(house.filament_available());
    QVERIFY(house.set_render_size(1280, 720));
    QVERIFY(house.set_render_quality(1));
    QVERIFY2(house.apply_ai_plan(QString::fromUtf8(file.readAll()),
                                 QStringLiteral("эталонное фото")),
             qPrintable(house.ai_error()));
    QVERIFY(house.set_view_preset(QStringLiteral("iso_left")));
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QVERIFY(image.save(output_dir() + QStringLiteral("/photo-house-reference.png")));
    QImage reference(320, 240, QImage::Format_RGB32);
    reference.fill(QColor(QStringLiteral("#d9c7a8")));
    const QString referencePath =
        output_dir() + QStringLiteral("/photo-house-reference-ref.png");
    QVERIFY(reference.save(referencePath));
    QVERIFY(house.set_reference_photo(referencePath));
    QVERIFY2(house.save_reference_comparison(
                 output_dir() + QStringLiteral("/photo-house-comparison.png")),
             qPrintable(house.preview_error()));
    const QImage comparison(
        output_dir() + QStringLiteral("/photo-house-comparison.png"));
    QVERIFY(!comparison.isNull());
    QVERIFY(comparison.width() > comparison.height());
  }

  void controller_renders_ai_house_through_filament() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":2})",
        QStringLiteral("house from drawing")));
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_facade_enabled());
    QVERIFY2(house.render_preview(QStringLiteral("filament")),
             qPrintable(house.preview_error()));
    const QImage image(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(1920, 1080));
    QVERIFY(image.save(output_dir() + QStringLiteral("/ai-house.png")));
  }

  void renders_with_explicit_viewport_cameras() {
    sketchcad::HouseParams house;
    const sketchcad::FacadeLayout layout = sketchcad::layout_house(house);
    QString error;
    const QImage fixed =
        render_house_filament_image(layout, 640, 360, QString(), &error);
    QVERIFY2(!fixed.isNull(), qPrintable(error));

    SketchcadFilamentCamera camera{};
    camera.orthographic = 1;
    camera.eye[0] = 9000;
    camera.eye[1] = 5000;
    camera.eye[2] = 18000;
    camera.center[0] = 3000;
    camera.center[1] = 1500;
    camera.center[2] = 4000;
    camera.up[0] = 0;
    camera.up[1] = 1;
    camera.up[2] = 0;
    camera.ortho_height = 9000;
    camera.near_plane = 1;
    camera.far_plane = 100000;
    camera.background[0] = 0.2;
    camera.background[1] = 0.25;
    camera.background[2] = 0.3;
    const QImage orthographic = render_house_filament_image(
        layout, 640, 360, QString(), &error, &camera);
    QVERIFY2(!orthographic.isNull(), qPrintable(error));
    QVERIFY(orthographic != fixed);

    camera.orthographic = 0;
    camera.fov_y = 40;
    const QImage perspective = render_house_filament_image(
        layout, 640, 360, QString(), &error, &camera);
    QVERIFY2(!perspective.isNull(), qPrintable(error));
    QVERIFY(perspective != orthographic);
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
