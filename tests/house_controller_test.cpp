#include <QtTest>

#include <cmath>

#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include "plugins/plugin_registry.h"
#include "house/house_ai_reference.h"
#include "house/house_measurement.h"
#include "house/house_controller.h"

#include "sketchcad/house_shell_polygon.h"
#include "house/house_plugin.h"
#include "materials/materials_controller.h"
#include "materials/materials_plugin.h"
#include "sketchcad/house_declarative.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch.h"

class HouseControllerTest : public QObject {
  Q_OBJECT
 private slots:
  void plan_object_parameters_expose_computed_values() {
    HouseController house;
    sketchcad::Sketch plan;
    QVERIFY(plan.create_rectangle({0, 0}, 6000, 4000));
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.add_plan_object(QStringLiteral("window"), 0, 1000.0,
                                  1400.0, 1200.0, 900.0));
    QVERIFY(house.set_plan_object_override(0, QStringLiteral("columns"),
                                           QStringLiteral("3")));
    const QVariantList parameters = house.plan_object_parameters(0);
    bool found_computed = false;
    for (const QVariant& entry : parameters) {
      const QVariantMap parameter = entry.toMap();
      if (parameter.value(QStringLiteral("id")).toString() ==
          QStringLiteral("bars_vertical")) {
        found_computed = true;
        QCOMPARE(parameter.value(QStringLiteral("value")).toDouble(), 2.0);
        QCOMPARE(parameter.value(QStringLiteral("role")).toString(),
                 QStringLiteral("derived"));
      }
      if (parameter.value(QStringLiteral("id")).toString() ==
          QStringLiteral("columns")) {
        QCOMPARE(parameter.value(QStringLiteral("override")).toString(),
                 QStringLiteral("3"));
        QCOMPARE(parameter.value(QStringLiteral("value")).toDouble(), 3.0);
      }
    }
    QVERIFY(found_computed);
  }

  void plan_object_override_validates_and_clears() {
    HouseController house;
    sketchcad::Sketch plan;
    QVERIFY(plan.create_rectangle({0, 0}, 6000, 4000));
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.add_plan_object(QStringLiteral("window"), 0, 1000.0,
                                  1400.0, 1200.0, 900.0));
    QVERIFY(house.set_plan_object_override(0, QStringLiteral("columns"),
                                           QStringLiteral("3")));
    QCOMPARE(house.plan_objects().front().toMap()
                 .value(QStringLiteral("overrides")).toMap()
                 .value(QStringLiteral("columns")).toString(),
             QStringLiteral("3"));
    QVERIFY(!house.set_plan_object_override(0, QStringLiteral("half_width"),
                                            QStringLiteral("700")));
    QVERIFY(!house.set_plan_object_override(0, QStringLiteral("missing"),
                                            QStringLiteral("1")));
    QVERIFY(house.set_plan_object_override(0, QStringLiteral("columns"),
                                           QString()));
    QVERIFY(house.plan_objects().front().toMap()
                .value(QStringLiteral("overrides")).toMap().isEmpty());
  }

  void object_library_loads_parameter_metadata_from_files() {
    HouseController house;
    const QVariantList library = house.object_library();
    QVariantList window_parameters;
    for (const QVariant& entry : library) {
      const QVariantMap item = entry.toMap();
      if (item.value(QStringLiteral("id")).toString() ==
          QStringLiteral("window")) {
        window_parameters = item.value(QStringLiteral("parameters")).toList();
      }
    }
    QVERIFY(!window_parameters.isEmpty());
    bool columns_favorite = false;
    bool half_width_derived = false;
    bool depth_advanced = false;
    for (const QVariant& entry : window_parameters) {
      const QVariantMap parameter = entry.toMap();
      const QString id = parameter.value(QStringLiteral("id")).toString();
      if (id == QStringLiteral("columns")) {
        columns_favorite = parameter.value(QStringLiteral("favorite")).toBool();
        QCOMPARE(parameter.value(QStringLiteral("default")).toDouble(), 2.0);
      }
      if (id == QStringLiteral("half_width")) {
        half_width_derived =
            parameter.value(QStringLiteral("role")).toString() ==
            QStringLiteral("derived");
      }
      if (id == QStringLiteral("depth")) {
        depth_advanced =
            !parameter.value(QStringLiteral("favorite")).toBool();
      }
    }
    QVERIFY(columns_favorite);
    QVERIFY(half_width_derived);
    QVERIFY(depth_advanced);
  }

  void object_library_exposes_plugin_catalog() {
    HouseController house;
    const QVariantList library = house.object_library();
    QVERIFY(!library.isEmpty());
    QVariantMap window;
    for (const QVariant& value : library) {
      const QVariantMap item = value.toMap();
      if (item.value(QStringLiteral("id")).toString() ==
          QStringLiteral("window")) {
        window = item;
        break;
      }
    }
    QVERIFY(!window.isEmpty());
    QCOMPARE(window.value(QStringLiteral("title")).toString(),
             QStringLiteral("Окно"));
    QCOMPARE(window.value(QStringLiteral("family")).toString(),
             QStringLiteral("opening"));
    QCOMPARE(window.value(QStringLiteral("placement")).toString(),
             QStringLiteral("wall"));
    QCOMPARE(window.value(QStringLiteral("symbol")).toString(),
             QStringLiteral("window"));
    QCOMPARE(window.value(QStringLiteral("builder")).toString(),
             QStringLiteral("window"));
    QCOMPARE(window.value(QStringLiteral("source")).toString(),
             QStringLiteral("house-objects/window.sketchcad"));
    QVERIFY(window.value(QStringLiteral("cuts_opening")).toBool());
    QVERIFY(!window.value(QStringLiteral("parameters")).toList().isEmpty());
  }

  void plan_levels_add_and_switch() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 3000, 0);
    add_line(3000, 0, 3000, 2000);

    HouseController house;
    sketchcad::Sketch active = plan;
    house.set_plan_provider([&active] { return active; });
    house.set_plan_loader([&](const sketchcad::Sketch& next) {
      active = next;
      house.refresh_plan();
      return true;
    });
    QVERIFY(house.use_current_sketch_as_plan());
    QCOMPARE(house.plan_level_count(), 1);
    QCOMPARE(house.active_plan_level(), 0);
    const int walls = house.plan_wall_count();

    QVERIFY(house.add_plan_level());
    QCOMPARE(house.plan_level_count(), 2);
    QCOMPARE(house.active_plan_level(), 1);
    QCOMPARE(house.plan_wall_count(), walls);
    QVERIFY(house.set_active_plan_level(0));
    QCOMPARE(house.active_plan_level(), 0);
    QVERIFY(house.rename_active_plan_level(QStringLiteral("Первый")));
    QCOMPARE(house.active_plan_name(), QStringLiteral("Первый"));
    QVERIFY(house.remove_active_plan_level());
    QCOMPARE(house.plan_level_count(), 1);
    QVERIFY(!house.remove_active_plan_level());
    QCOMPARE(house.error(), QStringLiteral("plan_last_level"));
    QVERIFY(!house.set_active_plan_level(9));
  }

  void file_gable_roof_suppresses_auto_plan_roof() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 6000, 0);
    add_line(6000, 0, 6000, 8000);
    add_line(6000, 8000, 0, 8000);
    add_line(0, 8000, 0, 0);
    sketchcad::HouseProject project;
    sketchcad::HouseLevel level;
    level.plan = plan;
    level.height = 3000.0;
    level.wall_thickness = 250.0;
    project.levels.push_back(level);
    project.active_level = 0;
    project.settings.roof_enabled = true;
    project.settings.roof_type = "gable";
    project.settings.roof_height = 4000.0;
    project.settings.roof_overhang = 500.0;

    HouseController auto_roof;
    auto_roof.set_house_project(project);
    QVERIFY(auto_roof.error().isEmpty());
    const int auto_components = auto_roof.component_count();

    sketchcad::HouseProject explicit_project = project;
    sketchcad::HousePlanObject roof;
    roof.type_id = "roof_gable_y";
    roof.x = 3000.0;
    roof.y = 4000.0;
    roof.width = 7000.0;
    roof.depth = 9000.0;
    roof.height = 4000.0;
    roof.sill = 3000.0;
    roof.parameter_overrides = {{"width", "6000"},
                                {"depth", "8000"},
                                {"height", "4000"},
                                {"overhang", "500"},
                                {"thickness", "180"}};
    explicit_project.levels.front().objects.push_back(roof);
    HouseController explicit_roof;
    explicit_roof.set_house_project(explicit_project);
    QVERIFY(explicit_roof.error().isEmpty());
    QCOMPARE(explicit_roof.component_count(), auto_components - 1);
  }

  void gable_infill_is_part_of_wall_and_receives_upper_window() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 6000, 0);
    add_line(6000, 0, 6000, 8000);
    add_line(6000, 8000, 0, 8000);
    add_line(0, 8000, 0, 0);
    sketchcad::HouseProject project;
    sketchcad::HouseLevel level;
    level.plan = plan;
    level.height = 3000.0;
    level.wall_thickness = 250.0;
    project.levels.push_back(level);
    project.active_level = 0;

    HouseController base;
    base.set_house_project(project);
    QVERIFY(base.plan_mode());
    QVERIFY(base.error().isEmpty());
    const int base_components = base.component_count();

    sketchcad::HousePlanObject gable;
    gable.type_id = "gable_infill";
    gable.wall = 0;
    gable.offset = 0.0;
    gable.width = 6000.0;
    gable.height = 4000.0;
    gable.sill = 3000.0;
    gable.label = "Фронтон";

    sketchcad::HousePlanObject window;
    window.type_id = "window";
    window.wall = 0;
    window.offset = 2000.0;
    window.width = 1200.0;
    window.height = 1600.0;
    window.sill = 3100.0;
    window.label = "Окно фронтона";

    sketchcad::HouseProject gable_only = project;
    gable_only.levels.front().objects.push_back(gable);
    HouseController with_gable;
    with_gable.set_house_project(gable_only);
    QVERIFY(with_gable.plan_mode());
    QVERIFY(with_gable.error().isEmpty());
    QCOMPARE(with_gable.component_count(), base_components);

    sketchcad::HouseProject window_only = project;
    window_only.levels.front().objects.push_back(window);
    HouseController with_window;
    with_window.set_house_project(window_only);
    QVERIFY(with_window.error().isEmpty());
    const int window_components = with_window.component_count();

    sketchcad::HouseProject both = project;
    both.levels.front().objects.push_back(gable);
    both.levels.front().objects.push_back(window);
    HouseController with_both;
    with_both.set_house_project(both);
    QVERIFY(with_both.error().isEmpty());
    QCOMPARE(with_both.plan_opening_cut_count(), 1);
    QCOMPARE(with_both.component_count(), window_components);
  }

  void plan_object_api_adds_and_removes_window() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 6000, 0);
    add_line(6000, 0, 6000, 8000);
    add_line(6000, 8000, 0, 8000);
    add_line(0, 8000, 0, 0);
    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    const int before = house.component_count();
    QVERIFY(house.add_plan_object(QStringLiteral("window"), 0, 1000.0, 1400.0,
                                  1200.0, 900.0, QStringLiteral("Окно")));
    QVERIFY(house.error().isEmpty());
    QCOMPARE(house.plan_objects().size(), 1);
    const QVariantMap object = house.plan_objects().front().toMap();
    QCOMPARE(object.value(QStringLiteral("type_id")).toString(),
             QStringLiteral("window"));
    QCOMPARE(object.value(QStringLiteral("wall")).toInt(), 0);
    QCOMPARE(object.value(QStringLiteral("label")).toString(),
             QStringLiteral("Окно"));
    QVERIFY(house.geometry_ready());
    QVERIFY(house.component_count() > before);
    QCOMPARE(house.plan_opening_cut_count(), 1);
    QVERIFY(house.remove_plan_object(0));
    QCOMPARE(house.plan_opening_cut_count(), 0);
    QVERIFY(house.error().isEmpty());
    QCOMPARE(house.plan_objects().size(), 0);
    QCOMPARE(house.component_count(), before);
  }

  void plan_floor_object_api_adds_column() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 6000, 0);
    add_line(6000, 0, 6000, 8000);
    add_line(6000, 8000, 0, 8000);
    add_line(0, 8000, 0, 0);
    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    const int before = house.component_count();
    QVERIFY(house.add_floor_plan_object(QStringLiteral("column"), 1000.0,
                                        2000.0, 250.0, 250.0, 3000.0, 0.0,
                                        QStringLiteral("Колонна")));
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QCOMPARE(house.plan_objects().size(), 1);
    QVERIFY(house.geometry_ready());
    QVERIFY(house.component_count() > before);
    QVERIFY(house.remove_plan_object(0));
    QCOMPARE(house.plan_objects().size(), 0);
    QCOMPARE(house.component_count(), before);
  }

  void plan_object_api_rejects_invalid_placement() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 6000, 0);
    add_line(6000, 0, 6000, 8000);
    add_line(6000, 8000, 0, 8000);
    add_line(0, 8000, 0, 0);
    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(!house.add_plan_object(QStringLiteral("window"), 99, 1000.0,
                                   1400.0, 1200.0, 900.0));
    QVERIFY(!house.error().isEmpty());
    QVERIFY(!house.add_plan_object(QStringLiteral("window"), 0, 5900.0,
                                   1400.0, 1200.0, 900.0));
    QVERIFY(!house.error().isEmpty());
    QVERIFY(!house.add_plan_object(QStringLiteral("column"), -1, 0.0, 250.0,
                                   3000.0, 0.0));
    QVERIFY(!house.error().isEmpty());
    QCOMPARE(house.plan_objects().size(), 0);
  }

  void plan_file_object_adds_geometry_component() {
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
    sketchcad::HouseProject project;
    sketchcad::HouseLevel level;
    level.plan = plan;
    project.levels.push_back(level);
    project.active_level = 0;
    HouseController baseline;
    baseline.set_house_project(project);
    QVERIFY(baseline.plan_mode());
    QVERIFY(baseline.geometry_ready());
    const int before = baseline.component_count();

    sketchcad::HousePlanObject window;
    window.type_id = "window";
    window.wall = 0;
    window.offset = 500.0;
    window.width = 1400.0;
    window.height = 1200.0;
    window.sill = 900.0;
    project.levels[0].objects.push_back(window);
    HouseController with_object;
    with_object.set_house_project(project);
    QVERIFY(with_object.plan_mode());
    QVERIFY(with_object.error().isEmpty());
    QVERIFY(with_object.geometry_ready());
    QVERIFY(with_object.component_count() > before);
  }

  void plan_from_current_sketch_builds_walls() {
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
    QVERIFY(house.plan_source_available());
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.plan_mode());
    QCOMPARE(house.plan_wall_count(), 4);
    QVERIFY(house.geometry_ready());
    QCOMPARE(house.component_count(), 1);
    QVERIFY(house.error().isEmpty());

    add_line(500, 0, 500, 1000);
    house.refresh_plan();
    QCOMPARE(house.plan_wall_count(), 5);
    QVERIFY(house.error().isEmpty());

    QVERIFY(!house.render_preview(QStringLiteral("axonometric")));
    QCOMPARE(house.preview_error(), QStringLiteral("plan_render_not_supported"));

    QVERIFY(house.clear_plan());
    QVERIFY(!house.plan_mode());
    QCOMPARE(house.batten_count(), 19);
    QVERIFY(house.geometry_ready());
  }

  void plan_roof_builds_only_for_single_rectangular_floor() {
    sketchcad::Sketch rectangle;
    const auto add_line = [](sketchcad::Sketch& plan, double x0, double y0,
                             double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      if (!a || !b) return false;
      return plan.create_line(*a, *b).has_value();
    };
    QVERIFY(add_line(rectangle, 0, 0, 15000, 0));
    QVERIFY(add_line(rectangle, 15000, 0, 15000, 9200));
    QVERIFY(add_line(rectangle, 15000, 9200, 0, 9200));
    QVERIFY(add_line(rectangle, 0, 9200, 0, 0));

    HouseController house;
    house.set_plan_provider([&rectangle] { return rectangle; });
    QVERIFY(house.use_current_sketch_as_plan());
    QCOMPARE(house.component_count(), 1);
    QVERIFY(!house.plan_roof_enabled());
    QCOMPARE(house.component_count(), 1);
    QVERIFY(house.set_plan_roof_enabled(true));
    QVERIFY(house.plan_roof_enabled());
    QVERIFY(house.error().isEmpty());
    QCOMPARE(house.component_count(), 3);
    QVERIFY(house.set_plan_roof_enabled(false));
    QCOMPARE(house.component_count(), 1);

    sketchcad::Sketch two_levels = rectangle;
    house.set_plan_provider([&two_levels] { return two_levels; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.add_plan_level());
    QVERIFY(house.set_plan_roof_enabled(true));
    QCOMPARE(house.error(), QStringLiteral("plan_roof_requires_rectangular_plan"));
    QVERIFY(house.geometry_ready());
  }

  void plan_roof_covers_l_shaped_plan() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(4500, 0, 12000, 0);
    add_line(12000, 0, 12000, 8000);
    add_line(12000, 8000, 0, 8000);
    add_line(0, 8000, 0, 2500);
    add_line(0, 2500, 4500, 2500);
    add_line(4500, 2500, 4500, 0);
    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_plan_roof_enabled(true));
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.geometry_ready());
    QVERIFY(house.component_count() > 1);
  }

  void plan_openings_are_applied_to_walls_and_facade() {
    sketchcad::Sketch rectangle;
    const auto add_line = [](sketchcad::Sketch& plan, double x0, double y0,
                             double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      if (!a || !b) return false;
      return plan.create_line(*a, *b).has_value();
    };
    QVERIFY(add_line(rectangle, 0, 0, 15000, 0));
    QVERIFY(add_line(rectangle, 15000, 0, 15000, 9200));
    QVERIFY(add_line(rectangle, 15000, 9200, 0, 9200));
    QVERIFY(add_line(rectangle, 0, 9200, 0, 0));
    QVERIFY(add_line(rectangle, 7000, 0, 7000, 9200));
    HouseController house;
    house.set_plan_provider([&rectangle] { return rectangle; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_plan_facade_enabled(true));
    const int before = house.component_count();
    QVERIFY(house.add_opening(1000, 900, 1200, 1200));
    QTRY_COMPARE(house.openings().size(), 1);
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.component_count() > before);
    house.clear_openings();
    QCOMPARE(house.openings().size(), 0);
  }

  void plan_openings_add_window_and_door_inserts() {
    sketchcad::Sketch rectangle;
    const auto add_line = [](sketchcad::Sketch& plan, double x0, double y0,
                             double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      if (!a || !b) return false;
      return plan.create_line(*a, *b).has_value();
    };
    QVERIFY(add_line(rectangle, 0, 0, 6000, 0));
    QVERIFY(add_line(rectangle, 6000, 0, 6000, 8000));
    QVERIFY(add_line(rectangle, 6000, 8000, 0, 8000));
    QVERIFY(add_line(rectangle, 0, 8000, 0, 0));
    HouseController house;
    house.set_plan_provider([&rectangle] { return rectangle; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(!house.plan_facade_enabled());
    const int before = house.component_count();
    QVERIFY(house.add_opening(1000, 900, 1200, 1200));
    QTRY_COMPARE(house.openings().size(), 1);
    QVERIFY(house.error().isEmpty());
    QCOMPARE(house.component_count(), before + 3);
    QVERIFY(house.add_opening(4000, 0, 900, 2100));
    QTRY_COMPARE(house.openings().size(), 2);
    QVERIFY(house.error().isEmpty());
    QCOMPARE(house.component_count(), before + 3);
    house.clear_openings();
    QCOMPARE(house.component_count(), before);
  }

  void plan_slab_builds_base_for_rectangular_floor() {
    sketchcad::Sketch rectangle;
    const auto add_line = [](sketchcad::Sketch& plan, double x0, double y0,
                             double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      if (!a || !b) return false;
      return plan.create_line(*a, *b).has_value();
    };
    QVERIFY(add_line(rectangle, 0, 0, 15000, 0));
    QVERIFY(add_line(rectangle, 15000, 0, 15000, 9200));
    QVERIFY(add_line(rectangle, 15000, 9200, 0, 9200));
    QVERIFY(add_line(rectangle, 0, 9200, 0, 0));
    HouseController house;
    house.set_plan_provider([&rectangle] { return rectangle; });
    QVERIFY(house.use_current_sketch_as_plan());
    QCOMPARE(house.component_count(), 1);
    QVERIFY(!house.plan_slab_enabled());
    QVERIFY(house.set_plan_slab_enabled(true));
    QVERIFY(house.plan_slab_enabled());
    QVERIFY(house.error().isEmpty());
    QCOMPARE(house.component_count(), 2);
    QVERIFY(house.set_plan_roof_enabled(true));
    QCOMPARE(house.component_count(), 4);
    QVERIFY(house.set_plan_slab_enabled(false));
    QCOMPARE(house.component_count(), 3);

    QVERIFY(house.add_plan_level());
    QVERIFY(house.set_plan_slab_enabled(true));
    QCOMPARE(house.error(), QStringLiteral("plan_slab_requires_rectangular_plan"));
    QVERIFY(house.geometry_ready());
  }

  void plan_facade_requires_rectangular_level() {
    sketchcad::Sketch rectangle;
    const auto add_line = [](sketchcad::Sketch& plan, double x0, double y0,
                             double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      if (!a || !b) return false;
      return plan.create_line(*a, *b).has_value();
    };
    QVERIFY(add_line(rectangle, 0, 0, 4000, 0));
    QVERIFY(add_line(rectangle, 4000, 0, 4000, 3000));
    QVERIFY(add_line(rectangle, 4000, 3000, 0, 3000));
    QVERIFY(add_line(rectangle, 0, 3000, 0, 0));

    HouseController house;
    house.set_plan_provider([&rectangle] { return rectangle; });
    QVERIFY(house.use_current_sketch_as_plan());
    QCOMPARE(house.component_count(), 1);
    QVERIFY(!house.plan_facade_enabled());
    QVERIFY(house.set_plan_facade_enabled(true));
    QVERIFY(house.plan_facade_enabled());
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.component_count() > 1);
    QVERIFY(house.geometry_ready());
    QVERIFY(house.set_plan_facade_enabled(false));
    QCOMPARE(house.component_count(), 1);

    sketchcad::Sketch triangle;
    QVERIFY(add_line(triangle, 0, 0, 3000, 0));
    QVERIFY(add_line(triangle, 3000, 0, 0, 2000));
    QVERIFY(add_line(triangle, 0, 2000, 0, 0));
    house.set_plan_provider([&triangle] { return triangle; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_plan_facade_enabled(true));
    QCOMPARE(house.error(), QStringLiteral("plan_facade_requires_orthogonal_walls"));
    QCOMPARE(house.component_count(), 1);
    QVERIFY(house.geometry_ready());

    sketchcad::Sketch l_shape;
    QVERIFY(add_line(l_shape, 0, 0, 4000, 0));
    QVERIFY(add_line(l_shape, 4000, 0, 4000, 2000));
    QVERIFY(add_line(l_shape, 4000, 2000, 2000, 2000));
    QVERIFY(add_line(l_shape, 2000, 2000, 2000, 4000));
    QVERIFY(add_line(l_shape, 2000, 4000, 0, 4000));
    QVERIFY(add_line(l_shape, 0, 4000, 0, 0));
    house.set_plan_provider([&l_shape] { return l_shape; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_plan_facade_enabled(true));
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.component_count() > 1);
    QVERIFY(house.geometry_ready());
  }

  void facade_settings_survive_house_project_roundtrip() {
    sketchcad::Sketch rectangle;
    const auto add_line = [&rectangle](double x0, double y0, double x1,
                                       double y1) {
      const auto a = rectangle.create_point(sketchcad::Position{x0, y0});
      const auto b = rectangle.create_point(sketchcad::Position{x1, y1});
      if (!a || !b) return false;
      return rectangle.create_line(*a, *b).has_value();
    };
    QVERIFY(add_line(0, 0, 8000, 0));
    QVERIFY(add_line(8000, 0, 8000, 6000));
    QVERIFY(add_line(8000, 6000, 0, 6000));
    QVERIFY(add_line(0, 6000, 0, 0));
    HouseController house;
    house.set_plan_provider([&rectangle] { return rectangle; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_batten_type(QStringLiteral("wood")));
    QVERIFY(house.set_parameter(QStringLiteral("panel_length"), 1200.0));
    const auto saved = house.house_project();
    QVERIFY(saved.has_value());
    QCOMPARE(saved->facade.batten_type, std::string("wood"));
    QCOMPARE(saved->facade.params.metal_profile, false);
    house.clear_plan();
    house.set_house_project(saved);
    QCOMPARE(house.batten_type(), QStringLiteral("wood"));
    QCOMPARE(house.parameters().value(QStringLiteral("batten_width")).toDouble(),
             45.0);
    QCOMPARE(house.parameters().value(QStringLiteral("panel_length")).toDouble(),
             1200.0);
  }

  void concept_settings_survive_house_project_roundtrip() {
    sketchcad::Sketch rectangle;
    const auto add_line = [&rectangle](double x0, double y0, double x1,
                                       double y1) {
      const auto a = rectangle.create_point(sketchcad::Position{x0, y0});
      const auto b = rectangle.create_point(sketchcad::Position{x1, y1});
      if (!a || !b) return false;
      return rectangle.create_line(*a, *b).has_value();
    };
    QVERIFY(add_line(0, 0, 15000, 0));
    QVERIFY(add_line(15000, 0, 15000, 9200));
    QVERIFY(add_line(15000, 9200, 0, 9200));
    QVERIFY(add_line(0, 9200, 0, 0));
    HouseController house;
    house.set_plan_provider([&rectangle] { return rectangle; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_plan_roof_enabled(true));
    QVERIFY(house.set_plan_slab_enabled(true));
    QVERIFY(house.set_plan_facade_enabled(true));
    QVERIFY(house.add_opening(1000, 900, 1200, 1200));
    const auto saved = house.house_project();
    QVERIFY(saved.has_value());
    QVERIFY(saved->settings.roof_enabled);
    QVERIFY(saved->settings.slab_enabled);
    QVERIFY(saved->settings.facade_enabled);
    QCOMPARE(saved->settings.openings[0].size(), 1u);
    house.clear_plan();
    QVERIFY(!house.plan_mode());
    house.set_house_project(saved);
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_roof_enabled());
    QVERIFY(house.plan_slab_enabled());
    QVERIFY(house.plan_facade_enabled());
    QCOMPARE(house.openings().size(), 1);
  }

  void facade_shape_and_active_wall_survive_house_project_roundtrip() {
    sketchcad::Sketch rectangle;
    const auto add_line = [&rectangle](double x0, double y0, double x1,
                                       double y1) {
      const auto a = rectangle.create_point(sketchcad::Position{x0, y0});
      const auto b = rectangle.create_point(sketchcad::Position{x1, y1});
      if (!a || !b) return false;
      return rectangle.create_line(*a, *b).has_value();
    };
    QVERIFY(add_line(0, 0, 8000, 0));
    QVERIFY(add_line(8000, 0, 8000, 6000));
    QVERIFY(add_line(8000, 6000, 0, 6000));
    QVERIFY(add_line(0, 6000, 0, 0));
    HouseController house;
    house.set_plan_provider([&rectangle] { return rectangle; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_shape(QStringLiteral("house")));
    QVERIFY(house.set_parameter(QStringLiteral("house_width"), 9000.0));
    QVERIFY(house.set_parameter(QStringLiteral("house_depth"), 7000.0));
    QVERIFY(house.set_active_wall(2));
    const auto saved = house.house_project();
    QVERIFY(saved.has_value());
    QCOMPARE(saved->facade.shape, std::string("house"));
    house.clear_plan();
    house.set_house_project(saved);
    QCOMPARE(house.shape(), QStringLiteral("house"));
    QCOMPARE(house.house_width(), 9000.0);
    QCOMPARE(house.house_depth(), 7000.0);
    QCOMPARE(house.active_wall(), 2);
  }

  void plan_project_roundtrip() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 3000, 0);
    add_line(3000, 0, 3000, 2000);

    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    const auto saved = house.house_project();
    QVERIFY(saved.has_value());
    QCOMPARE(saved->levels.size(), 1u);
    QCOMPARE(saved->active_level, 0u);
    house.clear_plan();
    QVERIFY(!house.plan_mode());
    house.set_house_project(saved);
    QVERIFY(house.plan_mode());
    QCOMPARE(house.plan_level_count(), 1);
    QCOMPARE(house.plan_wall_count(), 2);
    house.set_house_project(std::nullopt);
    QVERIFY(!house.plan_mode());
  }

  void default_wall_builds_and_matches_layout() {
    HouseController house;
    QVERIFY(house.valid());
    QCOMPARE(house.error(), QString());
    QCOMPARE(house.batten_count(), 19);
    QCOMPARE(house.framing_count(), 0);
    QCOMPARE(house.panel_count(), 40);
    QCOMPARE(house.row_count(), 10);
    QVERIFY(qAbs(house.step() - 331.1111111111111) < 1e-9);
    QVERIFY(house.geometry_ready());
    QCOMPARE(house.component_count(), 8);
  }

  void nfs_profile_defaults_to_40_and_wood_to_45() {
    HouseController house;
    QCOMPARE(house.parameters().value(QStringLiteral("batten_width")).toDouble(),
             40.0);
    QCOMPARE(house.parameters().value(QStringLiteral("batten_depth")).toDouble(),
             40.0);
    QCOMPARE(house.parameters().value(QStringLiteral("max_batten_step")).toDouble(),
             350.0);
    QVERIFY(house.set_batten_type(QStringLiteral("wood")));
    QCOMPARE(house.parameters().value(QStringLiteral("batten_width")).toDouble(),
             45.0);
    QCOMPARE(house.parameters().value(QStringLiteral("batten_depth")).toDouble(),
             45.0);
    QCOMPARE(house.parameters().value(QStringLiteral("max_batten_step")).toDouble(),
             400.0);
    QVERIFY(house.set_batten_type(QStringLiteral("nfs")));
    QCOMPARE(house.parameters().value(QStringLiteral("batten_width")).toDouble(),
             40.0);
    QCOMPARE(house.parameters().value(QStringLiteral("max_batten_step")).toDouble(),
             350.0);
  }

  void invalid_parameter_keeps_last_valid_model() {
    HouseController house;
    QVERIFY(house.set_parameter(QStringLiteral("wall_width"), 4000));
    QCOMPARE(house.batten_count(), 13);
    QCOMPARE(house.panel_count(), 30);
    QVERIFY(qAbs(house.step() - 330.0) < 1e-9);
    const int components = house.component_count();
    QVERIFY(house.geometry_ready());

    QVERIFY(!house.set_parameter(QStringLiteral("max_batten_step"), 500));
    QCOMPARE(house.error(), QStringLiteral("step_too_large"));
    QVERIFY(!house.valid());
    // The last valid geometry and counters stay available.
    QCOMPARE(house.batten_count(), 13);
    QCOMPARE(house.panel_count(), 30);
    QCOMPARE(house.component_count(), components);
    QVERIFY(house.geometry_ready());

    QVERIFY(!house.set_parameter(QStringLiteral("wall_width"), 0));
    QCOMPARE(house.error(), QStringLiteral("wall_invalid"));

    QVERIFY(house.set_parameter(QStringLiteral("max_batten_step"), 400));
    QVERIFY(house.valid());
    QCOMPARE(house.error(), QString());
  }

  void opening_changes_geometry_and_renders_hole() {
    HouseController house;
    QVERIFY(house.add_opening(2000, 900, 1200, 1200));
    QCOMPARE(house.openings().size(), 1);
    QCOMPARE(house.framing_count(), 4);
    QCOMPARE(house.batten_count(), 14);
    QCOMPARE(house.component_count(), 9);
    QVERIFY(house.geometry_ready());

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("facade.png"));
    QVERIFY(house.render_elevation(path));
    QImage image(path);
    QVERIFY(!image.isNull());
    QCOMPARE(image.width(), 1920);
    QCOMPARE(image.height(), 1080);
    // Center of the window: the cut-through hole shows the background.
    const QColor background = QColor(QStringLiteral("#f0f2f5"));
    QCOMPARE(image.pixelColor(960, 540), background);
    // A closed panel area still has the panel color.
    int panel_pixels = 0;
    const QColor panel = QColor(QStringLiteral("#d9d0bd"));
    for (int y = 0; y < image.height(); ++y)
      for (int x = 0; x < image.width(); ++x)
        if (image.pixelColor(x, y) == panel) ++panel_pixels;
    QVERIFY(panel_pixels > 100000);

    QVERIFY(house.remove_opening(0));
    QCOMPARE(house.framing_count(), 0);
    QCOMPARE(house.component_count(), 8);

    QVERIFY(!house.add_opening(-10, 100, 500, 500));
    QCOMPARE(house.error(), QStringLiteral("opening_invalid"));
    QCOMPARE(house.openings().size(), 0);
  }

  void viewer_geometry_is_z_up() {
    HouseController house;
    const QVariantMap bounds = house.viewer_bounds();
    QCOMPARE(bounds.value(QStringLiteral("min_z")).toDouble(), 0.0);
    QCOMPARE(bounds.value(QStringLiteral("max_z")).toDouble(), 3000.0);
    QVERIFY(bounds.value(QStringLiteral("max_y")).toDouble() > 0.0);
  }

  void facade_layers_can_be_hidden() {
    HouseController house;
    QCOMPARE(house.facade_layers().size(), 8);
    QVERIFY(house.facade_visible());
    const QImage before = house.render_axonometric_image();
    QVERIFY(!before.isNull());
    QVERIFY(house.set_facade_layer_visible(QStringLiteral("panel"), false));
    bool panel_hidden = false;
    for (const QVariant& entry : house.facade_layers()) {
      const QVariantMap layer = entry.toMap();
      if (layer.value(QStringLiteral("id")).toString() ==
          QStringLiteral("panel"))
        panel_hidden = !layer.value(QStringLiteral("visible")).toBool();
    }
    QVERIFY(panel_hidden);
    const QImage without_panels = house.render_axonometric_image();
    QVERIFY(!without_panels.isNull());
    QVERIFY(without_panels != before);
    QVERIFY(house.set_facade_visible(false));
    QVERIFY(!house.facade_visible());
    QVERIFY(house.render_axonometric_image().isNull());
    QVERIFY(house.set_facade_visible(true));
    QVERIFY(house.facade_visible());
    QVERIFY(!house.render_axonometric_image().isNull());
    QCOMPARE(house.batten_count(), 19);
    QCOMPARE(house.panel_count(), 40);
    QCOMPARE(house.component_count(), 8);
    QVERIFY(!house.set_facade_layer_visible(QStringLiteral("unknown"), false));
  }

  void nfs_fasteners_have_a_layer() {
    HouseController house;
    QCOMPARE(house.facade_layers().size(), 8);
    bool fastener = false;
    for (const QVariant& entry : house.facade_layers()) {
      const QVariantMap layer = entry.toMap();
      if (layer.value(QStringLiteral("id")).toString() ==
          QStringLiteral("fastener"))
        fastener = true;
    }
    QVERIFY(fastener);
    QCOMPARE(house.component_count(), 8);
  }

  void batten_type_switches_between_nfs_and_wood() {
    HouseController house;
    QCOMPARE(house.batten_type(), QStringLiteral("nfs"));
    const int nfs_components = house.component_count();
    const QImage nfs = house.render_axonometric_image();
    QVERIFY(!nfs.isNull());
    QVERIFY(house.set_batten_type(QStringLiteral("wood")));
    QCOMPARE(house.batten_type(), QStringLiteral("wood"));
    const QImage wood = house.render_axonometric_image();
    QVERIFY(!wood.isNull());
    QVERIFY(nfs != wood);
    QVERIFY(house.component_count() < nfs_components);
    QCOMPARE(house.batten_count(), 16);
    QVERIFY(house.set_batten_type(QStringLiteral("nfs")));
    QVERIFY(!house.set_batten_type(QStringLiteral("unknown")));
  }

  void render_quality_and_size_are_configurable() {
    HouseController house;
    QCOMPARE(house.render_width(), 1920);
    QCOMPARE(house.render_height(), 1080);
    QCOMPARE(house.render_quality(), 1);
    QVERIFY(house.set_render_size(1280, 720));
    QCOMPARE(house.render_width(), 1280);
    QCOMPARE(house.render_height(), 720);
    QVERIFY(house.set_render_size(2560, 1440));
    QCOMPARE(house.render_width(), 2560);
    QCOMPARE(house.render_height(), 1440);
    QVERIFY(!house.set_render_size(0, 720));
    QVERIFY(!house.set_render_size(1280, 5000));
    QCOMPARE(house.render_width(), 2560);
    QCOMPARE(house.render_height(), 1440);
    QVERIFY(house.set_render_quality(2));
    QCOMPARE(house.render_quality(), 2);
    QVERIFY(!house.set_render_quality(3));
    QCOMPARE(house.render_quality(), 2);
  }

  void render_preview_shows_then_saves() {
    HouseController house;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(house.render_preview(QStringLiteral("elevation")));
    QVERIFY(!house.preview_url().isEmpty());
    QVERIFY(house.preview_error().isEmpty());
    const QString saved = dir.filePath(QStringLiteral("preview.png"));
    QVERIFY(house.save_preview(saved));
    const QImage saved_image(saved);
    QVERIFY(!saved_image.isNull());
    QCOMPARE(saved_image.size(), QSize(1920, 1080));

    QVERIFY(house.render_preview(QStringLiteral("axonometric")));
    const QImage preview(QUrl(house.preview_url()).toLocalFile());
    QVERIFY(!preview.isNull());
    QCOMPARE(preview.size(), QSize(1920, 1080));
    const QString bare = dir.filePath(QStringLiteral("render-without-extension"));
    QVERIFY(house.save_preview(bare));
    QVERIFY(QFileInfo::exists(bare + QStringLiteral(".png")));
    house.clear_preview();
    QVERIFY(house.preview_url().isEmpty());
    QVERIFY(house.preview_error().isEmpty());

    QVERIFY(!house.render_preview(QStringLiteral("unknown")));
    QVERIFY(!house.preview_error().isEmpty());
  }

  void render_elevation_default_center_is_a_panel() {
    HouseController house;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("default.png"));
    QVERIFY(house.render_elevation(path));
    const QImage image(path);
    QVERIFY(!image.isNull());
    QCOMPARE(image.width(), 1920);
    QCOMPARE(image.height(), 1080);
    QCOMPARE(image.pixelColor(960, 540), QColor(QStringLiteral("#d9d0bd")));
  }

  void ai_script_object_is_placed_in_plan() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"house_depth":8000,"floor_count":1,)"
        R"("plan_objects":[{"type_id":"script_object","wall":-1,)"
        R"("x":3000,"y":4000,"width":1000,"depth":1000,"height":1000,)"
        R"("sill":0,"script":"cube([1000,1000,1000]);"}]})"));
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    bool found_script = false;
    for (const QVariant& item : house.plan_objects()) {
      const QVariantMap map = item.toMap();
      if (map.value(QStringLiteral("type_id")).toString() ==
          QStringLiteral("script_object"))
        found_script = true;
    }
    QVERIFY(found_script);
    QVERIFY(house.ai_error().isEmpty());
  }

  void ai_house_declaration_compiles_and_applies() {
    HouseController house;
    const QString declaration = QStringLiteral(
        "house \"simple\"\n"
        "units mm\n"
        "footprint 9000 10000\n"
        "walls height 5600 thickness 250 finish plaster\n"
        "roof gable ridge x rise 2600 overhang 500 center 0 thickness 180\n"
        "gable left\ngable right\n");
    QSignalSpy applied(&house, &HouseController::ai_applied);
    QVERIFY(house.apply_ai_declaration(declaration, QStringLiteral("script")));
    QVERIFY(house.error().isEmpty());
    QCOMPARE(applied.count(), 1);
    QCOMPARE(house.plan_objects().size(), 3);
    QVERIFY(!house.apply_ai_declaration(
        QStringLiteral("house \"broken\"\n"), QString()));
    QVERIFY(!house.ai_error().isEmpty());
    QCOMPARE(applied.count(), 1);
  }

  void ai_house_declaration_storeys_applies_two_levels() {
    HouseController house;
    const QString declaration = QStringLiteral(
        "house \"two\"\n"
        "units mm\n"
        "storeys 2\n"
        "footprint 9000 8000\n"
        "walls height 3000 thickness 250 finish plaster\n"
        "window front offset 1000 width 1200 height 1200 sill 900\n"
        "window front offset 1000 width 1200 height 1200 sill 3900\n"
        "door front offset 4500 width 1000 height 2100 sill 0\n"
        "plinth 500\n"
        "roof gable ridge y rise 1800 overhang 500 thickness 180\n");
    QVERIFY2(house.apply_ai_declaration(declaration, QStringLiteral("script")),
             qPrintable(house.error() + QStringLiteral(" / ") + house.ai_error()));
    QVERIFY(house.ai_error().isEmpty());
    QCOMPARE(house.plan_level_count(), 2);
  }

  void ai_house_declaration_polygon_porch_applies() {
    HouseController house;
    const QString declaration = QStringLiteral(
        "house \"poly-porch\"\n"
        "units mm\n"
        "footprint polygon 0 0 9000 0 9000 6000 7000 8000 0 8000\n"
        "walls height 3000 thickness 250 finish plaster\n"
        "window wall 0 1000 1500 1500 900\n"
        "door wall 0 4500 1000 2100 0\n"
        "porch front offset 4000 width 2200 depth 1500 top 300 thickness 150 column_height 2400 steps 2\n"
        "roof_segment hip x 4500 y 4000 width 9000 depth 8000 rise 1800 overhang 500 thickness 180\n");
    QVERIFY2(house.apply_ai_declaration(declaration, QStringLiteral("script")),
             qPrintable(house.error() + QStringLiteral(" / ") + house.ai_error()));
    QCOMPARE(house.plan_level_count(), 1);
  }

  void ai_house_declaration_balcony_applies() {
    HouseController house;
    const QString declaration = QStringLiteral(
        "house \"balcony-two\"\n"
        "units mm\n"
        "storeys 2\n"
        "footprint 9000 8000\n"
        "walls height 3000 thickness 250 finish plaster\n"
        "window front offset 1000 width 1200 height 1200 sill 900\n"
        "door front offset 4500 width 1000 height 2100 sill 0\n"
        "balcony front offset 3000 width 3000 depth 1200 top 3300 thickness 150 railing\n"
        "roof gable ridge y rise 1800 overhang 500 thickness 180\n");
    QVERIFY2(house.apply_ai_declaration(declaration, QStringLiteral("script")),
             qPrintable(house.error() + QStringLiteral(" / ") + house.ai_error()));
    QCOMPARE(house.plan_level_count(), 2);
  }

  void ai_plan_applies_valid_parameters_and_keeps_last_valid_on_failure() {
    HouseController house;
    QSignalSpy applied(&house, &HouseController::ai_applied);
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":4000,"row_offset":0,"openings":[)"
        R"({"x":1000,"y":800,"width":1000,"height":1200}]})",
        QStringLiteral("assumed from the photo")));
    QCOMPARE(house.batten_count(), 8);
    QCOMPARE(house.openings().size(), 1);
    QCOMPARE(house.framing_count(), 4);
    QVERIFY(house.ai_text().contains(QStringLiteral("assumed")));
    QCOMPARE(applied.count(), 1);
    QVERIFY(house.ai_status().contains(QStringLiteral("обновлены")));

    QVERIFY(!house.apply_ai_plan(R"({"max_batten_step":500})"));
    QCOMPARE(house.error(), QStringLiteral("step_too_large"));
    QCOMPARE(house.ai_error(), QStringLiteral("step_too_large"));
    QCOMPARE(house.batten_count(), 8);
    QCOMPARE(house.openings().size(), 1);
    QCOMPARE(applied.count(), 1);

    QVERIFY(!house.apply_ai_plan(QStringLiteral("not json")));
    QCOMPARE(house.ai_error(), QStringLiteral("ai_invalid_parameters"));
    QCOMPARE(house.batten_count(), 8);
  }

  void ai_multi_storey_house_applies_global_openings() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":2,"openings":[)"
        R"({"x":1000,"y":900,"width":1200,"height":1200}]})",
        QStringLiteral("two floors with windows")));
    QCOMPARE(house.plan_level_count(), 2);
    QCOMPARE(house.openings().size(), 1);
    QCOMPARE(house.plan_opening_cut_count(), 2);
    QVERIFY(house.plan_facade_enabled());
    QVERIFY(!house.plan_roof_enabled());
    QVERIFY(!house.plan_slab_enabled());
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.geometry_ready());
  }

  void ai_house_plan_builds_different_floor_footprints() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("floors":[{"width":6000,"depth":8000,"height":3000},)"
        R"({"width":5000,"depth":7000,"height":2800}]})",
        QStringLiteral("two storeys from the drawing")));
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_facade_enabled());
    QCOMPARE(house.plan_level_count(), 2);
    QCOMPARE(house.plan_wall_count(), 8);
    QCOMPARE(house.house_width(), 6000.0);
    QCOMPARE(house.house_depth(), 8000.0);
    QVERIFY(house.component_count() > 1);
    QVERIFY(house.error().isEmpty());

    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":6000,"wall_thickness":200,"floors":[)"
        R"({"width":100,"depth":8000,"height":3000}]})"));
    QCOMPARE(house.plan_level_count(), 2);
    QVERIFY(!house.ai_error().isEmpty());
  }

  void ai_house_with_l_shaped_walls_builds_plan() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("floors":[{"width":6000,"depth":6000,"height":3000,"walls":[)"
        R"({"x0":0,"y0":0,"x1":6000,"y1":0},)"
        R"({"x0":6000,"y0":0,"x1":6000,"y1":3000},)"
        R"({"x0":6000,"y0":3000,"x1":3000,"y1":3000},)"
        R"({"x0":3000,"y0":3000,"x1":3000,"y1":6000},)"
        R"({"x0":3000,"y0":6000,"x1":0,"y1":6000},)"
        R"({"x0":0,"y0":6000,"x1":0,"y1":0}]}]})",
        QStringLiteral("L-shaped plan")));
    QVERIFY(house.plan_mode());
    QCOMPARE(house.plan_wall_count(), 6);
    QVERIFY(house.plan_facade_enabled());
    QVERIFY(!house.plan_roof_enabled());
    QVERIFY(!house.plan_slab_enabled());
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.geometry_ready());
  }

  void ai_house_with_wall_segments_builds_plan() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("floors":[{"width":6000,"depth":8000,"height":3000,"walls":[)"
        R"({"x0":0,"y0":0,"x1":5800,"y1":0},)"
        R"({"x0":5800,"y0":0,"x1":5800,"y1":7800},)"
        R"({"x0":5800,"y0":7800,"x1":0,"y1":7800},)"
        R"({"x0":0,"y0":7800,"x1":0,"y1":0},)"
        R"({"x0":2900,"y0":0,"x1":2900,"y1":7800}]}],)"
        R"("openings":[{"x":1000,"y":900,"width":1200,"height":1200}]})",
        QStringLiteral("plan with an interior wall")));
    QVERIFY(house.plan_mode());
    QCOMPARE(house.plan_level_count(), 1);
    QCOMPARE(house.plan_wall_count(), 5);
    QVERIFY(house.plan_roof_enabled());
    QVERIFY(house.plan_slab_enabled());
    QCOMPARE(house.openings().size(), 1);
    QVERIFY(house.error().isEmpty());

    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("floors":[{"width":6000,"depth":8000,"height":3000,"walls":[)"
        R"({"x0":0,"y0":0,"x1":5800,"y1":0}]}],)"
        R"("openings":[]})"));
    QCOMPARE(house.plan_level_count(), 1);
    QVERIFY(house.ai_error().contains(
        QStringLiteral("ai_house_walls_require_closed_profiles")));
  }

  void ai_single_storey_house_gets_roof_slab_and_front_openings() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"openings":[)"
        R"({"x":1000,"y":900,"width":1200,"height":1200}],)"
        R"("openings_right":[{"x":1000,"y":900,"width":1200,"height":1200}]})",
        QStringLiteral("single storey from the photo")));
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_facade_enabled());
    QVERIFY(house.plan_roof_enabled());
    QVERIFY(house.plan_slab_enabled());
    QCOMPARE(house.plan_level_count(), 1);
    QCOMPARE(house.openings().size(), 1);
    QCOMPARE(house.plan_opening_cut_count(), 2);
    QVERIFY(house.set_active_wall(1));
    QCOMPARE(house.openings().size(), 1);
    QVERIFY(house.set_active_wall(0));
    QVERIFY(house.error().isEmpty());

    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":2,"openings":[)"
        R"({"x":1000,"y":900,"width":1200,"height":1200}]})",
        QStringLiteral("two storeys from the photo")));
    QCOMPARE(house.plan_level_count(), 2);
    QVERIFY(!house.plan_roof_enabled());
    QVERIFY(!house.plan_slab_enabled());
    QCOMPARE(house.openings().size(), 1);
  }

  void ai_plan_fills_plan_objects() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"openings":[)"
        R"({"x":1000,"y":900,"width":1200,"height":1200}],)"
        R"("openings_right":[{"x":1000,"y":900,"width":1200,"height":1200}]})"));
    QCOMPARE(house.openings().size(), 1);
    QCOMPARE(house.plan_objects().size(), 9);
    QCOMPARE(house.plan_opening_cut_count(), 2);
    bool has_window = false;
    bool has_glazing = false;
    bool has_roof = false;
    bool has_trim = false;
    bool has_sill = false;
    for (const QVariant& object : house.plan_objects()) {
      const QString type = object.toMap().value(QStringLiteral("type_id")).toString();
      has_window = has_window || type == QStringLiteral("window");
      has_glazing = has_glazing || type == QStringLiteral("glazing");
      has_roof = has_roof || type == QStringLiteral("roof");
      has_trim = has_trim || type == QStringLiteral("window_trim");
      has_sill = has_sill || type == QStringLiteral("window_sill");
    }
    QVERIFY(has_window);
    QVERIFY(has_glazing);
    QVERIFY(has_roof);
    QVERIFY(has_trim);
    QVERIFY(has_sill);
  }

  void ai_house_with_roof_parameters_applies_and_validates() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_roof_enabled());
    QCOMPARE(house.plan_roof_height(), 3200.0);
    QCOMPARE(house.plan_roof_overhang(), 600.0);
    QVERIFY(house.error().isEmpty());

    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"roof_height":0})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_roof_invalid")));
    QCOMPARE(house.plan_roof_height(), 3200.0);
    QCOMPARE(house.plan_roof_overhang(), 600.0);
  }

  void ai_house_with_chimney_applies_and_validates() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600,"chimney":{"x":7500,"y":4600,)"
        R"("width":600,"depth":600,"height":500}})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_chimney_enabled());
    QCOMPARE(house.plan_chimney_x(), 7500.0);
    QCOMPARE(house.plan_chimney_y(), 4600.0);
    QCOMPARE(house.plan_chimney_width(), 600.0);
    QCOMPARE(house.plan_chimney_depth(), 600.0);
    QCOMPARE(house.plan_chimney_height(), 500.0);
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.viewer_bounds().value(QStringLiteral("max_z")).toDouble() >
            6700.0);

    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,)"
        R"("chimney":{"x":100,"y":100,"width":600,"depth":600,)"
        R"("height":500}})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_chimney_invalid")));
    QVERIFY(house.plan_chimney_enabled());
    QCOMPARE(house.plan_chimney_x(), 7500.0);

    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":2,)"
        R"("chimney":{"x":7500,"y":4600,"width":600,"depth":600,)"
        R"("height":500}})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_chimney_requires_roof")));
    QVERIFY(house.plan_chimney_enabled());
  }

  void ai_house_with_terrace_applies_and_validates() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600,"terrace":{"side":"front","offset":1000,)"
        R"("width":5000,"depth":3000,"height":2800,"columns":4}})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_terrace_enabled());
    QCOMPARE(house.plan_terrace_side(), QStringLiteral("front"));
    QCOMPARE(house.plan_terrace_offset(), 1000.0);
    QCOMPARE(house.plan_terrace_width(), 5000.0);
    QCOMPARE(house.plan_terrace_depth(), 3000.0);
    QCOMPARE(house.plan_terrace_height(), 2800.0);
    QCOMPARE(house.plan_terrace_columns(), 4);
    QVERIFY(house.error().isEmpty());

    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,)"
        R"("terrace":{"side":"front","offset":14000,"width":5000,)"
        R"("depth":3000,"height":2800,"columns":4}})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_terrace_invalid")));
    QVERIFY(house.plan_terrace_enabled());
    QCOMPARE(house.plan_terrace_offset(), 1000.0);

    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":2,)"
        R"("terrace":{"side":"front","offset":1000,"width":5000,)"
        R"("depth":3000,"height":2800,"columns":4}})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_terrace_requires_floor")));
    QVERIFY(house.plan_terrace_enabled());
  }

  void ai_house_with_colors_applies_and_validates() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,)"
        R"("wall_color":"#c8b89a","roof_color":"#4a3b33",)"
        R"("panel_color":"#e1d2b5"})",
        QStringLiteral("house from the photo")));
    QCOMPARE(house.plan_wall_color(), QStringLiteral("#c8b89a"));
    QCOMPARE(house.plan_roof_color(), QStringLiteral("#4a3b33"));
    QCOMPARE(house.plan_panel_color(), QStringLiteral("#e1d2b5"));
    QVERIFY(house.error().isEmpty());

    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"wall_color":"#zzzzzz"})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_color_invalid")));
    QCOMPARE(house.plan_wall_color(), QStringLiteral("#c8b89a"));
    QVERIFY(!house.set_plan_colors(QStringLiteral("#12345"),
                                   QStringLiteral("#4a3b33"),
                                   QStringLiteral("#e1d2b5")));
    QCOMPARE(house.plan_wall_color(), QStringLiteral("#c8b89a"));
  }

  void ai_house_wall_finish_switches_facade_and_validates() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"wall_finish":"plaster"})",
        QStringLiteral("house from the photo")));
    QCOMPARE(house.plan_wall_finish(), QStringLiteral("plaster"));
    QVERIFY(!house.plan_facade_enabled());
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.set_plan_wall_finish(QStringLiteral("panels")));
    QVERIFY(house.plan_facade_enabled());
    QVERIFY(house.set_plan_wall_finish(QStringLiteral("siding")));
    QCOMPARE(house.plan_wall_finish(), QStringLiteral("siding"));
    QVERIFY(!house.plan_facade_enabled());
    QVERIFY(house.set_plan_wall_finish(QStringLiteral("panels")));
    QVERIFY(!house.set_plan_wall_finish(QStringLiteral("glass")));
    QCOMPARE(house.plan_wall_finish(), QStringLiteral("panels"));
    QCOMPARE(house.error(), QStringLiteral("plan_finish_invalid"));
    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"wall_finish":"glass"})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_finish_invalid")));
  }

  void ai_house_assumptions_are_applied_and_defaulted() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,)"
        R"("assumptions":["Скрытые стороны условны","Глубина оценена"]})",
        QStringLiteral("house from the photo")));
    QCOMPARE(house.plan_assumptions(),
             QStringLiteral("Скрытые стороны условны\nГлубина оценена"));
    QVERIFY(house.set_plan_assumptions(
        QStringLiteral("Одно допущение\n\nВторое допущение")));
    QCOMPARE(house.plan_assumptions(),
             QStringLiteral("Одно допущение\nВторое допущение"));
    QVERIFY(!house.set_plan_assumptions(QString(501, QLatin1Char('x'))));
    QCOMPARE(house.error(), QStringLiteral("plan_assumptions_invalid"));

    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_assumptions().contains(QStringLiteral("Скрытые стороны")));

    QStringList many;
    for (int i = 0; i < 17; ++i) many.append(QStringLiteral("assumption"));
    const QString json =
        QStringLiteral("{\"wall_width\":15000,\"wall_height\":3000,"
                       "\"wall_thickness\":200,\"house_depth\":9200,"
                       "\"floor_count\":1,\"assumptions\":[\"") +
        many.join(QStringLiteral("\",\"")) + QStringLiteral("\"]}");
    QVERIFY(!house.apply_ai_plan(json, QStringLiteral("too many")));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_assumptions_invalid")));
  }

  void ai_house_roof_type_applies_and_validates() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600,"roof_type":"gable"})",
        QStringLiteral("house from the photo")));
    QCOMPARE(house.plan_roof_type(), QStringLiteral("gable"));
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.viewer_bounds().value(QStringLiteral("max_z")).toDouble() >
            6000.0);
    QVERIFY(house.set_plan_roof_type(QStringLiteral("hip")));
    QCOMPARE(house.plan_roof_type(), QStringLiteral("hip"));
    QVERIFY(!house.set_plan_roof_type(QStringLiteral("shed")));
    QCOMPARE(house.error(), QStringLiteral("plan_roof_type_invalid"));
    QCOMPARE(house.plan_roof_type(), QStringLiteral("hip"));
    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"roof_type":"shed"})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_roof_type_invalid")));
  }

  void ai_plan_fills_door_objects() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"openings":[)"
        R"({"x":1000,"y":0,"width":900,"height":2100}]})"));
    bool has_door = false;
    bool has_glazing = false;
    bool has_trim = false;
    bool has_sill = false;
    for (const QVariant& object : house.plan_objects()) {
      const QString type = object.toMap().value(QStringLiteral("type_id")).toString();
      has_door = has_door || type == QStringLiteral("door");
      has_glazing = has_glazing || type == QStringLiteral("glazing");
      has_trim = has_trim || type == QStringLiteral("door_trim");
      has_sill = has_sill || type == QStringLiteral("window_sill");
    }
    QVERIFY(has_door);
    QVERIFY(has_glazing);
    QVERIFY(has_trim);
    QVERIFY(!has_sill);
    QCOMPARE(house.plan_opening_cut_count(), 1);
  }

  void ai_plan_fills_plinth_object() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,)"
        R"("plinth":{"height":600,"thickness":100,"color":"#5d564c"}})"));
    bool has_plinth = false;
    for (const QVariant& object : house.plan_objects()) {
      has_plinth = has_plinth ||
                   object.toMap().value(QStringLiteral("type_id")).toString() ==
                       QStringLiteral("plinth");
    }
    QVERIFY(has_plinth);
    QVERIFY(house.plan_plinth_enabled());
  }

  void ai_house_plinth_applies_and_validates() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,)"
        R"("plinth":{"height":600,"thickness":100,"color":"#5d564c"}})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_plinth_enabled());
    QCOMPARE(house.plan_plinth_height(), 600.0);
    QCOMPARE(house.plan_plinth_thickness(), 100.0);
    QCOMPARE(house.plan_plinth_color(), QStringLiteral("#5d564c"));
    QVERIFY(house.error().isEmpty());
    QVERIFY(!house.set_plan_plinth(true, 0.0, 100.0,
                                   QStringLiteral("#5d564c")));
    QCOMPARE(house.error(), QStringLiteral("plan_plinth_invalid"));
    QVERIFY(house.plan_plinth_enabled());
    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,)"
        R"("plinth":{"height":600,"thickness":100,"color":"#zzzzzz"}})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_plinth_invalid")));
    QVERIFY(house.plan_plinth_enabled());
    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":2,)"
        R"("plinth":{"height":600,"thickness":100,"color":"#5d564c"}})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_plinth_requires_floor")));
    QVERIFY(house.plan_plinth_enabled());
  }

  void ai_plan_applies_explicit_typed_objects() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"plan_objects":[)"
        R"({"type_id":"column","wall":-1,"x":1000,"y":300,"width":250,)"
        R"("depth":250,"height":3000,"sill":0,"label":"Колонна"},)"
        R"({"type_id":"porch","wall":-1,"x":2250,"y":1250,"width":4500,)"
        R"("depth":2500,"height":300,"sill":-300,"label":"Крыльцо"}]})"));
    bool has_column = false;
    bool has_porch = false;
    for (const QVariant& object : house.plan_objects()) {
      const QString type =
          object.toMap().value(QStringLiteral("type_id")).toString();
      has_column = has_column || type == QStringLiteral("column");
      has_porch = has_porch || type == QStringLiteral("porch");
    }
    QVERIFY(has_column);
    QVERIFY(has_porch);
  }

  void ai_plan_fills_gutter_objects() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600,"gutter":true})"));
    QVERIFY(house.plan_gutter_enabled());
    std::array<int, 4> counts{};
    for (const QVariant& object : house.plan_objects()) {
      const QString type = object.toMap().value(QStringLiteral("type_id")).toString();
      if (type == "gutter") ++counts[0];
      if (type == "downspout") ++counts[1];
      if (type == "gutter_funnel") ++counts[2];
      if (type == "downspout_elbow") ++counts[3];
    }
    QCOMPARE(counts, (std::array<int, 4>{4, 4, 4, 4}));
    QVERIFY(house.set_plan_gutter(false));
    int after = 0;
    for (const QVariant& object : house.plan_objects()) {
      const QString type = object.toMap().value(QStringLiteral("type_id")).toString();
      if (type == "gutter" || type == "downspout" ||
          type == "gutter_funnel" || type == "downspout_elbow")
        ++after;
    }
    QCOMPARE(after, 0);
  }

  void ai_house_gutter_applies_and_requires_roof() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"roof_height":3200,)"
        R"("roof_overhang":600,"gutter":true})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_gutter_enabled());
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.set_plan_gutter(false));
    QVERIFY(!house.plan_gutter_enabled());
    QVERIFY(house.set_plan_gutter(true));
    QVERIFY(house.plan_gutter_enabled());
    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":1,"gutter":true})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_gutter_requires_roof")));
    QVERIFY(house.plan_gutter_enabled());
  }

  void ai_house_terrace_railing_and_steps_applies() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"terrace":{"side":"front",)"
        R"("offset":1000,"width":5000,"depth":3000,"height":2800,)"
        R"("columns":4,"railing":true,"steps":2}})",
        QStringLiteral("house from the photo")));
    QVERIFY(house.plan_terrace_enabled());
    QVERIFY(house.plan_terrace_railing());
    QCOMPARE(house.plan_terrace_steps(), 2);
    QVERIFY(house.error().isEmpty());
    QVERIFY(!house.set_plan_terrace_steps(4));
    QCOMPARE(house.error(), QStringLiteral("plan_terrace_invalid"));
    QVERIFY(house.plan_terrace_railing());
    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"terrace":{"side":"front",)"
        R"("offset":1000,"width":5000,"depth":3000,"height":2800,)"
        R"("columns":4,"steps":9}})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_terrace_invalid")));
    QVERIFY(house.plan_terrace_railing());
  }

  void ai_house_accent_wall_applies_and_validates() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"wall_finish":"plaster",)"
        R"("accent":{"side":"front","finish":"stone","color":"#7a6b5a"}})",
        QStringLiteral("house from the photo")));
    QCOMPARE(house.plan_accent_side(), QStringLiteral("front"));
    QCOMPARE(house.plan_accent_finish(), QStringLiteral("stone"));
    QCOMPARE(house.plan_accent_color(), QStringLiteral("#7a6b5a"));
    QVERIFY(house.error().isEmpty());
    QVERIFY(!house.set_plan_accent(QStringLiteral("front"),
                                   QStringLiteral("glass"),
                                   QStringLiteral("#7a6b5a")));
    QCOMPARE(house.error(), QStringLiteral("plan_accent_invalid"));
    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":2,)"
        R"("accent":{"side":"front","finish":"stone","color":"#7a6b5a"}})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_accent_requires_floor")));
    QVERIFY(house.plan_accent_side() == QStringLiteral("front"));
  }

  void reference_photo_house_project_example() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/photo-house-reference.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    HouseController house;
    QVERIFY2(house.apply_ai_plan(QString::fromUtf8(file.readAll()),
                                 QStringLiteral("эталонное фото")),
             qPrintable(house.ai_error()));
    QVERIFY(house.set_view_preset(QStringLiteral("iso_left")));
    const auto project = house.house_project();
    QVERIFY(project.has_value());
    sketchcad::ProjectData data;
    data.house = *project;
    if (!project->levels.empty()) data.sketch = project->levels.front().plan;
    const auto encoded = sketchcad::encode_project(data);
    QVERIFY(encoded.has_value());
    const QString output =
        QDir::current().filePath(QStringLiteral("photo-house-reference-ai.sketchcad"));
    QFile out(output);
    QVERIFY(out.open(QIODevice::WriteOnly));
    QVERIFY(out.write(QByteArray::fromStdString(*encoded)) > 0);
    out.close();
    const auto decoded = sketchcad::decode_project(*encoded);
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& result = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(result.house.has_value());
    HouseController reloaded;
    reloaded.set_house_project(result.house);
    QCOMPARE(reloaded.plan_roof_type(), QStringLiteral("hip"));
    QCOMPARE(reloaded.plan_wall_finish(), QStringLiteral("plaster"));
    QVERIFY(reloaded.plan_terrace_enabled());
    QVERIFY(reloaded.plan_plinth_enabled());
    QVERIFY(reloaded.plan_gutter_enabled());
    QCOMPARE(reloaded.plan_trim_color(), QStringLiteral("#f0ede6"));
  }

  void reference_l_shaped_house_project_example() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(4500, 0, 12000, 0);
    add_line(12000, 0, 12000, 8000);
    add_line(12000, 8000, 0, 8000);
    add_line(0, 8000, 0, 2500);
    add_line(0, 2500, 4500, 2500);
    add_line(4500, 2500, 4500, 0);
    sketchcad::HouseLevel level;
    level.plan = plan;
    const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
    QVERIFY(walls.ok());
    QCOMPARE(walls.walls.size(), 6u);
    const auto wall_index = [&walls](double x0, double y0, double x1, double y1) {
      for (std::size_t i = 0; i < walls.walls.size(); ++i) {
        const auto& wall = walls.walls[i];
        const bool forward =
            std::fabs(wall.start.x - x0) < 1e-6 &&
            std::fabs(wall.start.y - y0) < 1e-6 &&
            std::fabs(wall.end.x - x1) < 1e-6 &&
            std::fabs(wall.end.y - y1) < 1e-6;
        const bool reverse =
            std::fabs(wall.start.x - x1) < 1e-6 &&
            std::fabs(wall.start.y - y1) < 1e-6 &&
            std::fabs(wall.end.x - x0) < 1e-6 &&
            std::fabs(wall.end.y - y0) < 1e-6;
        if (forward || reverse) return static_cast<int>(i);
      }
      return -1;
    };
    const int front = wall_index(4500, 0, 12000, 0);
    const int left = wall_index(0, 8000, 0, 2500);
    const int porch_back = wall_index(0, 2500, 4500, 2500);
    QVERIFY(front >= 0 && left >= 0 && porch_back >= 0);
    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_plan_roof_enabled(true));
    QVERIFY(house.set_plan_roof_height(1800.0));
    QVERIFY(house.set_plan_roof_overhang(700.0));
    QCOMPARE(house.plan_roof_height(), 1800.0);
    QVERIFY(house.set_plan_roof_type(QStringLiteral("hip")));
    QVERIFY(house.set_plan_colors(QStringLiteral("#efe2c9"),
                                   QStringLiteral("#6b4b34"),
                                   QStringLiteral("#d9d0bd")));
    QVERIFY(house.set_plan_trim_color(QStringLiteral("#f0ede6")));
    QVERIFY(house.set_plan_wall_finish(QStringLiteral("plaster")));
    QVERIFY(house.set_plan_gutter(false));
    QVERIFY(house.set_view_preset(QStringLiteral("iso_left")));
    QVERIFY(house.set_plan_assumptions(
        QStringLiteral("Г-образный план и размеры — оценка по фото")));
    QVERIFY(house.add_plan_object(QStringLiteral("window"), front, 1600.0,
                                   1500.0, 1200.0, 900.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window_trim"), front, 1550.0,
                                   1600.0, 1300.0, 850.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window_sill"), front, 1550.0,
                                   1600.0, 100.0, 800.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window"), front, 4300.0,
                                   1500.0, 1200.0, 900.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window_trim"), front, 4250.0,
                                   1600.0, 1300.0, 850.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window_sill"), front, 4250.0,
                                   1600.0, 100.0, 800.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window"), left, 800.0,
                                   1400.0, 1200.0, 900.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window_trim"), left, 750.0,
                                   1500.0, 1300.0, 850.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window_sill"), left, 750.0,
                                   1500.0, 100.0, 800.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window"), left, 3200.0,
                                   1400.0, 1200.0, 900.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window_trim"), left, 3150.0,
                                   1500.0, 1300.0, 850.0));
    QVERIFY(house.add_plan_object(QStringLiteral("window_sill"), left, 3150.0,
                                   1500.0, 100.0, 800.0));
    QVERIFY(house.add_plan_object(QStringLiteral("door"), porch_back, 900.0,
                                   2600.0, 2200.0, 0.0));
    QVERIFY(house.add_plan_object(QStringLiteral("door_trim"), porch_back,
                                   800.0, 2800.0, 2300.0, 0.0));
    QVERIFY(house.add_plan_object(QStringLiteral("glazing"), front, 1600.0,
                                   1500.0, 1200.0, 900.0));
    QVERIFY(house.add_plan_object(QStringLiteral("glazing"), front, 4300.0,
                                   1500.0, 1200.0, 900.0));
    QVERIFY(house.add_plan_object(QStringLiteral("glazing"), left, 800.0,
                                   1400.0, 1200.0, 900.0));
    QVERIFY(house.add_plan_object(QStringLiteral("glazing"), left, 3200.0,
                                   1400.0, 1200.0, 900.0));
    QVERIFY(house.add_plan_object(QStringLiteral("glazing"), porch_back, 900.0,
                                   2600.0, 2200.0, 0.0));
    for (double column_x : {400.0, 1500.0, 2700.0, 4100.0}) {
      QVERIFY(house.add_floor_plan_object(QStringLiteral("column"), column_x,
                                          300.0, 250.0, 250.0, 3000.0, 0.0,
                                          QStringLiteral("Колонна")));
    }
    QVERIFY(house.add_floor_plan_object(QStringLiteral("porch"), 2250.0,
                                        1250.0, 4500.0, 2500.0, 300.0, -300.0,
                                        QStringLiteral("Площадка крыльца")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("step"), 2250.0, -200.0,
                                        1200.0, 300.0, 150.0, -300.0,
                                        QStringLiteral("Ступень")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("chimney"), 6000.0,
                                        4000.0, 500.0, 500.0, 2200.0, 3000.0,
                                        QStringLiteral("Дымоход")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("gutter"), 6000.0,
                                        -755.0, 13650.0, 140.0, 100.0, 3000.0,
                                        QStringLiteral("Жёлоб фронт")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("gutter"), 6000.0,
                                        8755.0, 13650.0, 140.0, 100.0, 3000.0,
                                        QStringLiteral("Жёлоб тыл")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("gutter"), -755.0,
                                        4000.0, 140.0, 9650.0, 100.0, 3000.0,
                                        QStringLiteral("Жёлоб слева")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("gutter"), 12755.0,
                                        4000.0, 140.0, 9650.0, 100.0, 3000.0,
                                        QStringLiteral("Жёлоб справа")));
    for (const auto& corner : {std::pair<double, double>{-300.0, 2500.0},
                               {12300.0, 0.0}, {12300.0, 8000.0},
                               {-300.0, 8000.0}}) {
      QVERIFY(house.add_floor_plan_object(QStringLiteral("downspout"),
                                          corner.first, corner.second, 90.0,
                                          90.0, 3000.0, 0.0,
                                          QStringLiteral("Труба")));
      QVERIFY(house.add_floor_plan_object(QStringLiteral("gutter_funnel"),
                                          corner.first, corner.second, 300.0,
                                          300.0, 200.0, 2800.0,
                                          QStringLiteral("Воронка")));
      QVERIFY(house.add_floor_plan_object(QStringLiteral("downspout_elbow"),
                                          corner.first, corner.second, 300.0,
                                          300.0, 300.0, 0.0,
                                          QStringLiteral("Отвод")));
    }
    QVERIFY(house.add_floor_plan_object(QStringLiteral("roof"), 6000.0,
                                        4000.0, 13650.0, 9650.0, 1800.0, 3000.0,
                                        QStringLiteral("Кровля")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("chimney_cap"), 6000.0,
                                        4000.0, 700.0, 700.0, 200.0, 5200.0,
                                        QStringLiteral("Колпак дымохода")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("plinth"), 6000.0,
                                        4000.0, 12000.0, 8000.0, 500.0, -500.0,
                                        QStringLiteral("Цоколь")));
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QCOMPARE(house.plan_objects().size(), 45);
    QCOMPARE(house.plan_opening_cut_count(), 5);
    const auto project = house.house_project();
    QVERIFY(project.has_value());
    sketchcad::ProjectData data;
    data.house = *project;
    if (!project->levels.empty()) data.sketch = project->levels.front().plan;
    const auto encoded = sketchcad::encode_project(data);
    QVERIFY(encoded.has_value());
    const QString output =
        QDir::current().filePath(QStringLiteral("photo-house-l-plan.sketchcad"));
    QFile file(output);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(QByteArray::fromStdString(*encoded)) > 0);
    file.close();
    const auto decoded = sketchcad::decode_project(*encoded);
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& result = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(result.house.has_value());
    HouseController reloaded;
    reloaded.set_house_project(result.house);
    QVERIFY(reloaded.error().isEmpty());
    QVERIFY(reloaded.plan_mode());
    QCOMPARE(reloaded.plan_wall_count(), 6);
    QCOMPARE(reloaded.plan_objects().size(), 45);
    QCOMPARE(reloaded.plan_opening_cut_count(), 5);
    QVERIFY(reloaded.geometry_ready());
  }

  void reference_gable_carport_project_example() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 9000, 0);
    add_line(9000, 0, 9000, 10000);
    add_line(9000, 10000, 0, 10000);
    add_line(0, 10000, 0, 0);
    sketchcad::HouseLevel level;
    level.plan = plan;
    const sketchcad::HouseWalls walls = sketchcad::build_level_walls(level);
    QVERIFY(walls.ok());
    const auto wall_index = [&walls](double x0, double y0, double x1, double y1) {
      for (std::size_t i = 0; i < walls.walls.size(); ++i) {
        const auto& wall = walls.walls[i];
        const bool forward = std::fabs(wall.start.x - x0) < 1e-6 &&
                             std::fabs(wall.start.y - y0) < 1e-6 &&
                             std::fabs(wall.end.x - x1) < 1e-6 &&
                             std::fabs(wall.end.y - y1) < 1e-6;
        const bool reverse = std::fabs(wall.start.x - x1) < 1e-6 &&
                             std::fabs(wall.start.y - y1) < 1e-6 &&
                             std::fabs(wall.end.x - x0) < 1e-6 &&
                             std::fabs(wall.end.y - y0) < 1e-6;
        if (forward || reverse) return static_cast<int>(i);
      }
      return -1;
    };
    const int front = wall_index(0, 0, 9000, 0);
    QVERIFY(front >= 0);
    HouseController house;
    house.set_plan_provider([&plan] { return plan; });
    QVERIFY(house.use_current_sketch_as_plan());
    QVERIFY(house.set_plan_roof_enabled(true));
    QVERIFY(house.set_plan_roof_type(QStringLiteral("gable")));
    QVERIFY(house.set_plan_roof_height(2200.0));
    QVERIFY(house.set_plan_roof_overhang(700.0));
    QVERIFY(house.set_plan_colors(QStringLiteral("#f5f1e8"),
                                   QStringLiteral("#6f6a64"),
                                   QStringLiteral("#f5f1e8")));
    QVERIFY(house.set_plan_trim_color(QStringLiteral("#f0ede6")));
    QVERIFY(house.set_plan_wall_finish(QStringLiteral("plaster")));
    QVERIFY(house.set_plan_gutter(false));
    QVERIFY(house.set_view_preset(QStringLiteral("iso")));
    QVERIFY(house.set_plan_assumptions(
        QStringLiteral("Дом и навес восстановлены по второму фото")));
    for (const double offset : {1600.0, 5600.0}) {
      QVERIFY(house.add_plan_object(QStringLiteral("window"), front, offset,
                                     1500.0, 1200.0, 900.0));
      QVERIFY(house.add_plan_object(QStringLiteral("window_trim"), front,
                                     offset - 50.0, 1600.0, 1300.0, 850.0));
      QVERIFY(house.add_plan_object(QStringLiteral("window_sill"), front,
                                     offset - 50.0, 1600.0, 100.0, 800.0));
      QVERIFY(house.add_plan_object(QStringLiteral("glazing"), front, offset,
                                     1500.0, 1200.0, 900.0));
    }
    for (const double y : {1000.0, 3000.0, 5000.0, 7000.0}) {
      QVERIFY(house.add_floor_plan_object(QStringLiteral("column"), -4200.0, y,
                                           180.0, 180.0, 2400.0, 0.0,
                                           QStringLiteral("Колонна навеса")));
    }
    QVERIFY(house.add_floor_plan_object(QStringLiteral("porch"), -2250.0,
                                        4000.0, 4500.0, 6000.0, 200.0, -200.0,
                                        QStringLiteral("Площадка навеса")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("roof_gable"), 4500.0,
                                        5000.0, 10400.0, 11400.0, 2200.0, 3000.0,
                                        QStringLiteral("Двускатная кровля")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("carport_roof"), -2250.0,
                                        4000.0, 4500.0, 6000.0, 600.0, 2400.0,
                                        QStringLiteral("Кровля навеса")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("plinth"), 4500.0,
                                        5000.0, 9000.0, 10000.0, 500.0, -500.0,
                                        QStringLiteral("Цоколь")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("chimney"), 4500.0,
                                        6500.0, 500.0, 500.0, 2600.0, 3000.0,
                                        QStringLiteral("Труба")));
    QVERIFY(house.add_floor_plan_object(QStringLiteral("chimney_cap"), 4500.0,
                                        6500.0, 700.0, 700.0, 200.0, 5600.0,
                                        QStringLiteral("Колпак трубы")));
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QCOMPARE(house.plan_roof_type(), QStringLiteral("gable"));
    QVERIFY(house.plan_roof_enabled());
    const auto project = house.house_project();
    QVERIFY(project.has_value());
    sketchcad::ProjectData data;
    data.house = *project;
    if (!project->levels.empty()) data.sketch = project->levels.front().plan;
    const auto encoded = sketchcad::encode_project(data);
    QVERIFY(encoded.has_value());
    const QString output = QDir::current().filePath(
        QStringLiteral("photo-house-gable-carport.sketchcad"));
    QFile file(output);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QVERIFY(file.write(QByteArray::fromStdString(*encoded)) > 0);
    file.close();
    const auto decoded = sketchcad::decode_project(*encoded);
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& result = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(result.house.has_value());
    HouseController reloaded;
    reloaded.set_house_project(result.house);
    QVERIFY(reloaded.error().isEmpty());
    QVERIFY(reloaded.plan_mode());
    QCOMPARE(reloaded.plan_roof_type(), QStringLiteral("gable"));
    QCOMPARE(reloaded.plan_wall_count(), 4);
    QVERIFY(reloaded.geometry_ready());
  }

  void reference_comparison_requires_preview() {
    QTemporaryDir dir;
    const QString referencePath = dir.filePath(QStringLiteral("ref.png"));
    QImage reference(32, 24, QImage::Format_RGB32);
    reference.fill(Qt::darkGreen);
    QVERIFY(reference.save(referencePath));
    HouseController house;
    QVERIFY(house.set_reference_photo(referencePath));
    QVERIFY(!house.save_reference_comparison(
        dir.filePath(QStringLiteral("comparison.png"))));
    QCOMPARE(house.preview_error(),
             QStringLiteral("reference_comparison_requires_preview"));
    house.clear_reference_photo();
    QVERIFY(!house.save_reference_comparison(
        dir.filePath(QStringLiteral("comparison2.png"))));
    QCOMPARE(house.preview_error(),
             QStringLiteral("reference_comparison_requires_reference"));
  }

  void reference_photo_house_project_file_decodes() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/photo-house-reference.sketchcad"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    const auto decoded = sketchcad::decode_project(
        std::string_view(bytes.constData(), bytes.size()));
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& result = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(result.house.has_value());
    QCOMPARE(result.house->levels.size(), 1u);
    QCOMPARE(result.house->levels[0].objects.size(), 45u);
    QCOMPARE(result.house->settings.roof_type, "hip");
    QCOMPARE(result.house->settings.wall_finish, "plaster");
    QVERIFY(result.house->settings.roof_enabled);
    QVERIFY(!result.house->settings.gutter_enabled);
    QCOMPARE(result.house->settings.trim_color, "#f0ede6");
    QCOMPARE(result.house->settings.view_preset, "iso_left");
  }

  void reference_l_shaped_house_project_file_decodes() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/photo-house-l-plan.sketchcad"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    const auto decoded = sketchcad::decode_project(
        std::string_view(bytes.constData(), bytes.size()));
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& result = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(result.house.has_value());
    QCOMPARE(result.house->levels.size(), 1u);
    QCOMPARE(result.house->levels[0].objects.size(), 45u);
    QVERIFY(result.house->settings.roof_enabled);
    HouseController house;
    house.set_house_project(result.house);
    QVERIFY(house.error().isEmpty());
    QCOMPARE(house.plan_wall_count(), 6);
    QCOMPARE(house.plan_objects().size(), 45);
    QCOMPARE(house.plan_opening_cut_count(), 5);
    QVERIFY(house.geometry_ready());
  }

  void reference_photo_house_fixture_applies() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/photo-house-reference.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray json = file.readAll();
    HouseController house;
    QVERIFY2(house.apply_ai_plan(QString::fromUtf8(json),
                                 QStringLiteral("эталонное фото")),
             qPrintable(house.ai_error()));
    QCOMPARE(house.plan_roof_type(), QStringLiteral("hip"));
    QCOMPARE(house.plan_wall_finish(), QStringLiteral("plaster"));
    QVERIFY(house.plan_terrace_enabled());
    QCOMPARE(house.plan_terrace_columns(), 4);
    QVERIFY(!house.plan_terrace_railing());
    QCOMPARE(house.plan_terrace_steps(), 1);
    QVERIFY(house.plan_terrace_under_roof());
    QVERIFY(house.plan_plinth_enabled());
    QVERIFY(house.plan_chimney_enabled());
    QCOMPARE(house.plan_wall_color(), QStringLiteral("#efe2c9"));
    QCOMPARE(house.plan_roof_color(), QStringLiteral("#6b4b34"));
    QCOMPARE(house.plan_roof_height(), 2800.0);
    QCOMPARE(house.plan_roof_overhang(), 700.0);
    QCOMPARE(house.house_width(), 18000.0);
    QCOMPARE(house.house_depth(), 8000.0);
    QVERIFY(house.error().isEmpty());
  }

  void ai_house_trim_color_applies_and_validates() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"trim_color":"#f0ede6"})",
        QStringLiteral("house from the photo")));
    QCOMPARE(house.plan_trim_color(), QStringLiteral("#f0ede6"));
    QVERIFY(!house.set_plan_trim_color(QStringLiteral("#fff")));
    QCOMPARE(house.error(), QStringLiteral("plan_trim_color_invalid"));
    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":15000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":9200,"floor_count":1,"trim_color":"bad"})"));
    QVERIFY(house.ai_error().contains(QStringLiteral("ai_color_invalid")));
  }

  void view_preset_validates_and_roundtrips() {
    HouseController house;
    QCOMPARE(house.view_preset(), QStringLiteral("iso"));
    QVERIFY(house.set_view_preset(QStringLiteral("iso_left")));
    QCOMPARE(house.view_preset(), QStringLiteral("iso_left"));
    QVERIFY(house.set_view_preset(QStringLiteral("photo_left")));
    QCOMPARE(house.view_preset(), QStringLiteral("photo_left"));
    QVERIFY(house.set_view_preset(QStringLiteral("iso_left")));
    QVERIFY(!house.set_view_preset(QStringLiteral("sideways")));
    QCOMPARE(house.error(), QStringLiteral("view_preset_invalid"));
    QCOMPARE(house.view_preset(), QStringLiteral("iso_left"));
  }

  void ai_house_plan_builds_rectangular_levels() {
    HouseController house;
    QVERIFY(house.apply_ai_plan(
        R"({"wall_width":6000,"wall_height":3000,"wall_thickness":200,)"
        R"("house_depth":8000,"floor_count":2})",
        QStringLiteral("house from the drawing")));
    QVERIFY(house.plan_mode());
    QVERIFY(house.plan_facade_enabled());
    QCOMPARE(house.plan_level_count(), 2);
    QCOMPARE(house.active_plan_level(), 0);
    QCOMPARE(house.plan_wall_count(), 8);
    QCOMPARE(house.shape(), QStringLiteral("house"));
    QCOMPARE(house.house_width(), 6000.0);
    QCOMPARE(house.house_depth(), 8000.0);
    QVERIFY(house.component_count() > 1);
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.ai_error().isEmpty());

    QVERIFY(!house.apply_ai_plan(
        R"({"wall_width":6000,"house_depth":8000,"floor_count":11})"));
    QCOMPARE(house.plan_level_count(), 2);
    QVERIFY(!house.apply_ai_plan(R"({"floor_count":2})"));
    QCOMPARE(house.plan_level_count(), 2);
    QVERIFY(!house.ai_error().isEmpty());
  }

  void ai_plan_without_settings_reports_missing_key() {
    HouseController house;
    house.plan_ai(QStringLiteral("x"), QString());
    QVERIFY(!house.ai_running());
    QVERIFY(house.ai_error().contains(QStringLiteral("AI key is not configured")));
    QCOMPARE(house.ai_status(), QStringLiteral("Ключ не настроен"));
  }

  void reference_photo_loads_and_rejects_invalid() {
    QTemporaryDir dir;
    const QString path = dir.filePath(QStringLiteral("reference.png"));
    QImage image(64, 48, QImage::Format_RGB32);
    image.fill(Qt::darkRed);
    QVERIFY(image.save(path));
    HouseController house;
    QVERIFY(house.set_reference_photo(path));
    QVERIFY(house.reference_photo_available());
    QCOMPARE(house.reference_photo_path(), path);
    QCOMPARE(house.reference_photo_url(), QUrl::fromLocalFile(path));
    house.clear_reference_photo();
    QVERIFY(!house.reference_photo_available());
    QVERIFY(!house.set_reference_photo(dir.filePath(QStringLiteral("missing.png"))));
    QCOMPARE(house.error(), QStringLiteral("reference_photo_invalid"));
  }

  void axonometric_render_is_a_shaded_3d_png() {
    HouseController house;
    const QImage image = house.render_axonometric_image();
    QVERIFY(!image.isNull());
    QCOMPARE(image.width(), 1920);
    QCOMPARE(image.height(), 1080);
    int warm_pixels = 0;
    for (int y = 0; y < image.height(); y += 2)
      for (int x = 0; x < image.width(); x += 2) {
        const QColor color = image.pixelColor(x, y);
        if (color.red() > color.blue() + 8) ++warm_pixels;
      }
    QVERIFY2(warm_pixels > 50000, qPrintable(QString::number(warm_pixels)));
    const QImage flat = house.render_elevation_image();
    QVERIFY(image != flat);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath(QStringLiteral("facade3d.png"));
    QVERIFY(house.render_axonometric(path));
    QImage saved(path);
    QVERIFY(!saved.isNull());
    QCOMPARE(saved.size(), image.size());

    QVERIFY(house.add_opening(2000, 900, 1200, 1200));
    const QImage opened = house.render_axonometric_image();
    QVERIFY(!opened.isNull());
    QVERIFY(opened != image);
  }

  void house_shape_has_four_walls_and_edits_openings_per_wall() {
    HouseController house;
    QVERIFY(house.set_shape(QStringLiteral("house")));
    QCOMPARE(house.shape(), QStringLiteral("house"));
    QCOMPARE(house.batten_count(), 86);
    QCOMPARE(house.panel_count(), 200);
    QCOMPARE(house.framing_count(), 0);
    QCOMPARE(house.row_count(), 10);
    QVERIFY(qAbs(house.step() - 346.0869565217391) < 1e-9);
    QVERIFY(house.geometry_ready());
    QCOMPARE(house.active_wall(), 0);
    QCOMPARE(house.active_wall_name(), QStringLiteral("Передняя"));

    QVERIFY(house.add_opening(2000, 900, 1200, 1200));
    QCOMPARE(house.framing_count(), 4);
    QCOMPARE(house.batten_count(), 81);
    const int front_openings_panels = house.panel_count();
    QVERIFY(front_openings_panels > 200);

    QVERIFY(house.set_active_wall(1));
    QCOMPARE(house.active_wall_name(), QStringLiteral("Правая"));
    QVERIFY(house.openings().isEmpty());
    QVERIFY(house.add_opening(2000, 900, 1200, 1200));
    QCOMPARE(house.framing_count(), 8);
    const int both_openings_panels = house.panel_count();
    QVERIFY(both_openings_panels > front_openings_panels);
    QVERIFY(house.set_active_wall(0));
    QCOMPARE(house.openings().size(), 1);

    // Invalid plan keeps the last valid house and its counters.
    QVERIFY(!house.set_parameter(QStringLiteral("house_width"), 0));
    QCOMPARE(house.error(), QStringLiteral("front_wall_invalid"));
    QCOMPARE(house.shape(), QStringLiteral("house"));
    QCOMPARE(house.panel_count(), both_openings_panels);
    QCOMPARE(house.framing_count(), 8);

    // Flat render follows the active wall: front 6000 wide, side 8000 wide.
    QVERIFY(house.set_active_wall(0));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString front_path = dir.filePath(QStringLiteral("front.png"));
    QVERIFY(house.render_elevation(front_path));
    QImage front(front_path);
    QVERIFY(!front.isNull());
    QCOMPARE(front.size(), QSize(1920, 1080));
    QVERIFY(house.set_active_wall(1));
    const QImage right = house.render_elevation_image();
    QCOMPARE(right.size(), QSize(1920, 1080));
    QVERIFY(!house.render_axonometric_image().isNull());

    // Switching back to a wall carries the active wall openings over.
    QVERIFY(house.set_shape(QStringLiteral("wall")));
    QCOMPARE(house.shape(), QStringLiteral("wall"));
    QCOMPARE(house.openings().size(), 1);
    QCOMPARE(house.framing_count(), 4);
    QCOMPARE(house.batten_count(), 14);
  }

  void house_plugin_contributes_workspace_and_tool() {
    PluginRegistry registry;
    register_house_plugin(registry);
    const QVariantMap workspace = registry.workspace(QStringLiteral("house"));
    QCOMPARE(workspace.value("title").toString(), QStringLiteral("Дом"));
    QCOMPARE(workspace.value("page").toString(), QStringLiteral("qrc:/HousePane.qml"));
    QCOMPARE(workspace.value("requires").toString(), QStringLiteral("modeling"));
    QCOMPARE(workspace.value("available").toBool(), true);
    QCOMPARE(registry.tools(QStringLiteral("house")).size(), 1);
    QCOMPARE(registry.tools(QStringLiteral("house")).at(0).toMap()
                 .value("id").toString(),
             QStringLiteral("facade"));
    if (HouseController{}.filament_available()) {
      const QVariantMap render = registry.workspace(QStringLiteral("render"));
      QCOMPARE(render.value(QStringLiteral("title")).toString(),
               QStringLiteral("Рендер"));
      QCOMPARE(render.value(QStringLiteral("page")).toString(),
               QStringLiteral("qrc:/RenderPane.qml"));
      QCOMPARE(render.value(QStringLiteral("requires")).toString(),
               QStringLiteral("modeling"));
    }
  }
  void material_assignments_persist_in_house_project() {
    QFile source(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                 QStringLiteral("/examples/photo-house-gable-carport.house"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto compiled =
        sketchcad::compile_house_declaration(source.readAll().toStdString());
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QCOMPARE(house.material_assignments().at("wall"), std::string("plaster_beige"));
    QVERIFY(house.set_material_assignment("wall", "brick_red"));
    QVERIFY(house.clear_material_assignment("roof"));
    const auto project = house.house_project();
    QVERIFY(project.has_value());
    QCOMPARE(project->settings.material_assignments.at("wall"),
             std::string("brick_red"));
    QVERIFY(!project->settings.material_assignments.count("roof"));
    QVERIFY(!house.set_material_assignment("not_a_slot", "brick_red"));
    QVERIFY(!house.set_material_assignment("wall", ""));
  }
  void materials_plugin_registers_workspace() {
    PluginRegistry registry;
    register_materials_plugin(registry);
    const QVariantMap workspace = registry.workspace(QStringLiteral("materials"));
    QCOMPARE(workspace.value(QStringLiteral("title")).toString(),
             QStringLiteral("Материалы"));
    QCOMPARE(workspace.value(QStringLiteral("page")).toString(),
             QStringLiteral("qrc:/MaterialsPane.qml"));
    QCOMPARE(workspace.value(QStringLiteral("requires")).toString(),
             QStringLiteral("modeling"));
  }

  void materials_controller_assigns_slot() {
    QFile source(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                 QStringLiteral("/examples/photo-house-gable-carport.house"));
    QVERIFY(source.open(QIODevice::ReadOnly));
    const auto compiled =
        sketchcad::compile_house_declaration(source.readAll().toStdString());
    QVERIFY2(compiled.ok, compiled.error.c_str());
    HouseController house;
    house.set_house_project(compiled.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    MaterialsController materials(&house);
    QCOMPARE(materials.materials().size(), 11);
    QCOMPARE(materials.surfaceSlots().size(), 10);
    QVERIFY(materials.assign(QStringLiteral("wall"),
                             QStringLiteral("brick_red")));
    const auto project = house.house_project();
    QVERIFY(project.has_value());
    QCOMPARE(project->settings.material_assignments.at("wall"),
             std::string("brick_red"));
    QVERIFY(materials.clear(QStringLiteral("roof")));
    const auto after_clear = house.house_project();
    QVERIFY(after_clear.has_value());
    QVERIFY(!after_clear->settings.material_assignments.count("roof"));
    QVERIFY(!materials.assign(QStringLiteral("missing"),
                              QStringLiteral("brick_red")));
  }
  void gable_infill_overhang_keeps_wall_solids() {
    sketchcad::Sketch plan;
    const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
      const auto a = plan.create_point(sketchcad::Position{x0, y0});
      const auto b = plan.create_point(sketchcad::Position{x1, y1});
      QVERIFY(a && b);
      QVERIFY(plan.create_line(*a, *b));
    };
    add_line(0, 0, 6000, 0);
    add_line(6000, 0, 6000, 8000);
    add_line(6000, 8000, 0, 8000);
    add_line(0, 8000, 0, 0);
    sketchcad::HouseProject project;
    sketchcad::HouseLevel level;
    level.plan = plan;
    level.height = 3000.0;
    level.wall_thickness = 250.0;
    project.levels.push_back(level);
    project.active_level = 0;

    sketchcad::HousePlanObject gable;
    gable.type_id = "gable_infill";
    gable.wall = 0;
    gable.offset = -125.0;
    gable.width = 6250.0;
    gable.height = 4000.0;
    gable.sill = 3000.0;
    gable.label = "Фронтон";
    project.levels.front().objects.push_back(gable);

    HouseController house;
    house.set_house_project(project);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));

    QTemporaryDir dir;
    const QString scene = dir.filePath(QStringLiteral("scene.json"));
    QString error;
    QVERIFY2(house.export_render_scene(scene, &error), qPrintable(error));
    QFile file(scene);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
    QVERIFY(document.isObject());
    const QJsonArray triangles =
        document.object().value(QStringLiteral("triangles")).toArray();
    QVERIFY(!triangles.isEmpty());
    double wall_area = 0.0;
    for (const QJsonValue& value : triangles) {
      const QJsonObject triangle = value.toObject();
      if (triangle.value(QStringLiteral("kind")).toInt() != 0) continue;
      const QJsonArray vertices =
          triangle.value(QStringLiteral("v")).toArray();
      QCOMPARE(vertices.size(), 3);
      double point[3][3] = {};
      for (int vertex = 0; vertex < 3; ++vertex) {
        const QJsonArray coordinates = vertices.at(vertex).toArray();
        QCOMPARE(coordinates.size(), 3);
        for (int axis = 0; axis < 3; ++axis)
          point[vertex][axis] = coordinates.at(axis).toDouble();
      }
      const double centroid_z =
          (point[0][2] + point[1][2] + point[2][2]) / 3.0;
      if (centroid_z >= 3000.0) continue;
      const double ax = point[1][0] - point[0][0];
      const double ay = point[1][1] - point[0][1];
      const double az = point[1][2] - point[0][2];
      const double bx = point[2][0] - point[0][0];
      const double by = point[2][1] - point[0][1];
      const double bz = point[2][2] - point[0][2];
      const double cx = ay * bz - az * by;
      const double cy = az * bx - ax * bz;
      const double cz = ax * by - ay * bx;
      wall_area += 0.5 * std::sqrt(cx * cx + cy * cy + cz * cz);
    }
    QVERIFY2(wall_area > 30000000.0,
             qPrintable(QStringLiteral("wall area below eave: %1 mm^2")
                            .arg(wall_area)));
  }
  void renders_measurement_generated_house() {
    sketchcad::house_ai::HouseMeasurementBrief brief;
    brief.width = 5000.0;
    brief.depth = 6000.0;
    brief.wall_height = 3000.0;
    brief.storeys = 1;
    brief.roof_kind = "gable";
    brief.roof_rise = 1400.0;
    brief.roof_overhang = 350.0;
    brief.facade = "siding";
    brief.window_count = 2;
    brief.window_width = 1300.0;
    brief.window_height = 1200.0;
    brief.door_count = 1;
    brief.door_height = 2050.0;
    const std::string declaration =
        sketchcad::house_ai::house_declaration_from_measurements(brief);
    const auto result = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(result.ok, result.error.c_str());
    HouseController house;
    house.set_house_project(result.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.geometry_ready());
    bool found = false;
    for (const QVariant& value : house.component_instances()) {
      if (value.toMap().value(QStringLiteral("component_id")).toString() ==
          QStringLiteral("roof.gable_y"))
        found = true;
    }
    QVERIFY(found);
  }

  void renders_component_only_house() {
    const auto result = sketchcad::compile_house_declaration(R"(
house "component-only-render"
units mm
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250
component roof.gable_y 1.0.0 as roof at 0 0 3000 set width 6000 set depth 8000 set height 1400
)");
    QVERIFY(result.ok);
    HouseController house;
    house.set_house_project(result.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.geometry_ready());
    QVERIFY(house.component_mode());
    QVERIFY(!house.plan_mode());
    QVERIFY(house.component_count() > 0);
  }

  void component_inspector_updates_placement_and_anchor() {
    const auto result = sketchcad::compile_house_declaration(R"(
house "component-placement"
units mm
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250
component roof.gable_y 1.0.0 as roof anchor roof_support set width 6000 set depth 8000 set height 1400
)");
    QVERIFY(result.ok);
    HouseController house;
    house.set_house_project(result.house);
    QVERIFY(house.component_mode());
    QVERIFY(house.set_component_transform(QStringLiteral("roof"), 100.0,
                                           200.0, 300.0, 10.0, 20.0, 30.0));
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    bool found = false;
    for (const QVariant& value : house.component_instances()) {
      const QVariantMap instance = value.toMap();
      if (instance.value(QStringLiteral("id")).toString() !=
          QStringLiteral("roof"))
        continue;
      found = true;
      QCOMPARE(instance.value(QStringLiteral("translation")).toList(),
               (QVariantList{100.0, 200.0, 300.0}));
      QCOMPARE(instance.value(QStringLiteral("rotation")).toList(),
               (QVariantList{10.0, 20.0, 30.0}));
    }
    QVERIFY(found);
    QVERIFY(!house.set_component_anchor(QStringLiteral("roof"),
                                        QStringLiteral("missing")));
    QVERIFY(!house.error().isEmpty());
    QVERIFY(!house.set_component_transform(QStringLiteral("roof"), 0.0,
                                           std::numeric_limits<double>::quiet_NaN(),
                                           0.0, 0.0, 0.0, 0.0));
  }

  void component_only_preserves_scene_settings() {
    const auto result = sketchcad::compile_house_declaration(R"(
house "component-scene-settings"
units mm
colors wall #112233 roof #445566 trim #778899 panel #aabbcc plinth #ddeeff
material wall plaster_beige
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250 material wall plaster_beige
component roof.gable_y 1.0.0 as roof anchor roof_support set width 6000 set depth 8000 set height 1400
)");
    QVERIFY(result.ok);
    HouseController house;
    house.set_house_project(result.house);
    QVERIFY(house.component_mode());
    QCOMPARE(house.plan_wall_color(), QStringLiteral("#112233"));
    QCOMPARE(house.plan_roof_color(), QStringLiteral("#445566"));
    QCOMPARE(house.plan_trim_color(), QStringLiteral("#778899"));
    QCOMPARE(house.plan_wall_finish(), QStringLiteral("plaster"));
    const auto project = house.house_project();
    QVERIFY(project.has_value());
    QCOMPARE(QString::fromStdString(project->settings.wall_color),
             QStringLiteral("#112233"));
    QCOMPARE(QString::fromStdString(project->settings.roof_color),
             QStringLiteral("#445566"));
    QCOMPARE(project->settings.wall_finish, "plaster");
    const auto material = project->settings.material_assignments.find("wall");
    QVERIFY(material != project->settings.material_assignments.end());
    QCOMPARE(material->second, "plaster_beige");
  }

  void component_only_viewer_bounds_include_triangles() {
    const auto result = sketchcad::compile_house_declaration(R"(
house "wide-component-house"
units mm
component house.shell 1.0.0 as shell set width 13650 set depth 9650 set height 3000 set wall_thickness 250
component roof.hip 1.0.0 as roof anchor roof_support set width 13650 set depth 9650 set height 2400
)");
    QVERIFY(result.ok);
    HouseController house;
    house.set_house_project(result.house);
    QVERIFY(house.component_mode());
    const QVariantMap bounds = house.viewer_bounds();
    QVERIFY(!bounds.isEmpty());
    const double min_x = bounds.value(QStringLiteral("min_x")).toDouble();
    const double max_x = bounds.value(QStringLiteral("max_x")).toDouble();
    QVERIFY2(max_x - min_x >= 13649.0,
             qPrintable(QStringLiteral("bounds width=%1").arg(max_x - min_x)));
  }

  void sketch_contour_becomes_component_only_house() {
    sketchcad::Sketch contour;
    QVERIFY(contour.create_polyline(
                {{{4500, 0}, {12000, 0}, {12000, 8000}, {0, 8000},
                  {0, 2500}, {4500, 2500}}},
                true).has_value());
    HouseController house;
    house.set_plan_provider([&contour] { return contour; });
    QVERIFY(house.use_current_sketch_as_component_footprint());
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.component_mode());
    const auto project = house.house_project();
    QVERIFY(project.has_value());
    QVERIFY(project->levels.empty());
    QVERIFY(project->component_root.has_value());
    bool shell = false;
    bool roof = false;
    for (const auto& child : project->component_root->children) {
      shell = shell || child.component_id == "house.shell_polygon";
      roof = roof || child.component_id == "roof.hip";
    }
    QVERIFY(shell);
    QVERIFY(roof);
    QVERIFY(!house.viewer_bounds().isEmpty());
  }

  void ai_cannot_change_confirmed_contour() {
    sketchcad::Sketch contour;
    QVERIFY(contour.create_polyline(
                {{{4500, 0}, {12000, 0}, {12000, 8000}, {0, 8000},
                  {0, 2500}, {4500, 2500}}},
                true).has_value());
    HouseController house;
    house.set_plan_provider([&contour] { return contour; });
    QVERIFY(house.use_current_sketch_as_component_footprint());
    QVERIFY(!house.apply_ai_declaration(QStringLiteral(
        "house \"bad\"\nunits mm\n"
        "component house.shell 1.0.0 as shell set width 12000 set depth 8000 "
        "set height 3000 set wall_thickness 200\n")));
    QVERIFY(house.ai_error().contains(
        QStringLiteral("ai_locked_footprint_changed")));
  }

  void component_only_house_project_roundtrips() {
    const auto result = sketchcad::compile_house_declaration(R"(
house "component-only-roundtrip"
units mm
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250
component roof.gable_y 1.0.0 as roof at 0 0 3000 set width 6000 set depth 8000 set height 1400
)");
    QVERIFY(result.ok);
    HouseController house;
    house.set_house_project(result.house);
    QVERIFY(house.component_mode());
    const auto project = house.house_project();
    QVERIFY(project.has_value());
    sketchcad::ProjectData data;
    data.house = *project;
    const auto encoded = sketchcad::encode_project(data);
    QVERIFY(encoded.has_value());
    const auto decoded = sketchcad::decode_project(*encoded);
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& reloaded = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(reloaded.house.has_value());
    QVERIFY(reloaded.house->levels.empty());
    QVERIFY(reloaded.house->component_root.has_value());
  }

  void renders_component_house_example() {
    const std::string declaration =
        sketchcad::house_ai::house_decl_reference_text("component_house");
    const auto result = sketchcad::compile_house_declaration(declaration);
    QVERIFY(result.ok);
    HouseController house;
    house.set_house_project(result.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.geometry_ready());
    QVERIFY(house.component_count() > 0);
    bool found = false;
    for (const QVariant& value : house.component_instances()) {
      if (value.toMap().value(QStringLiteral("component_id")).toString() ==
          QStringLiteral("roof.gable_y"))
        found = true;
    }
    QVERIFY(found);
  }

  void renders_nested_component_children() {
    const auto with = sketchcad::compile_house_declaration(R"(
house "component-nested-render"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_trimmed 1.0.0 as main_roof at 0 0 3000
component roof.trim_gable_y 1.0 0 as main_trim in main_roof use trim at 0 0 0
)");
    QVERIFY(!with.ok);
    const auto nested = sketchcad::compile_house_declaration(R"(
house "component-nested-render"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_trimmed 1.0.0 as main_roof at 0 0 3000
component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim at 0 0 0
)");
    QVERIFY(nested.ok);
    HouseController house;
    house.set_house_project(nested.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.geometry_ready());
    QVERIFY(house.component_count() > 0);
  }

  void renders_component_root_children() {
    const auto without = sketchcad::compile_house_declaration(R"(
house "component-render-base"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
)");
    QVERIFY(without.ok);
    HouseController base;
    base.set_house_project(without.house);
    const int base_components = base.component_count();
    const auto with = sketchcad::compile_house_declaration(R"(
house "component-render"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof at 0 0 3000 set width 6000
)");
    QVERIFY(with.ok);
    HouseController house;
    house.set_house_project(with.house);
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.geometry_ready());
    QVERIFY(house.component_count() > base_components);
  }

  void component_browser_adds_and_removes_component() {
    const auto result = sketchcad::compile_house_declaration(R"(
house "component-browser"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
)");
    QVERIFY(result.ok);
    HouseController house;
    house.set_house_project(result.house);
    const int before = house.component_count();
    QVERIFY(house.add_component(QStringLiteral("roof.gable_y"),
                                QStringLiteral("1.0.0"),
                                QStringLiteral("browser_roof"), 0.0, 0.0,
                                3000.0, {}, {}));
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.component_count() > before);
    bool found = false;
    for (const QVariant& value : house.component_instances()) {
      const QVariantMap instance = value.toMap();
      if (instance.value(QStringLiteral("path")).toString() ==
          QStringLiteral("browser_roof")) {
        found = true;
        QCOMPARE(instance.value(QStringLiteral("component_id")).toString(),
                 QStringLiteral("roof.gable_y"));
        QVERIFY(instance.value(QStringLiteral("topLevel")).toBool());
      }
    }
    QVERIFY(found);
    QVERIFY(house.remove_component(QStringLiteral("browser_roof")));
    QVERIFY(house.error().isEmpty());
    QVERIFY(house.component_instances().isEmpty());
  }

  void component_inspector_updates_parameters_and_material() {
    const auto result = sketchcad::compile_house_declaration(R"(
house "component-inspector"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
)");
    QVERIFY(result.ok);
    HouseController house;
    house.set_house_project(result.house);
    QVERIFY(house.add_component(QStringLiteral("roof.gable_y"),
                                QStringLiteral("1.0.0"),
                                QStringLiteral("browser_roof"), 0.0, 0.0,
                                3000.0, {}, {}));
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.set_component_parameter(QStringLiteral("browser_roof"),
                                          QStringLiteral("width"),
                                          QStringLiteral("6400")));
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    QVERIFY(house.set_component_material(QStringLiteral("browser_roof"),
                                         QStringLiteral("roof"),
                                         QStringLiteral("roof_brown")));
    QVERIFY2(house.error().isEmpty(), qPrintable(house.error()));
    bool found = false;
    for (const QVariant& value : house.component_instances()) {
      const QVariantMap instance = value.toMap();
      if (instance.value(QStringLiteral("id")).toString() !=
          QStringLiteral("browser_roof"))
        continue;
      found = true;
      const QVariantMap parameters =
          instance.value(QStringLiteral("parameters")).toMap();
      QCOMPARE(parameters.value(QStringLiteral("width")).toString(),
               QStringLiteral("6400"));
      const QVariantMap materials =
          instance.value(QStringLiteral("materials")).toMap();
      QCOMPARE(materials.value(QStringLiteral("roof")).toString(),
               QStringLiteral("roof_brown"));
    }
    QVERIFY(found);
    QVERIFY(!house.set_component_parameter(QStringLiteral("browser_roof"),
                                           QStringLiteral("missing"),
                                           QStringLiteral("1")));
    QVERIFY(!house.set_component_material(QStringLiteral("browser_roof"),
                                          QStringLiteral("bad_slot"),
                                          QStringLiteral("roof_brown")));
    bool intact = false;
    for (const QVariant& value : house.component_instances()) {
      const QVariantMap instance = value.toMap();
      if (instance.value(QStringLiteral("id")).toString() !=
          QStringLiteral("browser_roof"))
        continue;
      intact = instance.value(QStringLiteral("parameters"))
                   .toMap()
                   .value(QStringLiteral("width"))
                   .toString() == QStringLiteral("6400");
    }
    QVERIFY(intact);
  }

  void component_library_lists_file_components() {
    HouseController house;
    const QVariantList library = house.component_library();
    bool found = false;
    for (const QVariant& value : library) {
      const QVariantMap component = value.toMap();
      if (component.value(QStringLiteral("id")).toString() ==
          QStringLiteral("roof.gable_y")) {
        found = true;
        QVERIFY(!component.value(QStringLiteral("parameters"))
                     .toList()
                     .isEmpty());
        break;
      }
    }
    QVERIFY(found);
  }
};

QTEST_MAIN(HouseControllerTest)
#include "house_controller_test.moc"
