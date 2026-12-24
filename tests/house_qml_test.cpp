#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <memory>

#include "ai_controller.h"
#include "cad_view.h"
#include "house/house_controller.h"
#include "house/house_plugin.h"
#include "part_controller.h"
#include "plugins/plugin_registry.h"
#include "project_session.h"
#include "recovery_coordinator.h"
#include "sketch_controller.h"
#include "sketchcad/house_declarative.h"

class HouseQmlTest : public QObject {
  Q_OBJECT
 private slots:
  void house_mode_opens_page_and_edits_parameters() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    HouseController house;
    house.set_plan_provider([&sketch] { return sketch.document().sketch(); });
    house.set_plan_loader([&sketch](const sketchcad::Sketch& plan) {
      return sketch.load_plan_sketch(plan);
    });
    ProjectSession project(sketch);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    register_house_plugin(*PluginRegistry::instance());

    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("house", &house);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);

    auto item = [&](const char* name) -> QQuickItem* {
      if (auto* found = window->findChild<QQuickItem*>(name)) return found;
      std::function<QQuickItem*(QQuickItem*)> find =
          [&](QQuickItem* parent) -> QQuickItem* {
        if (parent->objectName() == name) return parent;
        for (auto* child : parent->childItems())
          if (auto* found = find(child)) return found;
        return nullptr;
      };
      return find(window->contentItem());
    };
    auto click = [&](const char* name) {
      auto* target = item(name);
      QVERIFY2(target, name);
      // The form is scrollable; bring a deep control into view first.
      if (auto* scroll = item("houseScroll")) {
        auto* content = scroll->property("contentItem").value<QQuickItem*>();
        bool inside = false;
        for (auto* parent = target->parentItem(); parent;
             parent = parent->parentItem())
          if (parent == content || parent == scroll) {
            inside = true;
            break;
          }
        if (inside && content) {
          const QPointF local = target->mapToItem(content, QPointF(0, 0));
          double offset = scroll->property("contentY").toDouble();
          if (local.y() < offset)
            offset = local.y();
          else if (local.y() + target->height() > offset + scroll->height())
            offset = local.y() + target->height() - scroll->height();
          scroll->setProperty("contentY", offset);
          QTest::qWait(80);
        }
      }
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                        target->mapToScene(QPointF(target->width() / 2,
                                                  target->height() / 2))
                            .toPoint());
      QTest::qWait(80);
    };

    auto* mode = item("mode_house");
    QVERIFY2(mode, "plugin workspace button must be built from the registry");
    QVERIFY2(mode->isEnabled(), "house is available in a modeling build");
    click("mode_house");
    QTRY_VERIFY(window->property("houseMode").toBool());
    QTRY_VERIFY(item("housePane"));
    QTRY_VERIFY(item("houseView"));
    // Facade geometry is Y-up; the viewer must not default to its Z-up view.
    QTRY_COMPARE(item("houseView")->property("standardView").toString(),
                 QStringLiteral("iso"));
    QTRY_VERIFY(item("houseView")->property("perspective").toBool());
    QVERIFY(item("houseViewCube"));
    QTRY_VERIFY(item("houseViewCube")->property("faces").toList().size() == 6);
    QVERIFY(item("houseProjection"));
    QVERIFY(item("houseFitView"));
    QVERIFY(item("houseIsoView"));
    click("houseProjection");
    QTRY_VERIFY(!item("houseView")->property("perspective").toBool());
    click("houseProjection");
    QTRY_VERIFY(item("houseView")->property("perspective").toBool());
    auto cubeSignature = [&]() {
      QString signature;
      for (const QVariant& face : item("houseViewCube")->property("faces").toList()) {
        const QVariantMap map = face.toMap();
        if (map.value("visible").toBool())
          signature += map.value("view").toString() + ":" +
                       map.value("path").toString() + ";";
      }
      return signature;
    };
    const QString beforeCamera = cubeSignature();
    auto* houseView = qobject_cast<CadView*>(item("houseView"));
    QVERIFY(houseView);
    CadCameraState moved;
    moved.valid = true;
    moved.eye = {4200.0, -3000.0, 2600.0};
    moved.center = {3000.0, 0.0, 1500.0};
    moved.up = {0.0, 0.0, 1.0};
    moved.orthographic = false;
    // The offscreen Qt Quick tests do not render the FBO, so feed the same
    // camera report the renderer sends after a real orbit. The X11 smoke
    // covers the real gesture path.
    houseView->report_camera_state(moved);
    QTRY_VERIFY(cubeSignature() != beforeCamera);
    const QVariantList faces = item("houseViewCube")->property("faces").toList();
    QVERIFY(!faces.isEmpty());
    QVariantMap topFace;
    for (const QVariant& face : faces) {
      const QVariantMap value = face.toMap();
      if (value.value("visible").toBool() &&
          value.value("view").toString() == QStringLiteral("top")) {
        topFace = value;
        break;
      }
    }
    QVERIFY(!topFace.isEmpty());
    const QVariantList center = topFace.value("center").toList();
    QCOMPARE(center.size(), 2);
    auto* cubeCanvas = item("houseViewCubeCanvas");
    QVERIFY(cubeCanvas);
    QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                      cubeCanvas
                          ->mapToScene(QPointF(center[0].toDouble(),
                                               center[1].toDouble()))
                          .toPoint());
    QTRY_COMPARE(item("houseView")->property("standardView").toString(),
                 QStringLiteral("top"));
    click("houseIsoView");
    QTRY_COMPARE(item("houseView")->property("standardView").toString(),
                 QStringLiteral("iso"));
    QVERIFY(item("houseWallWidth"));
    QVERIFY(item("houseApply"));
    QVERIFY(!item("houseFilamentRender"));
    QVERIFY(!item("houseRenderQuality"));
    QVERIFY(!item("houseRenderResolution"));
    QVERIFY(item("houseRender"));
    QVERIFY(item("houseRender3D"));
    QVERIFY(house.geometry_ready());
    QVERIFY(item("houseBattenType"));
    QVERIFY(item("houseUseSketchPlan"));
    click("houseUseSketchPlan");
    QTRY_VERIFY(house.plan_mode());
    QTRY_COMPARE(house.plan_level_count(), 1);
    QVERIFY(item("housePlanStatus"));
    QVERIFY(!item("houseRender")->isEnabled());
    QVERIFY(item("housePlanRoof"));
    QVERIFY(item("houseObjectParameters"));
    QVERIFY(item("houseComponentLibrary"));
    QVERIFY(item("houseComponentInstances"));
    QVERIFY(item("houseComponentAdd_roof.gable_y"));
    click("houseComponentAdd_roof.gable_y");
    QTRY_VERIFY(!house.component_instances().isEmpty());
    QVERIFY(item("houseComponentInspector"));
    QVERIFY(item("houseComponentParam_width"));
    QVERIFY(item("houseComponentMaterial_roof"));
    QVERIFY(item("houseComponentAtX"));
    QVERIFY(item("houseComponentAtY"));
    QVERIFY(item("houseComponentAtZ"));
    QVERIFY(item("houseComponentRotX"));
    QVERIFY(item("houseComponentRotY"));
    QVERIFY(item("houseComponentRotZ"));
    QVERIFY(item("houseComponentAnchor"));
    item("houseComponentAtX")->setProperty("text", QStringLiteral("100"));
    item("houseComponentAtY")->setProperty("text", QStringLiteral("200"));
    item("houseComponentAtZ")->setProperty("text", QStringLiteral("300"));
    item("houseComponentRotX")->setProperty("text", QStringLiteral("10"));
    item("houseComponentRotY")->setProperty("text", QStringLiteral("20"));
    item("houseComponentRotZ")->setProperty("text", QStringLiteral("30"));
    click("houseComponentApplyPlacement");
    QTRY_VERIFY(!house.component_instances().isEmpty());
    {
      const QVariantMap instance = house.component_instances().front().toMap();
      QCOMPARE(instance.value(QStringLiteral("translation")).toList(),
               (QVariantList{100.0, 200.0, 300.0}));
      QCOMPARE(instance.value(QStringLiteral("rotation")).toList(),
               (QVariantList{10.0, 20.0, 30.0}));
    }
    QVERIFY(item("houseComponentRemove_0"));
    click("houseComponentRemove_0");
    QTRY_VERIFY(house.component_instances().isEmpty());
    QVERIFY(!house.plan_roof_enabled());
    click("housePlanRoof");
    QTRY_VERIFY(house.plan_roof_enabled());
    click("housePlanRoof");
    QTRY_VERIFY(!house.plan_roof_enabled());
    QVERIFY(item("houseWall0"));
    QVERIFY(item("houseAddOpening"));
    QVERIFY(item("housePlanSlab"));
    QVERIFY(!house.plan_slab_enabled());
    click("housePlanSlab");
    QTRY_VERIFY(house.plan_slab_enabled());
    click("housePlanSlab");
    QTRY_VERIFY(!house.plan_slab_enabled());
    QVERIFY(item("housePlanRoofHeight"));
    QVERIFY(item("housePlanRoofOverhang"));
    QVERIFY(item("housePlanSlabThickness"));
    item("housePlanRoofHeight")->setProperty("text", QStringLiteral("2200"));
    item("housePlanRoofOverhang")->setProperty("text", QStringLiteral("400"));
    item("housePlanSlabThickness")->setProperty("text", QStringLiteral("250"));
    click("housePlanApply");
    QTRY_COMPARE(house.plan_roof_height(), 2200.0);
    QTRY_COMPARE(house.plan_roof_overhang(), 400.0);
    QTRY_COMPARE(house.plan_slab_thickness(), 250.0);
    QVERIFY(item("housePlanChimney"));
    QVERIFY(item("housePlanChimneyX"));
    QVERIFY(item("housePlanChimneyY"));
    QVERIFY(item("housePlanChimneyWidth"));
    QVERIFY(item("housePlanChimneyDepth"));
    QVERIFY(item("housePlanChimneyHeight"));
    item("housePlanChimneyX")->setProperty("text", QStringLiteral("7500"));
    item("housePlanChimneyY")->setProperty("text", QStringLiteral("4600"));
    item("housePlanChimneyWidth")->setProperty("text", QStringLiteral("600"));
    item("housePlanChimneyDepth")->setProperty("text", QStringLiteral("600"));
    item("housePlanChimneyHeight")->setProperty("text", QStringLiteral("500"));
    click("housePlanChimney");
    QTRY_VERIFY(house.plan_chimney_enabled());
    QTRY_COMPARE(house.plan_chimney_x(), 7500.0);
    QTRY_COMPARE(house.plan_chimney_height(), 500.0);
    QVERIFY(item("housePlanTerrace"));
    QVERIFY(item("housePlanTerraceSide"));
    QVERIFY(item("housePlanTerraceOffset"));
    QVERIFY(item("housePlanTerraceWidth"));
    QVERIFY(item("housePlanTerraceDepth"));
    QVERIFY(item("housePlanTerraceHeight"));
    QVERIFY(item("housePlanTerraceColumns"));
    item("housePlanTerraceOffset")->setProperty("text", QStringLiteral("1000"));
    item("housePlanTerraceWidth")->setProperty("text", QStringLiteral("5000"));
    item("housePlanTerraceDepth")->setProperty("text", QStringLiteral("3000"));
    item("housePlanTerraceHeight")->setProperty("text", QStringLiteral("2800"));
    item("housePlanTerraceColumns")->setProperty("text", QStringLiteral("4"));
    click("housePlanTerrace");
    QTRY_VERIFY(house.plan_terrace_enabled());
    QTRY_COMPARE(house.plan_terrace_width(), 5000.0);
    QTRY_COMPARE(house.plan_terrace_depth(), 3000.0);
    QTRY_COMPARE(house.plan_terrace_columns(), 4);
    QVERIFY(item("housePlanTerraceRailing"));
    QVERIFY(item("housePlanTerraceSteps"));
    QVERIFY(item("housePlanTerraceUnderRoof"));
    click("housePlanTerraceUnderRoof");
    QTRY_VERIFY(house.plan_terrace_under_roof());
    item("housePlanTerraceSteps")->setProperty("text", QStringLiteral("2"));
    click("housePlanTerraceRailing");
    QTRY_VERIFY(house.plan_terrace_railing());
    QTRY_COMPARE(house.plan_terrace_steps(), 2);
    QVERIFY(item("housePlanWallColor"));
    QVERIFY(item("housePlanRoofColor"));
    QVERIFY(item("housePlanPanelColor"));
    item("housePlanWallColor")->setProperty("text", QStringLiteral("#c8b89a"));
    item("housePlanRoofColor")->setProperty("text", QStringLiteral("#4a3b33"));
    item("housePlanPanelColor")->setProperty("text", QStringLiteral("#e1d2b5"));
    click("housePlanColorsApply");
    QTRY_COMPARE(house.plan_wall_color(), QStringLiteral("#c8b89a"));
    QTRY_COMPARE(house.plan_roof_color(), QStringLiteral("#4a3b33"));
    QTRY_COMPARE(house.plan_panel_color(), QStringLiteral("#e1d2b5"));
    QVERIFY(item("housePlanTrimColor"));
    item("housePlanTrimColor")->setProperty("text", QStringLiteral("#f0ede6"));
    click("housePlanColorsApply");
    QTRY_COMPARE(house.plan_trim_color(), QStringLiteral("#f0ede6"));
    QVERIFY(item("housePlanRoofType"));
    QMetaObject::invokeMethod(item("housePlanRoofType"), "activated",
                              Q_ARG(int, 1));
    QTRY_COMPARE(house.plan_roof_type(), QStringLiteral("gable"));
    QMetaObject::invokeMethod(item("housePlanRoofType"), "activated",
                              Q_ARG(int, 0));
    QTRY_COMPARE(house.plan_roof_type(), QStringLiteral("hip"));
    QVERIFY(item("housePlanGutter"));
    click("housePlanRoof");
    QTRY_VERIFY(house.plan_roof_enabled());
    click("housePlanGutter");
    QTRY_VERIFY(house.plan_gutter_enabled());
    click("housePlanGutter");
    QTRY_VERIFY(!house.plan_gutter_enabled());
    click("housePlanRoof");
    QTRY_VERIFY(!house.plan_roof_enabled());
    QVERIFY(item("housePlanPlinth"));
    QVERIFY(item("housePlanPlinthHeight"));
    QVERIFY(item("housePlanPlinthThickness"));
    QVERIFY(item("housePlanPlinthColor"));
    item("housePlanPlinthHeight")->setProperty("text", QStringLiteral("600"));
    item("housePlanPlinthThickness")->setProperty("text", QStringLiteral("100"));
    item("housePlanPlinthColor")->setProperty("text", QStringLiteral("#5d564c"));
    click("housePlanPlinth");
    QTRY_VERIFY(house.plan_plinth_enabled());
    QTRY_COMPARE(house.plan_plinth_height(), 600.0);
    QTRY_COMPARE(house.plan_plinth_color(), QStringLiteral("#5d564c"));
    QVERIFY(item("housePlanAccentSide"));
    QVERIFY(item("housePlanAccentFinish"));
    QVERIFY(item("housePlanAccentColor"));
    item("housePlanAccentSide")->setProperty("currentIndex", 1);
    item("housePlanAccentFinish")->setProperty("currentIndex", 3);
    item("housePlanAccentColor")->setProperty("text", QStringLiteral("#7a6b5a"));
    click("housePlanAccentApply");
    QTRY_COMPARE(house.plan_accent_side(), QStringLiteral("front"));
    QTRY_COMPARE(house.plan_accent_finish(), QStringLiteral("stone"));
    QTRY_COMPARE(house.plan_accent_color(), QStringLiteral("#7a6b5a"));
    QVERIFY(item("housePlanFinish"));
    QMetaObject::invokeMethod(item("housePlanFinish"), "activated",
                              Q_ARG(int, 1));
    QTRY_COMPARE(house.plan_wall_finish(), QStringLiteral("plaster"));
    QTRY_VERIFY(!house.plan_facade_enabled());
    QMetaObject::invokeMethod(item("housePlanFinish"), "activated",
                              Q_ARG(int, 0));
    QTRY_COMPARE(house.plan_wall_finish(), QStringLiteral("panels"));
    QTRY_VERIFY(house.plan_facade_enabled());
    QMetaObject::invokeMethod(item("housePlanFinish"), "activated",
                              Q_ARG(int, 5));
    QTRY_COMPARE(house.plan_wall_finish(), QStringLiteral("siding"));
    QTRY_VERIFY(!house.plan_facade_enabled());
    QMetaObject::invokeMethod(item("housePlanFinish"), "activated",
                              Q_ARG(int, 0));
    QTRY_COMPARE(house.plan_wall_finish(), QStringLiteral("panels"));
    QTRY_VERIFY(house.plan_facade_enabled());
    house.set_plan_facade_enabled(false);
    QVERIFY(item("housePlanAssumptions"));
    item("housePlanAssumptions")->setProperty(
        "text", QStringLiteral("Скрытые стороны приняты по видимой части.\nГлубина 9,2 м условна."));
    click("housePlanAssumptionsApply");
    QTRY_COMPARE(house.plan_assumptions(),
                 QStringLiteral("Скрытые стороны приняты по видимой части.\nГлубина 9,2 м условна."));
    QVERIFY(item("housePlanFacade"));
    click("housePlanFacade");
    QTRY_VERIFY(house.plan_facade_enabled());
    click("housePlanFacade");
    QTRY_VERIFY(!house.plan_facade_enabled());
    click("houseAddPlanLevel");
    QTRY_COMPARE(house.plan_level_count(), 2);
    QTRY_COMPARE(house.active_plan_level(), 1);
    click("housePlanLevel_0");
    QTRY_COMPARE(house.active_plan_level(), 0);
    item("housePlanName")->setProperty("text", QStringLiteral("Первый"));
    click("houseRenamePlanLevel");
    QTRY_COMPARE(house.plan_level_names().at(0).toString(),
                 QStringLiteral("Первый"));
    click("houseRemovePlanLevel");
    QTRY_COMPARE(house.plan_level_count(), 1);
    click("mode_sketch");
    QTRY_VERIFY(window->property("sketchMode").toBool());
    QVERIFY(item("sketchPlanBadge"));
    QVERIFY(item("sketchPlanBadge")->isVisible());
    click("mode_house");
    QTRY_VERIFY(window->property("houseMode").toBool());
    QTRY_VERIFY(house.plan_mode());
    click("houseClearPlan");
    QTRY_VERIFY(!house.plan_mode());
    QVERIFY(item("houseRender")->isEnabled());
    QVERIFY(item("houseLayerPanel"));
    QVERIFY(item("houseToggleFacade"));

    // The form must not overflow its pane horizontally at the default width.
    auto fits = [&](const char* name) {
      auto* scroll = item("houseScroll");
      QVERIFY2(scroll, "house form scroller");
      auto* target = item(name);
      QVERIFY2(target, name);
      const QPointF right =
          target->mapToItem(scroll, QPointF(target->width(), 0));
      QVERIFY2(right.x() <= scroll->width() + 1.0, name);
    };
    for (const char* name : {"houseSummary", "houseApply", "houseRender",
                             "houseRender3D",
                             "houseShapeWall",
                             "houseShapeHouse", "houseWallWidth",
                             "houseBattenType", "houseBattenWidth",
                             "houseOpenX", "houseOpenW"})
      fits(name);

    // Render is preview-first: the click renders the image and shows it with
    // a separate Save button; closing clears the temporary preview.
    click("houseRender");
    QTRY_VERIFY(!house.preview_url().isEmpty());
    QTRY_VERIFY(item("houseRenderPreview") &&
                item("houseRenderPreview")->isVisible());
    QVERIFY(item("houseRenderPreviewSave"));
    click("houseRenderPreviewClose");
    QTRY_VERIFY(house.preview_url().isEmpty());

    auto panel_visible = [&] {
      for (const QVariant& entry : house.facade_layers()) {
        const QVariantMap layer = entry.toMap();
        if (layer.value(QStringLiteral("id")).toString() ==
            QStringLiteral("panel"))
          return layer.value(QStringLiteral("visible")).toBool();
      }
      return false;
    };
    QVERIFY(panel_visible());
    QVERIFY(item("houseLayer_panel"));
    click("houseLayer_panel");
    QTRY_VERIFY(!panel_visible());
    click("houseLayer_panel");
    QTRY_VERIFY(panel_visible());

    // A plain wall: 19 battens, 10 rows, 40 panels.
    QCOMPARE(house.batten_count(), 19);
    QCOMPARE(house.panel_count(), 40);

    auto* width = item("houseWallWidth");
    QVERIFY(width);
    width->setProperty("text", QStringLiteral("4000"));
    click("houseApply");
    QTRY_COMPARE(house.batten_count(), 13);
    QTRY_COMPARE(house.panel_count(), 30);
    QTRY_VERIFY(item("houseSummary")->property("text").toString().contains("13"));
    QTRY_VERIFY(qAbs(house.step() - 330.0) < 1e-9);

    // Invalid input shows the error but keeps the last valid model.
    width->setProperty("text", QStringLiteral("0"));
    click("houseApply");
    QTRY_VERIFY(!house.valid());
    QTRY_VERIFY(item("houseError")->property("text")
                    .toString().contains(QStringLiteral("wall_invalid")));
    QCOMPARE(house.batten_count(), 13);
    width->setProperty("text", QStringLiteral("4000"));
    click("houseApply");
    QTRY_VERIFY(house.valid());

    // One app-level chat: in House it routes to the house backend. Without
    // AI settings the send reports the missing key and keeps the facade.
    QVERIFY(item("openAi"));
    QCOMPARE(item("openAi")->property("iconName").toString(),
             QStringLiteral("chat"));
    click("openAi");
    QTRY_VERIFY(item("aiPanel") && item("aiPanel")->isVisible());
    QVERIFY(item("aiContext"));
    QTRY_VERIFY(item("aiContext")->property("text").toString()
                    .contains(QStringLiteral("Дом")));
    QVERIFY(!item("houseAiGoal"));
    QVERIFY(!item("houseAiPlan"));
    item("aiGoal")->setProperty("text", QStringLiteral("Проанализируй фасад"));
    click("aiRun");
    QTRY_VERIFY(house.ai_error().contains(QStringLiteral("AI key is not configured")));
    QTRY_VERIFY(item("aiError")->property("text").toString()
                    .contains(QStringLiteral("AI key is not configured")));
    QTRY_COMPARE(item("aiConversation")->property("count").toInt(), 2);
    QCOMPARE(house.batten_count(), 13);
    click("openAi");
    QTRY_VERIFY(!item("aiPanel")->isVisible());

    // Rectangular house: four walls, per-wall openings and plan dimensions.
    click("houseShapeHouse");
    QTRY_COMPARE(house.shape(), QStringLiteral("house"));
    QTRY_COMPARE(house.batten_count(), 86);
    QTRY_COMPARE(house.panel_count(), 200);
    QVERIFY(item("houseFootprintWidth"));
    QVERIFY(item("houseFootprintDepth"));
    QVERIFY(item("houseWall0"));
    QVERIFY(item("houseWall1"));
    QVERIFY(item("houseWall2"));
    QVERIFY(item("houseWall3"));
    for (const char* name : {"houseFootprintWidth", "houseFootprintDepth",
                             "houseWall0", "houseWall1", "houseWall2",
                             "houseWall3", "houseAddOpening",
                             "houseClearOpenings", "houseOpenings"})
      fits(name);
    click("houseWall2");
    QTRY_COMPARE(house.active_wall(), 2);
    QCOMPARE(house.openings().size(), 0);
    click("houseAddOpening");
    QTRY_COMPARE(house.framing_count(), 4);
    QTRY_COMPARE(house.batten_count(), 81);
    QTRY_VERIFY(item("houseOpenings")->property("text").toString().contains("1"));

    auto* depth = item("houseFootprintDepth");
    QVERIFY(depth);
    depth->setProperty("text", QStringLiteral("6000"));
    click("houseApply");
    QTRY_COMPARE(house.batten_count(), 71);
    QTRY_VERIFY(house.panel_count() > 160);
    QTRY_VERIFY(item("houseSummary")->property("text").toString().contains(QStringLiteral("Дом")));

    click("houseWall1");
    QTRY_COMPARE(house.active_wall(), 1);
    QCOMPARE(house.openings().size(), 0);

    // The brand-new workspace must still fit at the minimum tablet width.
    window->setWidth(720);
    window->setHeight(480);
    QTest::qWait(300);
    for (const char* name : {"houseSummary", "houseApply", "houseRender3D",
                             "houseShapeWall",
                             "houseShapeHouse",
                             "houseFootprintWidth", "houseFootprintDepth",
                             "houseWall0", "houseWall3", "houseOpenX",
                             "houseOpenW", "houseBattenWidth"})
      fits(name);
    window->setWidth(1280);
    window->setHeight(800);
    QTest::qWait(300);

    // M5l: component-only mode keeps the component browser and inspector usable.
    const auto componentOnly = sketchcad::compile_house_declaration(R"(
house "component-only-qml"
units mm
component house.shell 1.0.0 as shell set width 6000 set depth 8000 set height 3000 set wall_thickness 250
component roof.gable_y 1.0.0 as roof at 0 0 3000 set width 6000 set depth 8000 set height 1400
)");
    QVERIFY(componentOnly.ok);
    house.set_house_project(componentOnly.house);
    QTRY_VERIFY(house.component_mode());
    QTRY_VERIFY(!house.plan_mode());
    QTRY_VERIFY(item("houseComponentLibrary"));
    QTRY_VERIFY(item("houseComponentAdd_house.shell"));
    click("houseComponentAdd_house.shell");
    QTRY_VERIFY(!house.component_instances().isEmpty());
    QTRY_VERIFY(item("houseComponentInspector"));
    QVERIFY(window->property("houseMode").toBool());
    if (house.filament_available()) {
      QVERIFY(item("mode_render"));
      click("mode_render");
      QTRY_VERIFY(item("renderPane"));
      QTRY_VERIFY(item("renderCadView"));
      QVERIFY(item("renderMode"));
      QCOMPARE(item("renderMode")->property("count").toInt(), 2);
      QVERIFY(item("renderQuality"));
      QVERIFY(item("renderResolution"));
      QVERIFY(item("renderSamples"));
      QTRY_VERIFY(house.render_camera_ready());
      QCOMPARE(house.render_mode(), QStringLiteral("filament"));
      QCOMPARE(house.render_quality(), 1);
      QMetaObject::invokeMethod(item("renderQuality"), "activated",
                                Q_ARG(int, 0));
      QTRY_COMPARE(house.render_quality(), 0);
      QMetaObject::invokeMethod(item("renderResolution"), "activated",
                                Q_ARG(int, 0));
      QTRY_COMPARE(house.render_width(), 1280);
      QTRY_COMPARE(house.render_height(), 720);
      QMetaObject::invokeMethod(item("renderSamples"), "activated",
                                Q_ARG(int, 2));
      QTRY_COMPARE(house.render_samples(), 512);
      QMetaObject::invokeMethod(item("renderMode"), "activated", Q_ARG(int, 1));
      QTRY_COMPARE(house.render_mode(), QStringLiteral("mitsuba"));
      QMetaObject::invokeMethod(item("renderMode"), "activated", Q_ARG(int, 0));
      QTRY_COMPARE(house.render_mode(), QStringLiteral("filament"));
      QMetaObject::invokeMethod(item("renderQuality"), "activated",
                                Q_ARG(int, 1));
      QMetaObject::invokeMethod(item("renderResolution"), "activated",
                                Q_ARG(int, 1));
      QMetaObject::invokeMethod(item("renderSamples"), "activated",
                                Q_ARG(int, 3));
      QTRY_COMPARE(house.render_quality(), 1);
      QTRY_COMPARE(house.render_width(), 1920);
      QTRY_COMPARE(house.render_samples(), 1024);
      auto* render_pane = item("renderPane");
      QVERIFY(render_pane);
      const bool original_dark = window->property("darkTheme").toBool();
      window->setProperty("darkTheme", false);
      QTRY_VERIFY(render_pane->property("color").value<QColor>().lightness() > 128);
      QTRY_VERIFY(window->grabWindow().save(
          QCoreApplication::applicationDirPath() + "/render_workspace_light.png"));
      window->setProperty("darkTheme", true);
      QTRY_VERIFY(render_pane->property("color").value<QColor>().lightness() < 128);
      QTRY_VERIFY(window->grabWindow().save(
          QCoreApplication::applicationDirPath() + "/render_workspace_dark.png"));
      window->setProperty("darkTheme", original_dark);
      QVERIFY(item("renderImage"));
      QVERIFY(item("renderRefresh"));
      QVERIFY(item("renderSave"));
      QVERIFY(item("renderLayers"));
      QVERIFY(item("renderReferenceOpenTop"));
      QImage reference(64, 48, QImage::Format_RGB32);
      reference.fill(Qt::darkBlue);
      const QString referencePath = dir.filePath(QStringLiteral("reference.png"));
      QVERIFY(reference.save(referencePath));
      QVERIFY(house.set_reference_photo(referencePath));
      QTRY_VERIFY(house.reference_photo_available());
      QTRY_VERIFY(item("renderReferenceImage")->property("source").toUrl().isLocalFile());
      QVERIFY(item("renderReferenceOpen"));
      QVERIFY(item("renderReferenceToggle"));
      QVERIFY(item("renderReferenceOpacity"));
      QVERIFY(item("renderReferenceCompare"));
      click("renderReferenceToggle");
      QTRY_VERIFY(!item("renderReferenceToggle")->property("checked").toBool());
      click("renderReferenceToggle");
      window->setWidth(720);
      window->setHeight(480);
      QTest::qWait(250);
      for (const char* name : {"renderSave", "renderRefresh", "renderLayers",
                               "renderTitle"}) {
        auto* target = item(name);
        QVERIFY2(target, name);
        const QPointF right =
            target->mapToScene(QPointF(target->width(), 0));
        QVERIFY2(right.x() <= window->width() + 1, name);
      }
      window->setWidth(1280);
      window->setHeight(800);
      QTest::qWait(250);
    }
    // History is shared: the two House messages stay when the same chat is
    // viewed from the Part workspace, and the panel stays open on the switch.
    click("openAi");
    QTRY_VERIFY(item("aiPanel") && item("aiPanel")->isVisible());
    QTRY_VERIFY(item("renderPane")->width() < window->width());
    QTRY_COMPARE(item("aiConversation")->property("count").toInt(), 2);
    click("mode_part");
    QTRY_VERIFY(window->property("partMode").toBool());
    QVERIFY(!window->property("houseMode").toBool());
    QTRY_VERIFY(item("aiPanel")->isVisible());
    QTRY_VERIFY(item("aiContext")->property("text").toString()
                    .contains(QStringLiteral("Деталь")));
    QCOMPARE(item("aiConversation")->property("count").toInt(), 2);
    QVERIFY(window->grabWindow().save(QCoreApplication::applicationDirPath() +
                                      "/house_mode.png"));
  }
};

QTEST_MAIN(HouseQmlTest)
#include "house_qml_test.moc"
