#include <QGuiApplication>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QQuickStyle>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTimer>
#include <QUrl>
#include <cstdio>
#include <numbers>

#include "ai_settings.h"
#include "project_session.h"
#include "recovery_coordinator.h"
#include "sketch_controller.h"
#ifdef SKETCHCAD_WITH_HOUSE
#include "house/house_controller.h"
#include "photo/photo_render_controller.h"
#include "house/house_plugin.h"
#ifdef SKETCHCAD_WITH_COORDINATOR
#include "ai/coordinator_controller.h"
#endif
#include "materials/materials_controller.h"
#include "materials/materials_plugin.h"
#include "plugins/plugin_registry.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch.h"
#endif
#ifdef SKETCHCAD_WITH_MODELING
#include <QDebug>
#include <QImageWriter>
#include <QImage>
#include <QPointer>
#include "ai_controller.h"
#include "cad_view.h"
#include "part_controller.h"
#include "script_controller.h"
#include <QQmlEngine>
#endif
int main(int argc, char** argv) {
#if defined(SKETCHCAD_WITH_MODELING) && defined(Q_OS_LINUX) && \
    !defined(Q_OS_ANDROID)
  // The vcpkg OCCT package is currently built without EGL, so its EGL driver
  // is a stub. Keep the working XWayland/xcb path by default; a build made
  // with USE_EGL=ON can opt into native Wayland with SKETCHCAD_NATIVE_WAYLAND=1.
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM") &&
      !qEnvironmentVariableIsEmpty("DISPLAY") &&
      !qEnvironmentVariableIsSet("SKETCHCAD_NATIVE_WAYLAND")) {
    qputenv("QT_QPA_PLATFORM", "xcb");
  }
  if (qEnvironmentVariableIsEmpty("QSG_RHI_BACKEND"))
    qputenv("QSG_RHI_BACKEND", "opengl");
#endif
  QGuiApplication app(argc, argv);
  // Before any standard path lookup: names the recovery directory and the
  // QSettings scope used by AI settings.
  QCoreApplication::setOrganizationName("SketchCAD");
  QCoreApplication::setApplicationName("SketchCAD");
  QQuickStyle::setStyle("Material");
  SketchController controller;
  ProjectSession project(controller);
  const int root_at = app.arguments().indexOf("--recovery-root");
  auto store = std::make_unique<recovery::Store>(
      root_at >= 0 && root_at + 1 < app.arguments().size()
          ? app.arguments()[root_at + 1]
          : recovery::Store::default_root());
  if (!store->start())
    qWarning("Recovery checkpoints are unavailable in %s",
             qPrintable(store->root()));
  RecoveryCoordinator recovery(controller, project, std::move(store));
  project.set_recovery(&recovery);
  AiSettings ai_settings;
#ifdef SKETCHCAD_WITH_MODELING
  // Part mode: registered before the engine so Main.qml sees the `part`
  // context property; the pane itself is loaded lazily from PartPane.qml.
  qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
  PartController part(controller);
  AiController ai(part, &ai_settings);
  ScriptController script;
#ifdef SKETCHCAD_WITH_HOUSE
  HouseController house;
  house.set_ai_settings(&ai_settings);
  house.set_plan_provider([&controller] { return controller.document().sketch(); });
  house.set_plan_loader([&controller](const sketchcad::Sketch& plan) {
    return controller.load_plan_sketch(plan);
  });
  project.set_house_export([&house] { return house.house_project(); });
  project.set_house_import(
      [&house](const std::optional<sketchcad::HouseProject>& saved) {
        house.set_house_project(saved);
      });
  QObject::connect(&controller, &SketchController::changed, &house,
                   [&house] { house.refresh_plan(); });
  register_house_plugin(*PluginRegistry::instance());
  MaterialsController materials(&house);
  register_materials_plugin(*PluginRegistry::instance());
  PhotoRenderController photo_render(house);
#ifdef SKETCHCAD_WITH_COORDINATOR
  CoordinatorController coordinator(house, part, &materials, &ai_settings);
#endif
#endif
  const auto sync_project_directory = [&project, &part] {
    const QUrl url = project.file_url();
    const QString directory =
        url.isLocalFile() && !url.toLocalFile().isEmpty()
            ? QFileInfo(url.toLocalFile()).absolutePath()
            : QString();
    part.set_project_directory(directory);
  };
  QObject::connect(&project, &ProjectSession::document_replaced, &part,
                   sync_project_directory);
  QObject::connect(&project, &ProjectSession::changed, &part,
                   sync_project_directory);
#endif
  QQmlApplicationEngine engine;
  engine.rootContext()->setContextProperty("sketch", &controller);
  engine.rootContext()->setContextProperty("project", &project);
  engine.rootContext()->setContextProperty("recovery", &recovery);
  engine.rootContext()->setContextProperty("aiSettings", &ai_settings);
#ifdef SKETCHCAD_WITH_MODELING
  engine.rootContext()->setContextProperty("part", &part);
  engine.rootContext()->setContextProperty("ai", &ai);
  engine.rootContext()->setContextProperty("script", &script);
#ifdef SKETCHCAD_WITH_HOUSE
  engine.rootContext()->setContextProperty("house", &house);
  engine.rootContext()->setContextProperty("materials", &materials);
  engine.rootContext()->setContextProperty("photoRender", &photo_render);
#ifdef SKETCHCAD_WITH_COORDINATOR
  engine.rootContext()->setContextProperty("coordinator", &coordinator);
#endif
#endif
#endif
  engine.load(QUrl("qrc:/Main.qml"));
  if (engine.rootObjects().isEmpty()) return 1;
#ifdef SKETCHCAD_WITH_MODELING
  auto* main_window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
  QObject::connect(&app, &QCoreApplication::aboutToQuit, main_window, [main_window] {
    // Release the OCCT renderer while the native drawable still exists.
    main_window->setPersistentSceneGraph(false);
    main_window->setPersistentGraphics(false);
    main_window->hide();
    main_window->releaseResources();
  });
  // Real-GL harness for selected-edge picking (solid-edge-fillet.adoc): the
  // scripted tap lands on the projected midpoint of the front-right vertical
  // edge of the 50x20x20 box, so projection, OCCT picking, selection, preview
  // and commit all run against the real renderer. Offscreen tests do not
  // replace this run.
#ifdef SKETCHCAD_WITH_HOUSE
  // Real-GL harness for the house plugin: opens the workspace, waits for the
  // OCCT view, then saves the deterministic elevation render and the window.
  const int house_smoke_at = app.arguments().indexOf("--house-smoke");
  if (house_smoke_at >= 0 && house_smoke_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[house_smoke_at + 1];
    QTimer::singleShot(700, &app, [&, shot] {
      const bool entered = QMetaObject::invokeMethod(main_window, "enterHouseMode") &&
                           main_window->property("houseMode").toBool();
      QTimer::singleShot(900, &app, [&, shot, entered] {
        auto* loader = main_window->findChild<QObject*>("pluginPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item")) : nullptr;
        auto* view = pane ? pane->findChild<CadView*>("houseView") : nullptr;
        const bool geometry = house.geometry_ready() && house.batten_count() > 0;
        const bool rendered = house.render_elevation(shot);
        const bool rendered3d =
            house.render_axonometric(shot + QStringLiteral(".3d.png"));
        HouseController house_preview;
        const bool house_shape = house_preview.set_shape(QStringLiteral("house"));
        const bool rendered_house =
            house_shape &&
            house_preview.render_axonometric(shot + QStringLiteral(".house.3d.png"));
        const auto frame = main_window->grabWindow();
        const bool saved = !frame.isNull() &&
                           frame.save(shot + QStringLiteral(".window.png"));
        const bool frames = view && view->rendered_frames() >= 1 &&
                            view->error().isEmpty();
        const bool camera = view && view->camera_state().valid;
        bool camera_render = true;
#ifdef SKETCHCAD_WITH_FILAMENT
        camera_render = camera && house.render_preview(QStringLiteral("filament"));
#endif
        const bool ok = entered && pane && view && geometry && rendered &&
                        rendered3d && rendered_house && saved && frames && camera &&
                        camera_render;
        std::fprintf(stderr,
                     "house smoke: enter=%d pane=%d view=%d geometry=%d render=%d "
                     "render3d=%d house=%d frames=%d saved=%d camera=%d "
                     "camera_render=%d\n",
                     entered, pane != nullptr, view != nullptr, geometry, rendered,
                     rendered3d, rendered_house, frames, saved, camera,
                     camera_render);
        if (!ok) {
          app.exit(15);
          return;
        }
        // Switch the live workspace to the four-wall house and verify the
        // real OCCT view and the 3D render of the same state.
        if (!house.set_shape(QStringLiteral("house"))) {
          std::fprintf(stderr, "house smoke live: shape switch failed\n");
          app.exit(15);
          return;
        }
        QTimer::singleShot(1000, &app, [&, shot] {
          const auto house_frame = main_window->grabWindow();
          const bool saved_house =
              !house_frame.isNull() &&
              house_frame.save(shot + QStringLiteral(".house.window.png"));
          const bool house_rendered = house.render_axonometric(
              shot + QStringLiteral(".house.live.3d.png"));
          const bool house_counts =
              house.batten_count() == 74 && house.panel_count() == 200;
          std::fprintf(stderr,
                       "house smoke live: battens=%d panels=%d render=%d saved=%d\n",
                       house.batten_count(), house.panel_count(), house_rendered,
                       saved_house);
          app.exit(saved_house && house_rendered && house_counts ? 0 : 15);
        });
      });
    });
  }
#endif
#ifdef SKETCHCAD_WITH_HOUSE
  const int house_plan_smoke_at = app.arguments().indexOf("--house-plan-smoke");
  if (house_plan_smoke_at >= 0 &&
      house_plan_smoke_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[house_plan_smoke_at + 1];
    QTimer::singleShot(700, &app, [&, shot] {
      sketchcad::Sketch plan;
      const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
        const auto a = plan.create_point(sketchcad::Position{x0, y0});
        const auto b = plan.create_point(sketchcad::Position{x1, y1});
        return a && b && plan.create_line(*a, *b);
      };
      const bool plan_built = add_line(0, 0, 4000, 0) &&
                              add_line(4000, 0, 4000, 3000) &&
                              add_line(4000, 3000, 0, 3000) &&
                              add_line(0, 3000, 0, 0);
      const bool replaced = plan_built && controller.document().replace(
          plan, 0, false);
      const bool entered =
          QMetaObject::invokeMethod(main_window, "enterHouseMode") &&
          main_window->property("houseMode").toBool();
      QTimer::singleShot(900, &app, [&, shot, replaced, entered] {
        auto* loader = main_window->findChild<QObject*>("pluginPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                            : nullptr;
        auto* view = pane ? pane->findChild<CadView*>("houseView") : nullptr;
        const bool used = house.use_current_sketch_as_plan();
        QTimer::singleShot(900, &app, [&, shot, replaced, entered, used, view] {
          const bool saved =
              main_window->grabWindow().save(shot + QStringLiteral(".png"));
          const bool ok = replaced && entered && used && view &&
                          house.plan_mode() && house.plan_wall_count() == 4 &&
                          house.geometry_ready() && saved;
          std::fprintf(stderr,
                       "house plan smoke: replaced=%d entered=%d used=%d view=%d "
                       "mode=%d walls=%d geometry=%d saved=%d\n",
                       replaced, entered, used, view != nullptr,
                       house.plan_mode(), house.plan_wall_count(),
                       house.geometry_ready(), saved);
          app.exit(ok ? 0 : 15);
        });
      });
    });
  }
  const int house_roof_smoke_at = app.arguments().indexOf("--house-roof-smoke");
  if (house_roof_smoke_at >= 0 &&
      house_roof_smoke_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[house_roof_smoke_at + 1];
    QTimer::singleShot(700, &app, [&, shot] {
      sketchcad::Sketch plan;
      const auto add_line = [&plan](double x0, double y0, double x1, double y1) {
        const auto a = plan.create_point(sketchcad::Position{x0, y0});
        const auto b = plan.create_point(sketchcad::Position{x1, y1});
        return a && b && plan.create_line(*a, *b);
      };
      const bool plan_built = add_line(0, 0, 15000, 0) &&
                              add_line(15000, 0, 15000, 9200) &&
                              add_line(15000, 9200, 0, 9200) &&
                              add_line(0, 9200, 0, 0);
      const bool replaced = plan_built && controller.document().replace(
          plan, 0, false);
      const bool entered =
          QMetaObject::invokeMethod(main_window, "enterHouseMode") &&
          main_window->property("houseMode").toBool();
      QTimer::singleShot(900, &app, [&, shot, replaced, entered] {
        auto* loader = main_window->findChild<QObject*>("pluginPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                            : nullptr;
        auto* view = pane ? pane->findChild<CadView*>("houseView") : nullptr;
        const bool used = house.use_current_sketch_as_plan();
        house.set_plan_roof_height(2500);
        house.set_plan_roof_overhang(500);
        const bool roofed = house.set_plan_roof_enabled(true);
        const bool slabbed = house.set_plan_slab_enabled(true);
        const bool opened = house.add_opening(6000, 900, 1800, 1200);
        QTimer::singleShot(900, &app, [&, shot, replaced, entered, used, roofed, slabbed, opened, view] {
          const bool saved =
              main_window->grabWindow().save(shot + QStringLiteral(".png"));
          const bool ok = replaced && entered && used && roofed && slabbed && opened &&
                          view && house.plan_roof_enabled() &&
                          house.plan_slab_enabled() &&
                          house.plan_wall_count() == 4 &&
                          house.openings().size() == 1 &&
                          house.component_count() == 3 &&
                          house.geometry_ready() && saved;
          std::fprintf(stderr,
                       "house concept smoke: replaced=%d entered=%d used=%d roofed=%d "
                       "slabbed=%d opened=%d view=%d roof=%d slab=%d openings=%d "
                       "walls=%d components=%d geometry=%d saved=%d\n",
                       replaced, entered, used, roofed, slabbed, opened,
                       view != nullptr, house.plan_roof_enabled(),
                       house.plan_slab_enabled(),
                       static_cast<int>(house.openings().size()),
                       house.plan_wall_count(), house.component_count(),
                       house.geometry_ready(), saved);
          app.exit(ok ? 0 : 15);
        });
      });
    });
  }
  const int house_s86_smoke_at = app.arguments().indexOf("--house-s86-smoke");
  if (house_s86_smoke_at >= 0) {
    const QString shot = app.arguments().value(house_s86_smoke_at + 1);
    const QString project_path =
        app.arguments().value(house_s86_smoke_at + 2,
                              QStringLiteral("examples/s86-concept.sketchcad"));
    QTimer::singleShot(700, &app, [&, shot, project_path] {
      QFile file(project_path);
      if (!file.open(QIODevice::ReadOnly)) {
        app.exit(16);
        return;
      }
      const QByteArray bytes = file.readAll();
      const auto decoded = sketchcad::decode_project(bytes.toStdString());
      if (!std::holds_alternative<sketchcad::ProjectData>(decoded)) {
        app.exit(17);
        return;
      }
      const auto project = std::get<sketchcad::ProjectData>(decoded);
      const bool replaced = controller.document().replace(project.sketch, 0, false);
      const bool entered =
          QMetaObject::invokeMethod(main_window, "enterHouseMode") &&
          main_window->property("houseMode").toBool();
      QTimer::singleShot(700, &app, [&, shot, project, replaced, entered] {
        const bool loaded = (house.set_house_project(project.house), house.plan_mode());
        auto* loader = main_window->findChild<QObject*>("pluginPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                            : nullptr;
        auto* view = pane ? pane->findChild<CadView*>("houseView") : nullptr;
        QTimer::singleShot(900, &app, [&, shot, project, replaced, entered, loaded, view] {
          const bool saved =
              main_window->grabWindow().save(shot + QStringLiteral(".png"));
          const bool ok = replaced && entered && loaded && view &&
                          house.plan_mode() && house.plan_wall_count() > 15 &&
                          house.plan_roof_enabled() && house.plan_slab_enabled() &&
                          house.plan_facade_enabled() && house.error().isEmpty() &&
                          house.geometry_ready() && saved;
          std::fprintf(stderr,
                       "house S86 smoke: replaced=%d entered=%d loaded=%d view=%d "
                       "mode=%d walls=%d roof=%d slab=%d facade=%d errors=%s "
                       "components=%d geometry=%d saved=%d\n",
                       replaced, entered, loaded, view != nullptr,
                       house.plan_mode(), house.plan_wall_count(),
                       house.plan_roof_enabled(), house.plan_slab_enabled(),
                       house.plan_facade_enabled(), qPrintable(house.error()),
                       house.component_count(), house.geometry_ready(), saved);
          app.exit(ok ? 0 : 15);
        });
      });
    });
  }
#endif
  const int edge_smoke_at = app.arguments().indexOf("--edge-fillet-smoke");
  if (edge_smoke_at >= 0 && edge_smoke_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[edge_smoke_at + 1];
    QTimer::singleShot(600, &app, [&, shot] {
      controller.set_snap_enabled(false);
      controller.set_tool("rectangle");
      for (const QPointF p : {controller.screen_of(10, 10),
                              controller.screen_of(60, 30)}) {
        controller.press(p.x(), p.y());
        controller.release(p.x(), p.y());
      }
      const bool entered = QMetaObject::invokeMethod(main_window, "enterPartMode") &&
                           main_window->property("partMode").toBool();
      const bool previewed = part.begin_preview() && part.preview_height(20);
      const bool committed = part.confirm() && part.has_extrusion();
      const double base = part.volume();
      QTimer::singleShot(900, &app, [&, shot, entered, previewed, committed, base] {
        auto* loader = main_window->findChild<QObject*>("partPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item")) : nullptr;
        auto* view = pane ? pane->findChild<CadView*>("cadView") : nullptr;
        // Front-right vertical edge of the extruded box, normalized to bounds.
        const QVariantList edge{1., 0., 0., 1., 0., 1.};
        const bool queued = view && view->pick_edge_at_reference(edge);
        QTimer::singleShot(900, &app, [&, shot, entered, previewed, committed,
                                       base, view, queued] {
          const bool selected = queued && part.selected_edge_count() == 1;
          const bool preview = selected && part.begin_selected_fillet() &&
                               part.can_confirm() && part.volume() < base;
          const bool confirmed = preview && part.confirm() &&
                                 part.selected_edge_count() == 0 &&
                                 part.volume() < base;
          const auto frame = main_window->grabWindow();
          QImageWriter probe(shot, "png");
          const bool saved = !frame.isNull() && probe.write(frame);
          const bool frames = view && view->rendered_frames() >= 2 &&
                              view->error().isEmpty();
          const bool ok = entered && previewed && committed && selected &&
                          preview && confirmed && saved && frames;
          std::fprintf(stderr,
                       "edge smoke: enter=%d preview=%d commit=%d selected=%d "
                       "fillet=%d confirm=%d frames=%d saved=%d\n",
                       entered, previewed, committed, selected, preview,
                       confirmed, frames, saved);
          qInfo().noquote() << "edge smoke: enter" << entered << "previewed"
                            << previewed << "committed" << committed
                            << "selected" << selected << "preview" << preview
                            << "confirmed" << confirmed << "volume" << part.volume()
                            << "base" << base << "error"
                            << (view ? view->error() : QStringLiteral("no view"));
          app.exit(ok ? 0 : 7);
        });
      });
    });
  }
  // Real-GL harness for the AI preview UI: opens the panel, submits a goal,
  // waits for the worker, applies the preview and captures the result.
  const int ai_ui_at = app.arguments().indexOf("--ai-ui-smoke");
  if (ai_ui_at >= 0 && ai_ui_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[ai_ui_at + 1];
    QTimer::singleShot(700, &app, [&, shot] {
      QMetaObject::invokeMethod(main_window, "enterPartMode");
      QTimer::singleShot(700, &app, [&, shot] {
        auto* open = main_window->findChild<QObject*>("openAi");
        auto* goal = main_window->findChild<QObject*>("aiGoal");
        auto* run = main_window->findChild<QObject*>("aiRun");
        const bool started = open && goal && run &&
            QMetaObject::invokeMethod(open, "clicked") &&
            goal->setProperty("text", "Build a 60x40x16 plate with a centered "
                                       "diameter 12 through hole.") &&
            QMetaObject::invokeMethod(run, "clicked");
        if (!started) {
          std::fprintf(stderr, "ai ui smoke: controls missing\n");
          app.exit(10);
          return;
        }
        auto* timer = new QTimer(&app);
        auto* ticks = new int(0);
        QObject::connect(timer, &QTimer::timeout, &app, [&, shot, timer, ticks] {
          ++*ticks;
          if (ai.running()) {
            if (*ticks > 480) {
              std::fprintf(stderr, "ai ui smoke: timeout status=%s error=%s\n",
                           ai.status().toUtf8().constData(),
                           ai.error().toUtf8().constData());
              app.exit(11);
            }
            return;
          }
          if (!ai.previewing()) {
            std::fprintf(stderr, "ai ui smoke: no preview: %s\n",
                         ai.error().toUtf8().constData());
            app.exit(12);
            return;
          }
          auto* apply = main_window->findChild<QObject*>("aiApply");
          const bool applied = apply &&
              apply->property("enabled").toBool() &&
              QMetaObject::invokeMethod(apply, "clicked");
          QTimer::singleShot(900, &app, [&, shot, applied] {
            const auto frame = main_window->grabWindow();
            QImageWriter probe(shot, "png");
            const bool saved = !frame.isNull() && probe.write(frame);
            const bool ok = applied && part.has_extrusion() && saved &&
                            part.volume() > 30000;
            std::fprintf(stderr,
                         "ai ui smoke: apply=%d volume=%.3f saved=%d\n",
                         applied, part.volume(), saved);
            app.exit(ok ? 0 : 13);
          });
        });
        timer->start(500);
      });
    });
  }
#ifdef SKETCHCAD_WITH_COORDINATOR
  // Live app-chat harness: runs the coordinator on a house reference and waits
  // for the judge-driven house loop to finish. Verifies the report path in the
  // final coordinator text so it also proves the review loop ran.
  const int house_ai_at = app.arguments().indexOf("--house-ai-smoke");
  if (house_ai_at >= 0 && house_ai_at + 2 < app.arguments().size()) {
    const QString shot = app.arguments()[house_ai_at + 1];
    const QString reference = app.arguments()[house_ai_at + 2];
    const QString goal = app.arguments().value(
        house_ai_at + 3,
        QStringLiteral("Reproduce the attached house as closely as possible. "
                       "Use set_house_declaration with a complete house-decl; "
                       "match geometry, roof, openings, carport, materials and "
                       "scene."));
    QTimer::singleShot(700, &app, [&, shot, reference, goal] {
      QMetaObject::invokeMethod(main_window, "enterHouseMode");
      QTimer::singleShot(900, &app, [&, shot, reference, goal] {
        coordinator.set_workspace(QStringLiteral("house"));
        const QDir eval_root(QStandardPaths::writableLocation(
                                 QStandardPaths::AppDataLocation) +
                             QStringLiteral("/house-ai-evals"));
        const int reports_before =
            eval_root.exists()
                ? eval_root.entryList(QDir::AllDirs | QDir::NoDotAndDotDot).size()
                : 0;
        coordinator.run(goal, reference);
        auto* timer = new QTimer(&app);
        auto* ticks = new int(0);
        QObject::connect(timer, &QTimer::timeout, &app,
                         [&, shot, timer, ticks, reports_before] {
          ++*ticks;
          if (coordinator.running()) {
            if (*ticks > 2400) {
              std::fprintf(stderr,
                           "house ai smoke: timeout status=%s error=%s\n",
                           coordinator.status().toUtf8().constData(),
                           coordinator.error().toUtf8().constData());
              app.exit(11);
            }
            return;
          }
          const auto frame = main_window->grabWindow();
          QImageWriter probe(shot, "png");
          const bool saved = !frame.isNull() && probe.write(frame);
          const QDir eval_root(QStandardPaths::writableLocation(
                                   QStandardPaths::AppDataLocation) +
                               QStringLiteral("/house-ai-evals"));
          const int reports_after =
              eval_root.exists()
                  ? eval_root.entryList(QDir::AllDirs | QDir::NoDotAndDotDot).size()
                  : 0;
          const bool report = reports_after > reports_before;
          std::fprintf(stderr,
                       "house ai smoke: report=%d saved=%d error=%s text=%s\n",
                       report ? 1 : 0, saved ? 1 : 0,
                       coordinator.error().toUtf8().constData(),
                       coordinator.text().left(300).toUtf8().constData());
          timer->stop();
          app.exit(report && saved ? 0 : 12);
        });
        timer->start(500);
      });
    });
  }
#endif
  // Real-GL harness for a bounded top cut (bounded-cut.adoc): extrudes a box,
  // draws a top circle, previews depth 2, edits it to depth 4 and commits.
  // Offscreen controller/QML tests do not replace this renderer run.
  const int bounded_at = app.arguments().indexOf("--bounded-cut-smoke");
  if (bounded_at >= 0 && bounded_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[bounded_at + 1];
    QTimer::singleShot(600, &app, [&, shot] {
      controller.set_snap_enabled(false);
      controller.set_tool("rectangle");
      for (const QPointF p : {controller.screen_of(10, 10),
                              controller.screen_of(60, 30)}) {
        controller.press(p.x(), p.y());
        controller.release(p.x(), p.y());
      }
      const bool entered = QMetaObject::invokeMethod(main_window, "enterPartMode") &&
                           main_window->property("partMode").toBool();
      QTimer::singleShot(900, &app, [&, shot, entered] {
        const bool base = part.begin_preview() && part.preview_height(16) &&
                          part.confirm();
        const double base_volume = part.volume();
        const bool top = part.add_top_sketch();
        const QString top_sketch = part.active_sketch();
        controller.set_tool("circle");
        for (const QPointF p : {controller.screen_of(0, 0),
                                controller.screen_of(3, 0)}) {
          controller.press(p.x(), p.y());
          controller.release(p.x(), p.y());
        }
        const bool entered_again =
            QMetaObject::invokeMethod(main_window, "enterPartMode") &&
            main_window->property("partMode").toBool();
        const bool preview = part.begin_cut_depth(top_sketch, 2) &&
                             part.can_confirm();
        const double depth2 = part.volume();
        const bool edited = part.preview_cut_depth(4) && part.volume() < depth2;
        QTimer::singleShot(900, &app, [&, shot, entered, base, top,
                                        entered_again, preview, edited,
                                        base_volume] {
          auto* loader = main_window->findChild<QObject*>("partPane");
          auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                              : nullptr;
          auto* view = pane ? pane->findChild<CadView*>("cadView") : nullptr;
          const bool confirmed = part.confirm() && part.volume() < base_volume;
          const auto frame = main_window->grabWindow();
          QImageWriter probe(shot, "png");
          const bool saved = !frame.isNull() && probe.write(frame);
          const bool frames = view && view->rendered_frames() >= 2 &&
                              view->error().isEmpty();
          const bool ok = entered && base && top && entered_again && preview &&
                          edited && confirmed && saved && frames;
          std::fprintf(stderr,
                       "bounded smoke: enter=%d base=%d top=%d enter2=%d "
                       "preview=%d edit=%d confirm=%d frames=%d saved=%d "
                       "frame_count=%d error=%s\n",
                       entered, base, top, entered_again, preview, edited,
                       confirmed, frames, saved,
                       view ? view->rendered_frames() : -1,
                       view ? view->error().toUtf8().constData() : "no view");
          app.exit(ok ? 0 : 8);
        });
      });
    });
  }
  // Real-GL harness for the assembly workspace (#160): two script bodies,
  // one moved through the assembly placement API, then the assembly CadView
  // must render frames. Offscreen QML tests exercise the same controls without
  // a real framebuffer.
  const int assembly_at = app.arguments().indexOf("--assembly-smoke");
  if (assembly_at >= 0 && assembly_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[assembly_at + 1];
    QTimer::singleShot(500, &app, [&, shot] {
      const bool imported = part.import_script_all(
          QStringLiteral("cube([10, 10, 10]);\n"
                         "translate([20, 0, 0]) cube([10, 10, 10]);\n"),
          2);
      const bool entered =
          imported &&
          QMetaObject::invokeMethod(main_window, "enterAssemblyMode") &&
          main_window->property("assemblyMode").toBool();
      QTimer::singleShot(1200, &app, [&, shot, imported, entered] {
        auto* loader = main_window->findChild<QObject*>("assemblyPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                            : nullptr;
        auto* view = pane
                         ? pane->findChild<CadView*>("assemblyCadView")
                         : nullptr;
        bool moved = false;
        if (entered) {
          const auto components = part.assembly_components();
          if (!components.isEmpty()) {
            const QString key =
                components.at(0).toMap().value("id").toString();
            moved = part.set_assembly_placement(key, 8, 0, 0, 0, 0, 0, true);
          }
        }
        QTimer::singleShot(900, &app,
                           [&, shot, imported, entered, moved, view] {
          const bool frames = view && view->rendered_frames() >= 2 &&
                              view->error().isEmpty();
          const auto frame = main_window->grabWindow();
          QImageWriter probe(shot, "png");
          const bool saved = !frame.isNull() && probe.write(frame);
          const bool assembly = part.assembly_mode();
          const bool ok = imported && entered && moved && frames && saved &&
                          assembly;
          std::fprintf(stderr,
                       "assembly smoke: import=%d enter=%d moved=%d frames=%d "
                       "assembly=%d saved=%d error=%s\n",
                       imported, entered, moved, frames, assembly, saved,
                       view ? view->error().toUtf8().constData() : "no view");
          app.exit(ok ? 0 : 11);
        });
      });
    });
  }

  // Real-GL harness for imported STL shells (#160): import two mesh shells,
  // hide the native body and verify that the assembly view renders the mesh
  // shapes without an error.
  const int assembly_stl_at = app.arguments().indexOf("--assembly-stl-smoke");
  if (assembly_stl_at >= 0 && assembly_stl_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[assembly_stl_at + 1];
    const QString stl_path = "/tmp/sketchcad-assembly-stl-smoke.stl";
    QTimer::singleShot(500, &app, [&, shot, stl_path] {
      ScriptController exporter;
      const bool imported = part.import_script_all(
          QStringLiteral("cube([10, 10, 10]);"), 1);
      const bool stl_ready = exporter.export_stl(
          QStringLiteral("cube([10, 10, 10]);\n"
                         "translate([30, 0, 0]) cube([10, 10, 10]);\n"),
          stl_path);
      const bool entered =
          imported &&
          QMetaObject::invokeMethod(main_window, "enterAssemblyMode") &&
          main_window->property("assemblyMode").toBool();
      QTimer::singleShot(1200, &app, [&, shot, stl_path, imported, stl_ready,
                                      entered] {
        const bool stl_imported = entered && stl_ready &&
                                  part.import_assembly_stl(stl_path);
        auto rows = part.assembly_components();
        int mesh_count = 0;
        bool all_mesh_present = true;
        for (const auto& row : rows) {
          const auto map = row.toMap();
          if (map.value("source").toString() != QStringLiteral("mesh")) continue;
          ++mesh_count;
          all_mesh_present =
              all_mesh_present && map.value("present").toBool();
        }
        bool hidden = true;
        for (const auto& row : rows) {
          const auto map = row.toMap();
          if (map.value("source").toString() != QStringLiteral("body")) continue;
          hidden = hidden && part.set_assembly_visibility(
                                 map.value("id").toString(), false);
        }
        auto* loader = main_window->findChild<QObject*>("assemblyPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                            : nullptr;
        auto* view = pane
                         ? pane->findChild<CadView*>("assemblyCadView")
                         : nullptr;
        if (view) QMetaObject::invokeMethod(view, "fit_all");
        QTimer::singleShot(1000, &app,
                           [&, shot, imported, stl_ready, entered,
                            stl_imported, mesh_count, all_mesh_present, hidden,
                            view] {
          const bool frames = view && view->rendered_frames() >= 2 &&
                              view->error().isEmpty();
          const auto frame = main_window->grabWindow();
          QImageWriter probe(shot, "png");
          const bool saved = !frame.isNull() && probe.write(frame);
          const bool ok = imported && stl_ready && entered && stl_imported &&
                          hidden && mesh_count == 2 && all_mesh_present &&
                          frames && saved;
          std::fprintf(stderr,
                       "assembly STL smoke: import=%d stl=%d enter=%d "
                       "stl_import=%d meshes=%d present=%d hidden=%d "
                       "frames=%d saved=%d error=%s\n",
                       imported, stl_ready, entered, stl_imported, mesh_count,
                       all_mesh_present, hidden, frames, saved,
                       view ? view->error().toUtf8().constData() : "no view");
          app.exit(ok ? 0 : 12);
        });
      });
    });
  }

  // Real-GL harness for frame constraints (#161): fix one body, constrain the
  // centre distance to the other, verify the solved DOF/status and screenshot.
  const int assembly_constraints_at =
      app.arguments().indexOf("--assembly-constraints-smoke");
  if (assembly_constraints_at >= 0 &&
      assembly_constraints_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[assembly_constraints_at + 1];
    QTimer::singleShot(500, &app, [&, shot] {
      const bool imported = part.import_script_all(
          QStringLiteral("cube([10, 10, 10]);\n"
                         "translate([20, 0, 0]) cube([10, 10, 10]);\n"),
          2);
      const bool entered =
          imported &&
          QMetaObject::invokeMethod(main_window, "enterAssemblyMode") &&
          main_window->property("assemblyMode").toBool();
      QTimer::singleShot(1200, &app, [&, shot, imported, entered] {
        bool fixed = false;
        bool distance = false;
        if (entered) {
          const auto components = part.assembly_components();
          if (components.size() >= 2) {
            const QString first =
                components.at(0).toMap().value("id").toString();
            const QString second =
                components.at(1).toMap().value("id").toString();
            fixed = part.add_assembly_constraint(
                QStringLiteral("fixed"), first, QString(), QStringLiteral("z"),
                QStringLiteral("z"), 0);
            distance = part.add_assembly_constraint(
                QStringLiteral("distance"), first, second, QStringLiteral("z"),
                QStringLiteral("z"), 30);
          }
        }
        QTimer::singleShot(1000, &app,
                           [&, shot, imported, entered, fixed, distance] {
          auto* loader = main_window->findChild<QObject*>("assemblyPane");
          auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                              : nullptr;
          auto* view = pane
                           ? pane->findChild<CadView*>("assemblyCadView")
                           : nullptr;
          const bool frames = view && view->rendered_frames() >= 2 &&
                              view->error().isEmpty();
          const auto frame = main_window->grabWindow();
          QImageWriter probe(shot, "png");
          const bool saved = !frame.isNull() && probe.write(frame);
          const bool diagnosis =
              part.assembly_dof() == 5 &&
              part.assembly_status().contains(QStringLiteral("DOF 5"));
          const int links = int(part.assembly_constraints().size());
          const bool links_ok = links == 2;
          const bool ok = imported && entered && fixed && distance &&
                          links_ok && diagnosis && frames && saved;
          std::fprintf(stderr,
                       "assembly constraints smoke: import=%d enter=%d fixed=%d "
                       "distance=%d links=%d links_ok=%d dof=%d status=%s "
                       "frames=%d saved=%d error=%s\n",
                       imported, entered, fixed, distance, links, links_ok,
                       part.assembly_dof(),
                       part.assembly_status().toUtf8().constData(), frames,
                       saved,
                       view ? view->error().toUtf8().constData() : "no view");
          app.exit(ok ? 0 : 13);
        });
      });
    });
  }

  // Real-GL harness for picking a planar face on a 1 mm rim (#158): a ring
  // frame 20x20x5 with an 18x18 hole; "Выбрать грань в 3D" in top view, then a tap on
  // the top rim. The tap is 0.3 mm inside the outer edge so it also covers the
  // old edge-selection-mode conflict.
  const int face_pick_at = app.arguments().indexOf("--face-pick-smoke");
  if (face_pick_at >= 0 && face_pick_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[face_pick_at + 1];
    QTimer::singleShot(500, &app, [&, shot] {
      sketchcad::Sketch ring;
      const bool built = ring.create_rectangle({-10, -10}, 20, 20) &&
                         ring.create_rectangle({-9, -9}, 18, 18);
      const sketchcad::PartDefinition ring_part{
          {{1, sketchcad::PartSketch{
                   ring, sketchcad::SketchSupport::plane(
                             sketchcad::SketchPlane::kXy)}},
           {2, sketchcad::PartExtrusion{1, 5}}}};
      const bool set = built && controller.document().set_part(ring_part, "Ring frame");
      const bool entered = set && QMetaObject::invokeMethod(main_window, "enterPartMode") &&
                           main_window->property("partMode").toBool();
      QTimer::singleShot(1000, &app, [&, shot, set, entered] {
        auto* loader = main_window->findChild<QObject*>("partPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                            : nullptr;
        auto* view = pane ? pane->findChild<CadView*>("cadView") : nullptr;
        const bool top_view = view && view->set_standard_view("top");
        QTimer::singleShot(700, &app, [&, shot, set, entered, top_view, view] {
          auto* pick_plane = main_window->findChild<QObject*>("pickAnyFace");
          const bool pick_mode = pick_plane && QMetaObject::invokeMethod(pick_plane, "clicked");
          const bool frames = view && view->rendered_frames() >= 2 &&
                              view->error().isEmpty();
          const double side = view ? qMin(view->width(), view->height()) : 0.0;
          const QPointF tap(view ? view->width() / 2 : 0,
                            view ? view->height() / 2 - 0.440909 * side : 0);
          QTimer::singleShot(300, &app,
                             [&, shot, set, entered, top_view, pick_mode, frames,
                              view, tap] {
            const bool picked = view && view->pick_face(tap.x(), tap.y());
            QTimer::singleShot(1200, &app,
                               [&, shot, set, entered, top_view, pick_mode,
                                frames, picked, tap] {
              auto* create_sketch =
                  main_window->findChild<QObject*>("createPickedPlaneSketch");
              const bool selected_without_create =
                  (controller.document().part_definition()
                       ? controller.document().part_definition()->features.size()
                       : 0) == 2;
              // Evidence for the visual selection step: the highlighted face
              // must be visible before the user confirms it.
              const QString selected_shot =
                  QFileInfo(shot).absolutePath() + "/" +
                  QFileInfo(shot).completeBaseName() + "_selected.png";
              const auto selected_frame = main_window->grabWindow();
              QImageWriter selected_probe(selected_shot, "png");
              const bool selected_saved = !selected_frame.isNull() &&
                                          selected_probe.write(selected_frame);
              const bool confirmed =
                  create_sketch &&
                  QMetaObject::invokeMethod(create_sketch, "clicked");
              QTimer::singleShot(700, &app,
                                 [&, shot, set, entered, top_view, pick_mode,
                                  frames, picked, tap,
                                  selected_without_create, selected_saved,
                                  confirmed] {
                bool top_sketch = false;
                if (const auto part_def =
                        controller.document().part_definition()) {
                  if (!part_def->features.empty()) {
                    if (const auto* sketch =
                            std::get_if<sketchcad::PartSketch>(
                                &part_def->features.back().operation)) {
                      top_sketch =
                          sketch->support.is_fixed() &&
                          std::abs(sketch->support.fixed.normal[2] - 1) < 1e-6 &&
                          std::abs(sketch->support.fixed.origin[2] - 5) < 1e-6;
                    }
                  }
                }
                const bool left_part =
                    !main_window->property("partMode").toBool();
                const auto frame = main_window->grabWindow();
                QImageWriter probe(shot, "png");
                const bool saved = !frame.isNull() && probe.write(frame);
                const bool ok =
                    set && entered && top_view && pick_mode && frames &&
                    picked && selected_without_create && selected_saved &&
                    confirmed && top_sketch && left_part && saved;
                std::fprintf(stderr,
                             "face-pick smoke: set=%d enter=%d top=%d mode=%d "
                             "frames=%d picked=%d no_auto=%d selected_saved=%d "
                             "confirm=%d top_sketch=%d left=%d saved=%d "
                             "tap=(%.1f,%.1f)\n",
                             set, entered, top_view, pick_mode, frames, picked,
                             selected_without_create, selected_saved, confirmed,
                             top_sketch, left_part, saved, tap.x(), tap.y());
                app.exit(ok ? 0 : 10);
              });
            });
          });
        });
      });
    });
  }

  // Real-GL harness for the current rounded-cube target: 30 mm cube, all-edge
  // R3 fillet, side through hole and a top engraving. The handoff sign uses two
  // separate islands, which the current single-outer-profile contract does not
  // support yet; this smoke uses one top circle and records the limitation.
  const int cube_at = app.arguments().indexOf("--cube-smoke");
  if (cube_at >= 0 && cube_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[cube_at + 1];
    QTimer::singleShot(600, &app, [&, shot] {
      controller.set_snap_enabled(false);
      controller.set_tool("rectangle");
      for (const QPointF p : {controller.screen_of(0, 0),
                              controller.screen_of(30, 30)}) {
        controller.press(p.x(), p.y());
        controller.release(p.x(), p.y());
      }
      const bool entered = QMetaObject::invokeMethod(main_window, "enterPartMode") &&
                           main_window->property("partMode").toBool();
      QTimer::singleShot(900, &app, [&, shot, entered] {
        const bool base = part.begin_preview() && part.preview_height(30) &&
                          part.confirm();
        const double base_volume = part.volume();
        const bool fillet = part.begin_fillet(3) && part.confirm();
        const bool rounded = fillet && part.volume() < base_volume;
        const bool right_sketch = part.add_body_sketch(QStringLiteral("right"));
        const QString right_id = part.active_sketch();
        controller.set_tool("circle");
        for (const QPointF p : {controller.screen_of(0, 0),
                                controller.screen_of(6, 0)}) {
          controller.press(p.x(), p.y());
          controller.release(p.x(), p.y());
        }
        QMetaObject::invokeMethod(main_window, "enterPartMode");
        const bool side_cut = part.begin_cut(right_id) && part.confirm();
        const bool top_sketch = part.add_body_sketch(QStringLiteral("top"));
        const QString top_id = part.active_sketch();
        controller.set_tool("circle");
        for (const QPointF p : {controller.screen_of(0, 0),
                                controller.screen_of(4, 0)}) {
          controller.press(p.x(), p.y());
          controller.release(p.x(), p.y());
        }
        QMetaObject::invokeMethod(main_window, "enterPartMode");
        const bool engraving = part.begin_cut_depth(top_id, 1) && part.confirm();
        const bool volume_ok = part.volume() < base_volume &&
                               part.volume() > 20000;
        QTimer::singleShot(1100, &app, [&, shot, entered, base, rounded,
                                         right_sketch, side_cut, top_sketch,
                                         engraving, volume_ok, base_volume] {
          auto* loader = main_window->findChild<QObject*>("partPane");
          auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                              : nullptr;
          auto* view = pane ? pane->findChild<CadView*>("cadView") : nullptr;
          const auto frame = main_window->grabWindow();
          QImageWriter probe(shot, "png");
          const bool saved = !frame.isNull() && probe.write(frame);
          const bool frames = view && view->rendered_frames() >= 2 &&
                              view->error().isEmpty();
          const bool ok = entered && base && rounded && right_sketch && side_cut &&
                          top_sketch && engraving && volume_ok && saved && frames;
          std::fprintf(stderr,
                       "cube smoke: enter=%d base=%d fillet=%d right=%d "
                       "side=%d top=%d engrave=%d volume=%d frames=%d saved=%d "
                       "volume_mm3=%.1f base_mm3=%.1f error=%s\n",
                       entered, base, rounded, right_sketch, side_cut,
                       top_sketch, engraving, volume_ok, frames, saved,
                       part.volume(), base_volume,
                       view ? view->error().toUtf8().constData() : "no view");
          app.exit(ok ? 0 : 9);
        });
      });
    });
  }
  // Real-GL harness for the part workflow (part-workflow.adoc): draws a
  // rectangle, previews and commits the extrusion, checks Undo/Redo and the
  // rendered camera, then exits with a status code. Offscreen checks in
  // part_workflow_qml_test do not replace this run.
  const bool side_smoke = app.arguments().contains("--side-part-smoke");
  const bool fillet_smoke = app.arguments().contains("--fillet-part-smoke");
  const int part_smoke = app.arguments().indexOf(side_smoke ? "--side-part-smoke" : fillet_smoke ? "--fillet-part-smoke" : "--part-smoke");
  if (part_smoke >= 0 && part_smoke + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[part_smoke + 1];
    QTimer::singleShot(600, &app, [&, shot] {
      controller.set_snap_enabled(false);
      controller.set_tool("rectangle");
      for (const QPointF p : {controller.screen_of(10, 10),
                              controller.screen_of(60, 30)}) {
        controller.press(p.x(), p.y());
        controller.release(p.x(), p.y());
      }
      const auto revision = controller.document().revision();
      const bool workspace = QMetaObject::invokeMethod(main_window, "enterPartMode") &&
                             main_window->property("partMode").toBool() &&
                             !part.previewing() &&
                             controller.document().revision() == revision;
      const bool begin1 = part.begin_preview();
      const bool vol10 = qAbs(part.volume() - 10000.) < 1e-4;
      part.cancel();
      const bool cancel_clean = !part.previewing() && !part.has_extrusion() &&
                                controller.document().revision() == revision;
      const bool begin2 = part.begin_preview();
      const bool height20 = part.preview_height(20);
      const bool vol20 = qAbs(part.volume() - 20000.) < 1e-4;
      const bool preview = workspace && begin1 && vol10;
      const bool previewing = begin2 && height20 && vol20;
      if (!preview || !cancel_clean || !previewing)
        qInfo().noquote() << "part smoke step1: begin1" << begin1 << "vol10"
                          << vol10 << "cancel_clean" << cancel_clean << "begin2"
                          << begin2 << "height20" << height20 << "vol20"
                          << vol20 << "error" << part.error();
      main_window->setProperty("partMode", true);
      QTimer::singleShot(1800, &app, [&, shot, preview, cancel_clean, previewing] {
        const bool base_committed = part.confirm() && part.has_extrusion() &&
                                    qAbs(part.volume() - 20000.) < 1e-4;
        bool top_added = false;
        if (side_smoke) {
          auto* selector = main_window->findChild<QObject*>("supportSelection");
          auto* create = main_window->findChild<QObject*>("createSupportSketch");
          top_added = selector && create && selector->setProperty("currentIndex", 4) &&
                      QMetaObject::invokeMethod(create, "clicked") &&
                      !main_window->property("partMode").toBool();
        } else {
          top_added = part.add_top_sketch();
        }
        const auto top_sketch = part.active_sketch();
        controller.set_tool("circle");
        for (const QPointF p : {controller.screen_of(0, 0), controller.screen_of(3, 0)}) {
          controller.press(p.x(), p.y()); controller.release(p.x(), p.y());
        }
        if (side_smoke) QMetaObject::invokeMethod(main_window, "enterPartMode");
        const bool cut = part.begin_cut(top_sketch) && part.confirm();
        const bool base_selected = part.edit_sketch("1");
        bool resized = false;
        for (const auto& [id, dimension] : controller.document().sketch().constraints()) {
          if ((dimension.kind == sketchcad::ConstraintKind::kDistance ||
               dimension.kind == sketchcad::ConstraintKind::kLength) &&
              qAbs(dimension.value - 50.) < 1e-5) {
            resized = controller.set_dimension(id, 70);
            break;
          }
        }
        const bool committed = base_committed && top_added && cut && base_selected && resized &&
            qAbs(part.volume() - (side_smoke ? 28000 - 9 * std::numbers::pi * 70
                                           : (1400 - 9 * std::numbers::pi) * 20)) < 1e-4;
        // Entering sketch mode destroys the lazy part pane and its CadView.
        auto* loader = main_window->findChild<QObject*>("partPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item")) : nullptr;
        QPointer<CadView> view = pane ? pane->findChild<CadView*>("cadView") : nullptr;
        const auto before_camera = main_window->grabWindow();
        if (view) {
          view->start_orbit(500, 350);
          view->orbit(570, 390);
          view->pan(20, 10);
          view->zoom(1.2);
        }
        QTimer::singleShot(600, &app,
                           [&, shot, preview, cancel_clean, previewing, committed,
                            before_camera, view]() mutable {
          if (!view) view = main_window->findChild<CadView*>("cadView");
          const bool camera_changed = main_window->grabWindow() != before_camera;
          const bool undo = controller.undo() && part.has_extrusion() &&
              qAbs(part.volume() - (side_smoke ? 20000 - 9 * std::numbers::pi * 50
                                              : (1000 - 9 * std::numbers::pi) * 20)) < 1e-4;
          const bool redo = controller.redo() && part.has_extrusion() &&
              qAbs(part.volume() - (side_smoke ? 28000 - 9 * std::numbers::pi * 70
                                              : (1400 - 9 * std::numbers::pi) * 20)) < 1e-4;
          if (view) view->set_standard_view("top");
          QTimer::singleShot(
              600, &app,
              [&, shot, preview, cancel_clean, previewing, committed, camera_changed,
               undo, redo, view] {
            const auto top_frame = main_window->grabWindow();
            if (view) view->set_standard_view("iso");
            QTimer::singleShot(
                600, &app,
                [&, shot, preview, cancel_clean, previewing, committed, camera_changed,
                 undo, redo, view, top_frame] {
              const bool views_changed =
                  view && main_window->grabWindow() != top_frame;
              if (view) view->fit_all();
              const bool fillet_preview = !fillet_smoke || (part.begin_fillet(1) && part.can_confirm());
              QTimer::singleShot(
                  600, &app,
                  [&, shot, preview, cancel_clean, previewing, committed, camera_changed,
                   undo, redo, view, views_changed, fillet_preview] {
                const bool frames = view && view->rendered_frames() >= 2 &&
                                    view->error().isEmpty();
                const auto final_frame = main_window->grabWindow();
                QImageWriter probe(shot, "png");
                const bool saved =
                    !final_frame.isNull() && probe.write(final_frame);
                const bool grid = view && view->grid_drawn();
                const bool ok = preview && cancel_clean && previewing && committed &&
                                camera_changed && undo && redo && frames && grid &&
                                views_changed && saved && fillet_preview;
                std::fprintf(stderr, "%s smoke: preview=%d cancel=%d height=%d commit=%d camera=%d undo=%d redo=%d frames=%d grid=%d views=%d saved=%d\n", side_smoke ? "side" : "part", preview, cancel_clean, previewing, committed, camera_changed, undo, redo, frames, grid, views_changed, saved);
                qInfo().noquote()
                    << "part smoke: preview" << preview << "cancel" << cancel_clean
                    << "height20" << previewing << "commit" << committed
                    << "camera" << camera_changed << "undo" << undo << "redo"
                    << redo << "frames"
                    << (view ? view->rendered_frames() : -1) << "grid" << grid
                    << "views" << views_changed << "saved" << saved << "error"
                    << (view ? view->error() : QStringLiteral("no view"));
                app.exit(ok ? 0 : 6);
              });
            });
          });
        });
      });
    });
  }
  // Load a saved project and capture a real-GL frame. Usage:
  // --project-smoke <project> <part|assembly> <top|front|left|right|iso> <png>
  const int project_smoke_at = app.arguments().indexOf("--project-smoke");
  if (project_smoke_at >= 0 &&
      project_smoke_at + 4 < app.arguments().size()) {
    const QString project_path = app.arguments()[project_smoke_at + 1];
    const QString smoke_mode = app.arguments()[project_smoke_at + 2];
    const QString view_name = app.arguments()[project_smoke_at + 3];
    const QString shot = app.arguments()[project_smoke_at + 4];
    const int hide_at = app.arguments().indexOf("--smoke-hide");
    const QStringList hidden =
        hide_at >= 0 && hide_at + 1 < app.arguments().size()
            ? app.arguments()[hide_at + 1].split(QLatin1Char(','),
                                                 Qt::SkipEmptyParts)
            : QStringList{};
    QTimer::singleShot(500, &app,
                       [&, project_path, smoke_mode, view_name, shot, hidden] {
      project.request_open();
      project.accept_file(QUrl::fromLocalFile(project_path));
      const bool loaded =
          project.file_url().toLocalFile() == project_path;
      QTimer::singleShot(400, &app,
                         [&, smoke_mode, view_name, shot, loaded, hidden] {
        bool entered = false;
        if (smoke_mode == QStringLiteral("part")) {
          entered = QMetaObject::invokeMethod(main_window, "enterPartMode") &&
                    main_window->property("partMode").toBool();
        } else if (smoke_mode == QStringLiteral("assembly")) {
          entered = QMetaObject::invokeMethod(main_window, "enterAssemblyMode") &&
                    main_window->property("assemblyMode").toBool();
        }
        QTimer::singleShot(1500, &app,
                           [&, smoke_mode, view_name, shot, loaded, entered,
                            hidden] {
          if (smoke_mode == QStringLiteral("assembly")) {
            QElapsedTimer waited;
            waited.start();
            while (part.assembly_loading() && waited.elapsed() < 30 * 60 * 1000)
              QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
          }
          bool hidden_ok = true;
          if (smoke_mode == QStringLiteral("assembly"))
            for (const QString& id : hidden)
              hidden_ok = part.set_assembly_visibility(
                              QStringLiteral("body:") + id, false) &&
                          hidden_ok;
          CadView* view = nullptr;
          if (smoke_mode == QStringLiteral("part")) {
            view = main_window->findChild<CadView*>("cadView");
          } else {
            auto* loader = main_window->findChild<QObject*>("assemblyPane");
            auto* pane = loader
                             ? qvariant_cast<QObject*>(loader->property("item"))
                             : nullptr;
            view = pane ? pane->findChild<CadView*>("assemblyCadView") : nullptr;
          }
          bool set_view = false;
          if (view) {
            set_view = QMetaObject::invokeMethod(
                view, "set_standard_view", Q_ARG(QString, view_name));
            view->fit_all();
          }
          QTimer::singleShot(1500, &app,
                             [&, smoke_mode, shot, loaded, entered, set_view,
                              view, hidden_ok] {
            const bool frames = view && view->rendered_frames() >= 2 &&
                                view->error().isEmpty();
            const auto frame = main_window->grabWindow();
            QImageWriter probe(shot, "png");
            const bool saved = !frame.isNull() && probe.write(frame);
            const bool ok = loaded && entered && set_view && frames && saved &&
                            hidden_ok;
            std::fprintf(stderr,
                         "project smoke: mode=%s loaded=%d entered=%d view=%d "
                         "frames=%d saved=%d hidden=%d error=%s\n",
                         smoke_mode.toUtf8().constData(), loaded, entered,
                         set_view, frames, saved, hidden_ok,
                         view ? view->error().toUtf8().constData() : "no view");
            app.exit(ok ? 0 : 12);
          });
        });
      });
    });
  }
  // Render an STL mockup as a single assembly mesh. Usage:
  // --stl-mockup <stl> <top|front|left|right|iso|frontz|lefty|righty|isoy> <png>
  const int stl_mockup_at = app.arguments().indexOf("--stl-mockup");
  if (stl_mockup_at >= 0 && stl_mockup_at + 3 < app.arguments().size()) {
    const QString stl_path = app.arguments()[stl_mockup_at + 1];
    const QString view_name = app.arguments()[stl_mockup_at + 2];
    const QString shot = app.arguments()[stl_mockup_at + 3];
    QTimer::singleShot(500, &app, [&, stl_path, view_name, shot] {
      const bool imported =
          part.import_script_all(QStringLiteral("cube([10, 10, 10]);"), 1);
      const bool entered =
          imported && QMetaObject::invokeMethod(main_window, "enterAssemblyMode") &&
          main_window->property("assemblyMode").toBool();
      QTimer::singleShot(1200, &app, [&, stl_path, view_name, shot, imported,
                                      entered] {
        const bool mesh_imported =
            entered && part.import_assembly_stl(stl_path);
        bool hidden = true;
        int meshes = 0;
        for (const auto& row : part.assembly_components()) {
          const auto map = row.toMap();
          if (map.value("source").toString() == QStringLiteral("body"))
            hidden = hidden && part.set_assembly_visibility(
                                   map.value("id").toString(), false);
          if (map.value("source").toString() == QStringLiteral("mesh"))
            ++meshes;
        }
        auto* loader = main_window->findChild<QObject*>("assemblyPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                            : nullptr;
        auto* view = pane ? pane->findChild<CadView*>("assemblyCadView")
                          : nullptr;
        bool set_view = false;
        if (view) {
          set_view = QMetaObject::invokeMethod(
              view, "set_standard_view", Q_ARG(QString, view_name));
          view->fit_all();
        }
        QTimer::singleShot(1200, &app,
                           [&, shot, view_name, imported, entered, mesh_imported,
                            hidden, meshes, set_view, view] {
          const bool frames = view && view->rendered_frames() >= 2 &&
                              view->error().isEmpty();
          const auto frame = main_window->grabWindow();
          QImageWriter probe(shot, "png");
          const bool saved = !frame.isNull() && probe.write(frame);
          const bool ok = imported && entered && mesh_imported && hidden &&
                          meshes > 0 && set_view && frames && saved;
          std::fprintf(stderr,
                       "stl mockup: imported=%d entered=%d mesh=%d meshes=%d "
                       "hidden=%d view=%d frames=%d saved=%d error=%s\n",
                       imported, entered, mesh_imported, meshes, hidden,
                       set_view, frames, saved,
                       view ? view->error().toUtf8().constData() : "no view");
          app.exit(ok ? 0 : 13);
        });
      });
    });
  }
#ifdef SKETCHCAD_WITH_FILAMENT
  // Real-GL Render-workspace harness: orbit in House, then verify that the
  // Render tab owns the camera viewport and render settings.
  const int render_smoke_at = app.arguments().indexOf("--render-smoke");
  if (render_smoke_at >= 0 && render_smoke_at + 1 < app.arguments().size()) {
    const QString shot = app.arguments()[render_smoke_at + 1];
    QTimer::singleShot(700, &app, [&, shot] {
      const bool entered = QMetaObject::invokeMethod(main_window, "enterHouseMode");
      QTimer::singleShot(3200, &app, [&, shot, entered] {
        auto* loader = main_window->findChild<QObject*>("pluginPane");
        auto* pane = loader ? qvariant_cast<QObject*>(loader->property("item"))
                            : nullptr;
        auto* view = pane ? pane->findChild<CadView*>("houseView") : nullptr;
        const bool camera = view && view->camera_state().valid;
        const bool perspective = view && !view->camera_state().orthographic;
        const bool frames = view && view->rendered_frames() >= 1;
        const bool ready = house.render_camera_ready();
        const double eye_x = view ? view->camera_state().eye[0] : 0.0;
        const double eye_y = view ? view->camera_state().eye[1] : 0.0;
        const double eye_z = view ? view->camera_state().eye[2] : 0.0;
        if (view) {
          view->start_orbit(260, 200);
          view->orbit(330, 240);
        }
        const bool switched = QMetaObject::invokeMethod(main_window, "enterRenderMode");
        QTimer::singleShot(1200, &app, [&, shot, entered, camera, perspective,
                                        frames, ready, eye_x, eye_y, eye_z,
                                        switched] {
          auto* loader2 = main_window->findChild<QObject*>("pluginPane");
          auto* pane2 = loader2
                            ? qvariant_cast<QObject*>(loader2->property("item"))
                            : nullptr;
          auto* cad = pane2 ? pane2->findChild<CadView*>("renderCadView") : nullptr;
          auto* mode = pane2 ? pane2->findChild<QQuickItem*>("renderMode") : nullptr;
          auto* quality = pane2 ? pane2->findChild<QQuickItem*>("renderQuality") : nullptr;
          auto* resolution = pane2 ? pane2->findChild<QQuickItem*>("renderResolution") : nullptr;
          auto* samples = pane2 ? pane2->findChild<QQuickItem*>("renderSamples") : nullptr;
          auto* refresh = pane2 ? pane2->findChild<QQuickItem*>("renderRefresh") : nullptr;
          auto* image = pane2 ? pane2->findChild<QQuickItem*>("renderImage") : nullptr;
          const bool controls = cad && mode && quality && resolution && samples &&
                                refresh && image;
          bool moved = false;
          if (cad && cad->camera_state().valid) {
            const auto& eye = cad->camera_state().eye;
            moved = std::abs(eye[0] - eye_x) > 1e-6 ||
                    std::abs(eye[1] - eye_y) > 1e-6 ||
                    std::abs(eye[2] - eye_z) > 1e-6;
          }
          const bool clicked =
              refresh && QMetaObject::invokeMethod(refresh, "clicked");
          QTimer::singleShot(3000, &app, [&, shot, entered, camera, perspective,
                                          frames, ready, moved, switched, controls,
                                          clicked] {
            auto* loader3 = main_window->findChild<QObject*>("pluginPane");
            auto* pane3 = loader3
                              ? qvariant_cast<QObject*>(loader3->property("item"))
                              : nullptr;
            auto* image3 = pane3 ? pane3->findChild<QQuickItem*>("renderImage") : nullptr;
            const bool preview =
                house.filament_available() && !house.preview_url().isEmpty();
            const QImage preview_image(QUrl(house.preview_url()).toLocalFile());
            const bool hd = preview_image.size() == QSize(1920, 1080);
            const bool saved =
                preview && house.save_preview(shot + QStringLiteral(".render.png")) &&
                QFileInfo(shot + QStringLiteral(".render.png")).exists();
            const bool viewer = pane3 && image3 && image3->isVisible() &&
                                house.render_camera_ready();
            const bool ok = entered && camera && perspective && frames && ready &&
                            moved && switched && controls && clicked && viewer &&
                            preview && hd && saved;
            std::fprintf(stderr,
                         "render smoke: enter=%d camera=%d perspective=%d frames=%d "
                         "ready=%d moved=%d switched=%d controls=%d clicked=%d "
                         "viewer=%d preview=%d hd=%d saved=%d\n",
                         entered, camera, perspective, frames, ready, moved,
                         switched, controls, clicked, viewer, preview, hd, saved);
            app.exit(ok ? 0 : 16);
          });
        });
      });
    });
  }
#endif
#endif
  if (app.arguments().contains("--smoke"))
    QTimer::singleShot(500, &app, [&] {
      controller.set_snap_enabled(false);
      controller.set_tool("line");
      const QPointF a = controller.screen_of(10, 10);
      const QPointF b = controller.screen_of(40, 20);
      controller.press(a.x(), a.y());
      controller.release(a.x(), a.y());
      controller.press(b.x(), b.y());
      controller.release(b.x(), b.y());
      const bool ok = controller.entity_count() == 3 && controller.undo() &&
                      controller.entity_count() == 0 && controller.redo() &&
                      controller.entity_count() == 3;
      app.exit(ok ? 0 : 3);
    });
  const int index = app.arguments().indexOf("--screenshot");
  if (index >= 0 && index + 1 < app.arguments().size())
    QTimer::singleShot(300, &app, [&] {
      auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().first());
      const bool ok =
          window && window->grabWindow().save(app.arguments()[index + 1]);
      if (!ok) app.exit(4);
    });
  return app.exec();
}
