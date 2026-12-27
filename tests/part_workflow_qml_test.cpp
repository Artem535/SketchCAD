#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <TopExp_Explorer.hxx>

#include <functional>
#include <optional>
#include <utility>

#include "ai_controller.h"
#include "ai_settings.h"
#include "keychain_secret_store.h"
#include "cad_view.h"
#include "part_controller.h"
#include "project_session.h"
#include "sketchcad/project_io.h"
#include "recovery_coordinator.h"
#include "script_controller.h"
#include "sketch_controller.h"

QString system_ttf_font() {
  const QStringList paths{
      QStringLiteral("/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf"),
      QStringLiteral("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"),
      QStringLiteral("/usr/share/fonts/TTF/DejaVuSans.ttf"),
      QStringLiteral("/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf"),
      QStringLiteral("/usr/share/fonts/truetype/liberation2/LiberationSans-Regular.ttf"),
  };
  for (const QString& path : paths)
    if (QFileInfo::exists(path)) return path;
  return {};
}

class PartWorkflowQmlTest : public QObject {
  Q_OBJECT
 private slots:
  void assembly_pane_places_and_resets_a_body() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]);\ntranslate([20, 0, 0]) "
                       "cube([10, 10, 10]);\n"),
        2));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    auto item = [&](const char* name) {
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
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(50);
    };
    auto* mode = item("mode_assembly");
    QVERIFY(mode);
    QVERIFY2(mode->isEnabled(), "assembly tab must be enabled for a part");
    click("mode_assembly");
    QTRY_VERIFY(window->property("assemblyMode").toBool());
    QVERIFY(part.assembly_mode());
    QTRY_VERIFY(item("assemblyPane"));
    QTRY_VERIFY(item("assemblyComponents"));
    QTRY_VERIFY(item("assemblyTx"));
    QVERIFY(item("assemblyImport"));
    QVERIFY(item("assemblyApply"));
    QVERIFY(item("assemblyReset"));
    QVERIFY(item("assemblyVisibility"));
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/assembly_mode.png"));
    // The first body is selected automatically; moving it creates one
    // document command and the pane shows the committed value.
    item("assemblyTx")->setProperty("text", QStringLiteral("12.5"));
    click("assemblyApply");
    QTRY_COMPARE(part.assembly_components().at(0).toMap()
                     .value("translation").toList().at(0).toDouble(),
                 12.5);
    click("assemblyReset");
    QTRY_COMPARE(part.assembly_components().at(0).toMap()
                     .value("translation").toList().at(0).toDouble(),
                 0.0);
    click("mode_part");
    QTRY_VERIFY(window->property("partMode").toBool());
    QVERIFY(!window->property("assemblyMode").toBool());
    QVERIFY(!part.assembly_mode());
  }

  void assembly_constraint_dialog_adds_fixed_and_coincident() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]);\ntranslate([20, 0, 0]) "
                       "cube([10, 10, 10]);\n"),
        2));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    auto item = [&](const char* name) {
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
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(60);
    };
    click("mode_assembly");
    QTRY_VERIFY(window->property("assemblyMode").toBool());
    QTRY_VERIFY(item("assemblyConstraintsButton"));
    click("assemblyConstraintsButton");
    auto* dialog = window->findChild<QObject*>("assemblyConstraintsDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(item("assemblyConstraintKind"));
    QVERIFY(item("assemblyConstraintFirst"));
    QVERIFY(item("assemblyConstraintSecond"));
    QVERIFY(item("assemblyConstraintFirstAxis"));
    QVERIFY(item("assemblyConstraintSecondAxis"));
    QVERIFY(item("assemblyConstraintValue"));
    QVERIFY(item("assemblyConstraintAdd"));
    // Default kind is fixed; add it for the first component.
    click("assemblyConstraintAdd");
    QTRY_COMPARE(part.assembly_constraints().size(), 1);
    QCOMPARE(part.assembly_dof(), 6);
    // Coincident: the dialog defaults to the first two components.
    item("assemblyConstraintKind")->setProperty("currentIndex", 1);
    QTRY_VERIFY(item("assemblyConstraintSecond")->isEnabled());
    click("assemblyConstraintAdd");
    QTRY_COMPARE(part.assembly_dof(), 3);
    QVERIFY(part.assembly_status().contains(QStringLiteral("DOF 3")));
    QVERIFY(part.assembly_constraints().at(1).toMap()
                .value("text").toString().contains(QStringLiteral("Совпадение")));
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/assembly_constraints.png"));
    // Replace coincidence with a distance to exercise the value/axis form.
    const QString coincident_id = part.assembly_constraints().at(1).toMap()
                                      .value("id").toString();
    QVERIFY(part.remove_assembly_constraint(coincident_id));
    item("assemblyConstraintKind")->setProperty("currentIndex", 5);
    QTRY_VERIFY(item("assemblyConstraintValue")->isVisible());
    QVERIFY(!item("assemblyConstraintFirstAxis")->isVisible());
    item("assemblyConstraintValue")->setProperty("text", QStringLiteral("20"));
    click("assemblyConstraintAdd");
    QTRY_COMPARE(part.assembly_constraints().size(), 2);
    QCOMPARE(part.assembly_dof(), 5);
    QVERIFY(part.assembly_constraints().at(1).toMap()
                .value("text").toString().contains(QStringLiteral("Расстояние")));
    click("assemblyConstraintsClose");
    QTRY_VERIFY(!dialog->property("visible").toBool());
    click("mode_part");
    QTRY_VERIFY(window->property("partMode").toBool());
    QVERIFY(!part.assembly_mode());
  }

  void assembly_reference_pickers_build_a_constraint() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]);\ntranslate([20, 0, 0]) "
                       "cube([10, 10, 10]);\n"),
        2));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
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
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(60);
    };
    click("mode_assembly");
    QTRY_VERIFY(window->property("assemblyMode").toBool());
    QTRY_VERIFY(item("assemblyConstraintsButton"));
    click("assemblyConstraintsButton");
    auto* dialog = window->findChild<QObject*>("assemblyConstraintsDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto* loader = window->findChild<QObject*>("assemblyPane");
    QVERIFY(loader);
    auto* assembly = qvariant_cast<QObject*>(loader->property("item"));
    QVERIFY(assembly);
    item("assemblyConstraintKind")->setProperty("currentIndex", 1);
    QTRY_VERIFY(item("assemblyReferenceFirstPick")->isVisible());
    QVERIFY(item("assemblyReferenceSecondPick")->isVisible());
    QVERIFY(QMetaObject::invokeMethod(item("assemblyReferenceFirstPick"),
                                      "clicked"));
    QTRY_VERIFY(assembly->property("referencePicking").toBool());
    QTRY_VERIFY(!dialog->property("visible").toBool());
    const QVariantList first_world{
        QStringLiteral("point"), 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    QVERIFY(QMetaObject::invokeMethod(
        assembly, "referencePicked",
        Q_ARG(QVariant, QVariant::fromValue(first_world))));
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(!assembly->property("referenceFirst").isNull());
    QVERIFY(QMetaObject::invokeMethod(item("assemblyReferenceSecondPick"),
                                      "clicked"));
    QTRY_VERIFY(assembly->property("referencePicking").toBool());
    const QVariantList second_world{
        QStringLiteral("point"), 20.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    QVERIFY(QMetaObject::invokeMethod(
        assembly, "referencePicked",
        Q_ARG(QVariant, QVariant::fromValue(second_world))));
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(!assembly->property("referenceSecond").isNull());
    click("assemblyConstraintAdd");
    QTRY_COMPARE(part.assembly_constraints().size(), 1);
    QVERIFY(part.assembly_constraints().front().toMap().value("text").toString()
                .contains(QStringLiteral("Совпадение точек")));
    QVERIFY(assembly->property("referenceFirst").isNull());
  }

  void main_shell_preview_cancel_confirm_and_history() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    // Empty documents can be viewed without starting an operation (#65).
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QVERIFY(window->property("partMode").toBool());
    QVERIFY(!part.previewing());
    QVERIFY(QMetaObject::invokeMethod(window, "leavePartMode"));
    sketch.set_snap_enabled(false);
    sketch.set_tool("rectangle");
    for (const auto p : {sketch.screen_of(10, 10), sketch.screen_of(60, 30)}) {
      sketch.press(p.x(), p.y()); sketch.release(p.x(), p.y());
    }
    auto item = [&](const char* name) {
      if (auto* found = window->findChild<QQuickItem*>(name)) return found;
      // Repeater delegates belong to the visual tree, not necessarily the
      // window's QObject ownership tree.
      std::function<QQuickItem*(QQuickItem*)> find = [&](QQuickItem* parent) -> QQuickItem* {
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
      if (auto* flick = item("partToolFlick")) {
        bool in_rail = false;
        for (auto* p = target->parentItem(); p; p = p->parentItem())
          if (p == flick) in_rail = true;
        if (in_rail) {
          const auto in_flick = target->mapToItem(flick, QPointF(0, 0));
          double offset = flick->property("contentY").toDouble();
          if (in_flick.y() < 0) offset += in_flick.y();
          else if (in_flick.y() + target->height() > flick->height())
            offset += in_flick.y() + target->height() - flick->height();
          flick->setProperty("contentY", offset);
          QTest::qWait(30);
        }
      }
      const auto point = target->mapToScene(QPointF(target->width()/2, target->height()/2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(30);
    };
    auto* mode = item("mode_part");
    QVERIFY(mode);
    QVERIFY(mode->isEnabled());
    const auto revision = sketch.document().revision();
    click("mode_part");
    QVERIFY(!part.previewing());
    QCOMPARE(sketch.document().revision(), revision);
    QTRY_VERIFY(item("constructionManager"));
    QTRY_VERIFY(item("cadView"));
    QVERIFY(item("cadError"));
    QVERIFY(item("openAi"));
    click("openAi");
    auto* ai_panel = window->findChild<QObject*>("aiPanel");
    QVERIFY(ai_panel);
    QTRY_VERIFY(ai_panel->property("visible").toBool());
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/ai_dock.png"));
    QVERIFY(item("aiGoal"));
    QVERIFY(item("aiConversation"));
    QVERIFY(item("aiNewChat"));
    QVERIFY(ai.conversation().isEmpty());
    QVERIFY(item("aiRun"));
    QVERIFY(item("aiRun")->isEnabled());
    QVERIFY(item("aiPickImage"));
    QVERIFY(item("aiPasteImage"));
    QVERIFY(item("aiApply"));
    QVERIFY(item("aiClose"));
    click("openAi");
    QTRY_VERIFY(!ai_panel->property("visible").toBool());
    auto* manager = item("constructionManager");
    auto* construction = item("constructionSketch");
    QVERIFY(construction);
    QVERIFY(item("constructionActions"));
    QVERIFY(construction->property("constructionSelected").toBool());
    QVERIFY(manager->isVisible());
    QVERIFY(manager->mapToScene(QPointF(0, 0)).x() > window->width() / 2);
    QVERIFY(manager->contains(manager->mapFromScene(
        construction->mapToScene(QPointF(construction->width()/2, construction->height()/2)))));
    auto* canvas = item("sketchCanvas");
    QVERIFY(canvas);
    QVERIFY(canvas->isVisible());
    QVERIFY(!canvas->isEnabled());
    auto* merge_action = window->findChild<QObject*>("mergeVerticesAction");
    QVERIFY(merge_action);
    QVERIFY(!merge_action->property("enabled").toBool());
    QTest::keyClick(window, Qt::Key_Delete);
    QCOMPARE(sketch.document().revision(), revision);
    QTRY_VERIFY(item("startExtrusion"));
    click("startExtrusion");
    QTRY_VERIFY(part.previewing());
    window->resize(720, 480);
    QTest::qWait(50);
    for (const auto* name : {"heightInput", "extrusionDirection",
                             "confirmExtrusion", "cancelExtrusion"}) {
      auto* control = item(name);
      QVERIFY2(control, name);
      const auto right = control->mapToScene(QPointF(control->width(), 0)).x();
      const auto manager_right = manager->mapToScene(QPointF(manager->width(), 0)).x();
      QVERIFY2(right <= manager_right, name);
    }
    window->resize(1280, 800);
    QTest::qWait(50);
    QTRY_VERIFY(item("extrusionDirection"));
    QVERIFY(!part.extrusion_reversed());
    click("extrusionDirection");
    QTRY_VERIFY(part.extrusion_reversed());
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/extrusion_inward.png"));
    click("extrusionDirection");
    QTRY_VERIFY(!part.extrusion_reversed());
    QTRY_VERIFY(item("cancelExtrusion"));
    click("cancelExtrusion");
    QTRY_VERIFY(!part.previewing());
    auto* tool_rail = item("partToolRail");
    QVERIFY(tool_rail);
    QVERIFY(tool_rail->mapToScene(QPointF(0, 0)).x() < window->width() / 2);
    auto* extrude_tool = item("startExtrusion");
    QVERIFY(tool_rail->contains(tool_rail->mapFromScene(
        extrude_tool->mapToScene(QPointF(extrude_tool->width()/2, extrude_tool->height()/2)))));
    QVERIFY(!part.has_extrusion());
    QVERIFY(window->property("partMode").toBool());
    QCOMPARE(sketch.document().revision(), revision);
    click("backToSketch");
    QTRY_VERIFY(!window->property("partMode").toBool());
    click("finishSketch");
    QVERIFY(window->property("partMode").toBool());
    QVERIFY(!part.previewing());
    QCOMPARE(sketch.document().revision(), revision);
    click("startExtrusion");
    QTRY_VERIFY(part.previewing());
    click("confirmExtrusion");
    QTRY_VERIFY(part.has_extrusion());
    QVERIFY(!part.previewing());
    // Drawing mode: the automatic read-only sheet appears and is refreshed
    // from the committed part without leaving a sketch behind.
    auto* drawing_mode = item("mode_drawing");
    QVERIFY(drawing_mode);
    QVERIFY(drawing_mode->isEnabled());
    click("mode_drawing");
    QTRY_VERIFY(window->property("drawingMode").toBool());
    QVERIFY(!window->property("partMode").toBool());
    QTRY_VERIFY(item("drawingImage"));
    auto* sheet = item("drawingImage");
    QTRY_VERIFY(!sheet->property("source").toString().isEmpty());
    QVERIFY(sheet->property("source").toString().startsWith(
        QStringLiteral("data:image/png;base64,")));
    QVERIFY(item("drawingDimensionsPanel"));
    QTRY_VERIFY(item("drawingDimensions"));
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/drawing_mode.png"));
    click("mode_part");
    QTRY_VERIFY(window->property("partMode").toBool());
    QVERIFY(!window->property("drawingMode").toBool());
    QTRY_VERIFY(item("startExtrusion"));
    auto* part_loader = window->findChild<QObject*>("partPane");
    QVERIFY(part_loader);
    QTRY_VERIFY(qvariant_cast<QObject*>(part_loader->property("item")) != nullptr);
    auto* pane = qvariant_cast<QObject*>(part_loader->property("item"));
    QVERIFY(pane);
    // Selected-edge workflow: the pick itself needs the GL renderer, so this
    // offscreen test drives the same controller state that a tap produces.
    const auto revision_after_base = sketch.document().revision();
    const sketchcad::PartDefinition base_definition{
        {{1, sketchcad::PartSketch{sketch.document().sketch(),
                                   sketchcad::SketchSupport::plane(
                                       sketchcad::SketchPlane::kXy)}},
         {2, sketchcad::PartExtrusion{1, *sketch.document().extrusion_height()}}}};
    const auto base_build = sketchcad::rebuild_part(base_definition);
    QVERIFY(std::holds_alternative<sketchcad::PartBuild>(base_build));
    const auto& base_shape = std::get<sketchcad::PartBuild>(base_build).body.shape;
    std::optional<sketchcad::EdgeReference> vertical_edge;
    for (TopExp_Explorer it(base_shape, TopAbs_EDGE); it.More() && !vertical_edge; it.Next())
      if (auto described = sketchcad::describe_straight_edge(base_shape, it.Current());
          described && (*described)[2] == 0 && (*described)[5] == 1)
        vertical_edge = described;
    QVERIFY(vertical_edge);
    const QVariantList edge_reference{(*vertical_edge)[0], (*vertical_edge)[1],
                                      (*vertical_edge)[2], (*vertical_edge)[3],
                                      (*vertical_edge)[4], (*vertical_edge)[5]};
    QTRY_VERIFY(item("selectedEdgeCount"));
    QVERIFY(!item("selectedEdgeCount")->isVisible());
    QVERIFY(part.toggle_edge(edge_reference));
    QTRY_VERIFY(item("selectedEdgeCount")->isVisible());
    QVERIFY(item("selectedEdgeCount")->isVisible());
    QVERIFY(item("selectedEdgeCount")->property("text").toString().contains("1"));
    QCOMPARE(sketch.document().revision(), revision_after_base);
    QTRY_VERIFY(item("filletSelected"));
    QVERIFY(item("filletSelected")->isVisible());
    QVERIFY(item("clearEdgeSelection")->isVisible());
    click("clearEdgeSelection");
    QVERIFY(!part.selected_edge_count());
    QVERIFY(!item("selectedEdgeCount")->isVisible());
    QVERIFY(part.toggle_edge(edge_reference));
    QTRY_VERIFY(item("filletSelected")->isVisible());
    QTest::qWait(30);
    click("filletSelected");
    QTRY_VERIFY(part.previewing());
    QCOMPARE(part.preview_kind(), QStringLiteral("fillet"));
    click("cancelExtrusion");
    QVERIFY(!part.previewing());
    QCOMPARE(part.selected_edge_count(), 1);
    QCOMPARE(sketch.document().revision(), revision_after_base);
    QTRY_VERIFY(item("filletSelected")->isVisible());
    QTest::qWait(30);
    click("filletSelected");
    QTRY_VERIFY(part.can_confirm());
    click("confirmFillet");
    QVERIFY(!part.previewing());
    QCOMPARE(part.selected_edge_count(), 0);
    QVERIFY(sketch.document().revision() != revision_after_base);
    QVERIFY(sketch.undo());
    QVERIFY(part.has_extrusion());
    QCOMPARE(part.selected_edge_count(), 0);
    QTRY_VERIFY(item("beginFillet"));
    click("beginFillet");
    QVERIFY(part.previewing());
    QCOMPARE(part.preview_kind(), QStringLiteral("fillet"));
    QVERIFY(item("filletRadius"));
    click("cancelExtrusion");
    QVERIFY(!part.previewing());
    click("beginFillet");
    QVERIFY(part.can_confirm());
    click("confirmFillet");
    QVERIFY(!part.previewing());
    const double before_fillet_edit = part.volume();
    const QString fillet_id =
        part.features().last().toMap().value("id").toString();
    pane->setProperty("selectedId", fillet_id);
    QTRY_VERIFY(item("featureRadius"));
    item("featureRadius")->setProperty("text", "3");
    auto* radius_apply = item("featureRadiusApply");
    QVERIFY(radius_apply);
    QVERIFY(QMetaObject::invokeMethod(radius_apply, "clicked"));
    QVERIFY(part.volume() < before_fillet_edit);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - before_fillet_edit) < 1e-4);
    QVERIFY(sketch.undo()); // remove fillet; retain base extrusion
    QVERIFY(part.has_extrusion());
    QVERIFY(sketch.undo());
    QVERIFY(!part.has_extrusion());
    QVERIFY(sketch.redo());
    QVERIFY(part.has_extrusion());
    QTRY_VERIFY(item("beginChamfer"));
    const double before_chamfer = part.volume();
    click("beginChamfer");
    QVERIFY(part.previewing());
    QCOMPARE(part.preview_kind(), QStringLiteral("chamfer"));
    QVERIFY(item("chamferDistance"));
    click("cancelExtrusion");
    QVERIFY(!part.previewing());
    click("beginChamfer");
    QVERIFY(part.can_confirm());
    click("confirmChamfer");
    QVERIFY(!part.previewing());
    QVERIFY(part.volume() < before_chamfer);
    const double before_chamfer_edit = part.volume();
    const QString chamfer_id =
        part.features().last().toMap().value("id").toString();
    pane->setProperty("selectedId", chamfer_id);
    QTRY_VERIFY(item("featureDistance"));
    item("featureDistance")->setProperty("text", "3");
    auto* distance_apply = item("featureDistanceApply");
    QVERIFY(distance_apply);
    QVERIFY(QMetaObject::invokeMethod(distance_apply, "clicked"));
    QVERIFY(part.volume() < before_chamfer_edit);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - before_chamfer_edit) < 1e-4);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - before_chamfer) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(part.volume() < before_chamfer);
    QVERIFY(sketch.undo());
    QVERIFY(part.has_extrusion());
    QVERIFY(part.toggle_edge(edge_reference));
    QTRY_VERIFY(item("chamferSelected"));
    QVERIFY(item("chamferSelected")->isVisible());
    click("chamferSelected");
    QVERIFY(part.previewing());
    QCOMPARE(part.preview_kind(), QStringLiteral("chamfer"));
    QCOMPARE(part.selected_edge_count(), 1);
    click("cancelExtrusion");
    QVERIFY(!part.previewing());
    QCOMPARE(part.selected_edge_count(), 1);
    click("chamferSelected");
    QTRY_VERIFY(part.can_confirm());
    click("confirmChamfer");
    QVERIFY(!part.previewing());
    QCOMPARE(part.selected_edge_count(), 0);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - before_chamfer) < 1e-4);
    QTRY_VERIFY(item("beginShell"));
    const double before_shell = part.volume();
    click("beginShell");
    auto* shell_dialog = window->findChild<QObject*>("shellDialog");
    QVERIFY(shell_dialog);
    QTRY_VERIFY(shell_dialog->property("visible").toBool());
    QTRY_VERIFY(item("shellThickness"));
    QTRY_VERIFY(item("shellOpening"));
    QCOMPARE(item("shellOpening")->property("currentIndex").toInt(), 0);
    click("shellCancel");
    QTRY_VERIFY(!shell_dialog->property("visible").toBool());
    QVERIFY(std::abs(part.volume() - before_shell) < 1e-4);
    click("beginShell");
    auto* shell_thickness = item("shellThickness");
    QVERIFY(shell_thickness);
    shell_thickness->setProperty("text", "2");
    click("shellApply");
    QTRY_VERIFY(part.volume() < before_shell);
    QTRY_VERIFY(!shell_dialog->property("visible").toBool());
    const double shell_with_two = part.volume();
    const QString shell_id =
        part.features().last().toMap().value("id").toString();
    pane->setProperty("selectedId", shell_id);
    QTRY_VERIFY(item("shellFeatureThickness"));
    QTRY_VERIFY(item("shellFeatureOpening"));
    item("shellFeatureThickness")->setProperty("text", "3");
    auto* shell_apply = item("shellFeatureApply");
    QVERIFY(shell_apply);
    QVERIFY(QMetaObject::invokeMethod(shell_apply, "clicked"));
    QVERIFY(std::abs(part.volume() - shell_with_two) > 1e-4);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - shell_with_two) < 1e-4);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - before_shell) < 1e-4);
    QTRY_VERIFY(item("constructionExtrusion"));
    click("constructionExtrusion");
    click("changeHeight");
    QVERIFY(part.previewing());
    QTest::keyClick(window, Qt::Key_Z, Qt::ControlModifier);
    QTRY_VERIFY(!part.previewing());
    QVERIFY(!part.has_extrusion());
    QVERIFY(sketch.redo());
    QVERIFY(part.has_extrusion());
    QTRY_VERIFY(item("supportSelection"));
    auto* support = item("supportSelection");
    const auto before_select = sketch.document().revision();
    QCOMPARE(support->property("currentIndex").toInt(), -1);
    QVERIFY(!item("createSupportSketch")->isEnabled());
    QVERIFY(support->setProperty("currentIndex", 4)); // right body support
    QCOMPARE(sketch.document().revision(), before_select);
    QVERIFY(support->property("currentText").toString().contains("+X"));
    auto* support_hint = item("supportHint");
    QVERIFY(support_hint);
    QVERIFY(support_hint->property("text").toString().contains(QString::fromUtf8("На опоре")));
    auto* top_shortcut = item("topFaceSketch");
    QVERIFY(top_shortcut);
    QVERIFY(top_shortcut->isVisible());
    QVERIFY(top_shortcut->property("text").toString().contains(
        QString::fromUtf8("верхней грани")));
    click("createSupportSketch");
    QTRY_VERIFY(!window->property("partMode").toBool());
    QVERIFY(sketch.has_support_reference());
    QTRY_VERIFY(item("supportReferenceChip"));
    QVERIFY(item("supportReferenceChip")->isVisible());
    QTest::qWait(100);
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/sketch_support_right.png"));
    const auto right_sketch = part.active_sketch();
    QVERIFY(right_sketch != QStringLiteral("1"));
    QCOMPARE(std::get<sketchcad::PartSketch>(
                 sketch.document().part_definition()->features.back().operation).support.face,
             sketchcad::BodyFace::kRight);
    const double before_side_cut = part.volume();
    sketch.set_tool("circle");
    for (const auto p : {sketch.screen_of(0, 0), sketch.screen_of(3, 0)}) {
      sketch.press(p.x(), p.y()); sketch.release(p.x(), p.y());
    }
    click("finishSketch");
    QTRY_VERIFY(item("startCut"));
    click("startCut");
    QVERIFY(part.previewing());
    click("confirmCut");
    QVERIFY(part.volume() < before_side_cut);
    const auto side_cut = QString::number(sketch.document().part_definition()->features.back().id);
    QVERIFY(part.remove_feature(side_cut));
    QVERIFY(part.remove_feature(right_sketch));
    QTRY_VERIFY(item("addTopSketch"));
    click("addTopSketch");
    QTRY_VERIFY(!window->property("partMode").toBool());
    QVERIFY(sketch.has_support_reference());
    QTRY_VERIFY(item("supportReferenceChip"));
    QVERIFY(item("supportReferenceChip")->isVisible());
    const auto top_sketch = part.active_sketch();
    QVERIFY(top_sketch != QStringLiteral("1"));
    sketch.set_tool("circle");
    for (const auto p : {sketch.screen_of(0, 0), sketch.screen_of(3, 0)}) {
      sketch.press(p.x(), p.y()); sketch.release(p.x(), p.y());
    }
    click("finishSketch");
    QTRY_VERIFY(item("startCut"));
    // Bounded-depth cut: preview, edit the depth, check compact layout and
    // commit; undo it before the existing through-cut path.
    QTRY_VERIFY(item("startBoundedCut"));
    QCOMPARE(item("startBoundedCut")->property("text").toString(),
             QStringLiteral("Внутрь"));
    const double before_bounded = part.volume();
    click("startBoundedCut");
    QVERIFY(part.previewing());
    QCOMPARE(part.preview_kind(), QStringLiteral("cut_depth"));
    QTRY_VERIFY(item("cutDepth"));
    QVERIFY(item("cutDepth")->isVisible());
    QVERIFY(item("confirmCutDepth")->isVisible());
    auto* depth = item("cutDepth");
    depth->forceActiveFocus();
    QTest::keyClick(window, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(window, Qt::Key_2);
    QTRY_COMPARE(part.cut_depth(), 2.0);
    QVERIFY(part.volume() < before_bounded);
    auto* depth_manager = item("constructionManager");
    window->resize(720, 480);
    QTest::qWait(50);
    for (const auto* name : {"cutDepth", "confirmCutDepth"}) {
      auto* control = item(name);
      QVERIFY(control);
      const auto right = control->mapToScene(QPointF(control->width(), 0)).x();
      const auto manager_right =
          depth_manager->mapToScene(QPointF(depth_manager->width(), 0)).x();
      QVERIFY2(right <= manager_right, name);
    }
    window->resize(1280, 800);
    QTest::qWait(50);
    click("confirmCutDepth");
    QVERIFY(!part.previewing());
    QVERIFY(part.volume() < before_bounded);
    QVERIFY(sketch.undo());
    QCOMPARE(part.volume(), before_bounded);
    QTRY_VERIFY(item("startCut"));
    click("startCut");
    QVERIFY(part.previewing());
    QCOMPARE(part.preview_kind(), QStringLiteral("cut"));
    click("cancelExtrusion");
    QVERIFY(!part.previewing());
    click("startCut");
    click("confirmCut");
    QVERIFY(part.volume() < 10000);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - 10000) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(part.volume() < 10000);
    const auto cut = QString::number(sketch.document().part_definition()->features.back().id);
    QVERIFY(part.remove_feature(cut));
    QVERIFY(part.remove_feature(top_sketch));
    click("backToSketch");
    QTRY_VERIFY(!window->property("partMode").toBool());
    // Finish and return stay accessible at the supported compact size.
    window->resize(720, 600);
    QTest::qWait(50);
    QVERIFY(item("finishSketch")->isVisible());
    item("inspector")->setProperty("open", true);
    QTest::qWait(300);
    QVERIFY(item("finishSketch")->x() + item("finishSketch")->width() <=
            item("inspector")->x());
    click("finishSketch");
    QVERIFY(window->property("partMode").toBool());
    QVERIFY(item("backToSketch")->isVisible());
    manager = item("constructionManager");
    QVERIFY(manager);
    QVERIFY(manager->mapToScene(QPointF(0, 0)).x() > window->width() / 2);
    auto* back = item("backToSketch");
    const auto back_center = back->mapToScene(QPointF(back->width()/2, back->height()/2));
    QVERIFY(back_center.x() < window->width() && back_center.y() < window->height());
    click("backToSketch");
    // An open contour can be inspected, but cannot start extrusion.
    QVERIFY(part.remove());
    sketch.set_tool("line");
    for (const auto p : {sketch.screen_of(80, 80), sketch.screen_of(90, 90)}) {
      sketch.press(p.x(), p.y()); sketch.release(p.x(), p.y());
    }
    click("finishSketch");
    QVERIFY(window->property("partMode").toBool());
    QTRY_VERIFY(item("startExtrusion"));
    QVERIFY(!item("startExtrusion")->isEnabled());
    QVERIFY(!part.previewing());
  }
  void dimension_tool_works_on_a_support_sketch() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(part.import_script_body(QStringLiteral("cube([100,80,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    sketch.set_snap_enabled(false);
    sketch.set_auto_dimensions(false);
    sketch.set_auto_constraints(false);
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
      if (auto* flick = item("toolRailFlick")) {
        bool in_rail = false;
        for (auto* parent = target->parentItem(); parent;
             parent = parent->parentItem())
          in_rail = in_rail || parent == flick;
        if (in_rail) {
          const auto local = target->mapToItem(flick, QPointF(0, 0));
          double offset = flick->property("contentY").toDouble();
          if (local.y() < 0)
            offset += local.y();
          else if (local.y() + target->height() > flick->height())
            offset += local.y() + target->height() - flick->height();
          flick->setProperty("contentY", offset);
          QTest::qWait(30);
        }
      }
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(80);
    };
    auto tap = [&](double x, double y) {
      const auto point = item("sketchCanvas")
                             ->mapToScene(sketch.screen_of(x, y))
                             .toPoint();
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point);
      QTest::qWait(80);
    };
    const auto before = sketch.dimensions().size();
    click("tool_line");
    tap(-20, -10);
    tap(20, -10);
    click("tool_dimension");
    tap(-20, -10);
    tap(20, -10);
    tap(0, -16);
    QTRY_VERIFY(sketch.dimensions().size() > before);
    QTRY_VERIFY(item("dimensionLabel_0"));
    auto* editor = window->findChild<QObject*>("dimensionEditorPopup");
    QVERIFY(editor);
    click("dimensionLabel_0");
    QTest::qWait(150);
    // The manual dimension tool creates a reference dimension (U10): it is
    // deliberately not editable.
    QVERIFY(!editor->property("visible").toBool());
    // A driving dimension created by the line tool must still be editable.
    sketch.set_auto_dimensions(true);
    click("tool_line");
    tap(-20, 10);
    tap(20, 10);
    QTRY_VERIFY(sketch.dimensions().size() > before + 1);
    unsigned long long driving_id = 0;
    for (const auto& row : sketch.dimensions()) {
      if (!row.toMap().value("reference").toBool())
        driving_id = row.toMap().value("id").toULongLong();
    }
    QVERIFY(driving_id != 0);
    QTRY_VERIFY(item("dimensionLabel_1"));
    click("dimensionLabel_1");
    QTRY_VERIFY(editor->property("visible").toBool());
    QTest::keyClick(window, Qt::Key_Escape);
    QTRY_VERIFY(!editor->property("visible").toBool());
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/dimension_on_support.png"));
  }

  void diamond_fill_dialog_creates_a_new_sketch() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(part.import_script_body(QStringLiteral("cube([100,80,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    sketch.set_snap_enabled(false);
    sketch.set_tool("rectangle");
    for (const auto point : {sketch.screen_of(-40, -30),
                             sketch.screen_of(40, 30)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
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
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(80);
    };
    QTRY_VERIFY(item("sketchFill"));
    QVERIFY(item("sketchFill")->isEnabled());
    if (auto* flick = item("toolRailFlick")) {
      flick->setProperty("contentY",
                         std::max(0.0, flick->property("contentHeight").toDouble() -
                                           flick->height()));
      QTest::qWait(80);
    }
    click("sketchFill");
    auto* dialog = window->findChild<QObject*>("sketchFillDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    QCOMPARE(window->findChild<QObject*>("fillStepX")->property("text").toString(),
             QStringLiteral("15"));
    window->findChild<QObject*>("fillStepX")->setProperty("text", "20");
    window->findChild<QObject*>("fillStepY")->setProperty("text", "20");
    const auto boundary = part.active_sketch();
    click("fillApply");
    QTRY_VERIFY(part.active_sketch() != boundary);
    QTRY_VERIFY(part.previewing() == false);
    QTRY_VERIFY(sketch.document().sketch().entities().size() > 0);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QTest::qWait(100);
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/diamond_fill_sketch.png"));
    const auto fill = part.active_sketch();
    QVERIFY(part.begin_cut(fill));
    QVERIFY(part.confirm());
    bool diamond_width = false;
    for (const auto& row : part.drawing_dimensions()) {
      const auto map = row.toMap();
      if (map.value("kind").toString() == "diamond" &&
          map.value("label").toString() == "width" &&
          std::abs(map.value("value").toDouble() - 8.0) < 1e-9)
        diamond_width = true;
    }
    QVERIFY(diamond_width);
    click("mode_drawing");
    QTRY_VERIFY(window->property("drawingMode").toBool());
    QTRY_VERIFY(item("drawingImage"));
    QTRY_VERIFY(!item("drawingImage")->property("source").toString().isEmpty());
    QTest::qWait(150);
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/drawing_cover_ui.png"));
  }

  void honeycomb_fill_dialog_creates_a_new_sketch() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(part.import_script_body(QStringLiteral("cube([100,80,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    sketch.set_snap_enabled(false);
    sketch.set_tool("rectangle");
    for (const auto point : {sketch.screen_of(-40, -30),
                             sketch.screen_of(40, 30)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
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
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(80);
    };
    QTRY_VERIFY(item("sketchHoneycomb"));
    QVERIFY(item("sketchHoneycomb")->isEnabled());
    if (auto* flick = item("toolRailFlick")) {
      flick->setProperty("contentY",
                         std::max(0.0, flick->property("contentHeight").toDouble() -
                                           flick->height()));
      QTest::qWait(80);
    }
    const auto boundary = part.active_sketch();
    click("sketchHoneycomb");
    auto* dialog = window->findChild<QObject*>("honeycombFillDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    window->findChild<QObject*>("honeycombCell")->setProperty("text", "6");
    window->findChild<QObject*>("honeycombWall")->setProperty("text", "2");
    window->findChild<QObject*>("honeycombMargin")->setProperty("text", "0.5");
    click("honeycombApply");
    QTRY_VERIFY(part.active_sketch() != boundary);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    const auto fill = part.active_sketch();
    const auto& definition = *sketch.document().part_definition();
    const auto* fill_sketch =
        std::get_if<sketchcad::PartSketch>(&definition.features.back().operation);
    QVERIFY(fill_sketch);
    const auto profiles = sketchcad::analyze_profiles(fill_sketch->sketch);
    QVERIFY(profiles.ready_for_extrude());
    QCOMPARE(profiles.faces.size(), std::size_t(67));
    QTest::qWait(100);
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/honeycomb_fill_sketch.png"));
    // The dialog reports a bad parameter without replacing the current sketch.
    click("sketchHoneycomb");
    QTRY_VERIFY(dialog->property("visible").toBool());
    window->findChild<QObject*>("honeycombCell")->setProperty("text", "0");
    click("honeycombApply");
    QTRY_VERIFY(!window->findChild<QObject*>("honeycombDialogError")
                     ->property("text")
                     .toString()
                     .isEmpty());
    QCOMPARE(part.active_sketch(), fill);
  }

  void layer_color_swatch_opens_color_dialog() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10,10,10]); translate([20,0,0]) cube([10,10,10]);"),
        2));
    QVERIFY(part.add_layer("Graphite", "#000000FF"));
    QVERIFY(part.set_layer_color("Graphite", QColor(27, 31, 36)));
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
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
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(80);
    };
    QTRY_VERIFY(item("layersOpen"));
    if (auto* flick = item("partToolFlick")) {
      flick->setProperty("contentY",
                         std::max(0.0, flick->property("contentHeight").toDouble() -
                                           flick->height()));
      QTest::qWait(80);
    }
    click("layersOpen");
    auto* layersDialog = window->findChild<QObject*>("layersDialog");
    QVERIFY(layersDialog);
    QTRY_VERIFY(layersDialog->property("visible").toBool());
    QTRY_VERIFY(item("layerColor_Graphite"));
    auto* swatch = item("layerColor_Graphite");
    const QColor before = swatch->property("color").value<QColor>();
    QVERIFY(before.isValid());
    QCOMPARE(before.red(), 27);
    QCOMPARE(before.green(), 31);
    QCOMPARE(before.blue(), 36);
    click("layerColor_Graphite");
    auto* colorDialog = window->findChild<QObject*>("layerColorDialog");
    QVERIFY(colorDialog);
    QTRY_VERIFY(colorDialog->property("visible").toBool());
    colorDialog->setProperty("selectedColor", QColor(255, 0, 0));
    QVERIFY(QMetaObject::invokeMethod(colorDialog, "accept"));
    bool updated = false;
    QTRY_VERIFY(([&] {
      updated = false;
      for (const auto& row : part.layers()) {
        const auto map = row.toMap();
        if (map.value("name").toString() != QStringLiteral("Graphite")) continue;
        const QColor color(map.value("color").toString());
        updated = color.isValid() && color.red() == 255 && color.green() == 0 &&
                  color.blue() == 0;
      }
      return updated;
    })());
    QVERIFY(updated);
  }

  void custom_font_dialog_imports_text_outlines() {
    const QString font = system_ttf_font();
    if (font.isEmpty()) QSKIP("No system TTF font for the custom-font test");
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(part.import_script_body(QStringLiteral("cube([60,40,10]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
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
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(80);
    };
    QTRY_VERIFY(item("sketchFont"));
    QVERIFY(item("sketchFont")->isEnabled());
    if (auto* flick = item("toolRailFlick")) {
      flick->setProperty("contentY",
                         std::max(0.0, flick->property("contentHeight").toDouble() -
                                           flick->height()));
      QTest::qWait(80);
    }
    const auto before = part.active_sketch();
    click("sketchFont");
    auto* dialog = window->findChild<QObject*>("sketchFontDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    window->findChild<QObject*>("fontFile")->setProperty("text", font);
    window->findChild<QObject*>("fontText")->setProperty("text", "A");
    window->findChild<QObject*>("fontHeight")->setProperty("text", "8");
    click("fontApply");
    QTRY_VERIFY(part.active_sketch() != before);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    const auto& definition = *sketch.document().part_definition();
    const auto* sketch_feature =
        std::get_if<sketchcad::PartSketch>(&definition.features.back().operation);
    QVERIFY(sketch_feature);
    const auto profiles = sketchcad::analyze_profiles(sketch_feature->sketch);
    QVERIFY(profiles.ready_for_extrude());
    QVERIFY(!profiles.faces.empty());
    QVERIFY(!profiles.faces.front().holes.empty());
  }

  void artwork_dialog_imports_colored_svg() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(part.import_script_body(QStringLiteral("cube([60,40,10]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    QFile svg(dir.filePath("colors.svg"));
    QVERIFY(svg.open(QIODevice::WriteOnly));
    svg.write(
        "<svg xmlns=\"http://www.w3.org/2000/svg\">\n"
        "<g fill=\"#FF0000\"><path d=\"M -20 -10 L -5 -10 L -5 10 L -20 10 Z\"/></g>\n"
        "<g fill=\"#0000FF\"><path d=\"M 5 -10 L 20 -10 L 20 10 L 5 10 Z\"/></g>\n"
        "</svg>\n");
    svg.close();
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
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
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(80);
    };
    QTRY_VERIFY(item("importArtwork"));
    if (auto* flick = item("partToolFlick")) {
      flick->setProperty("contentY",
                         std::max(0.0, flick->property("contentHeight").toDouble() -
                                           flick->height()));
      QTest::qWait(80);
    }
    click("importArtwork");
    auto* dialog = window->findChild<QObject*>("artworkOpen");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    dialog->setProperty("selectedFile", QUrl::fromLocalFile(svg.fileName()));
    QVERIFY(QMetaObject::invokeMethod(dialog, "accepted"));
    QMetaObject::invokeMethod(dialog, "close");
    QTRY_COMPARE(part.layers().size(), 2);
    const auto rows = part.features();
    QVERIFY(rows.size() >= 4);
    QCOMPARE(rows.back().toMap().value("kind").toString(),
             QStringLiteral("sketch"));
  }

  void image_trace_dialog_imports_multiple_regions() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(part.import_script_body(QStringLiteral("cube([80,60,10]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    QImage image(240, 160, QImage::Format_RGB32);
    image.fill(Qt::white);
    {
      QPainter painter(&image);
      painter.setPen(Qt::NoPen);
      painter.setBrush(Qt::black);
      painter.drawRect(20, 20, 100, 80);
      painter.setBrush(Qt::white);
      painter.drawRect(55, 45, 30, 30);
      painter.setBrush(Qt::black);
      painter.drawRect(150, 30, 60, 90);
    }
    const QString path = dir.filePath("regions.png");
    QVERIFY(image.save(path));
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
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
    auto* trace = item("imageTrace");
    QVERIFY(trace);
    QVERIFY(QMetaObject::invokeMethod(trace, "clicked"));
    QTRY_VERIFY(window->findChild<QObject*>("imageTraceDialog"));
    auto* dialog = window->findChild<QObject*>("imageTraceDialog");
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(window->findChild<QObject*>("imageTraceOpen"));
    auto* file = window->findChild<QObject*>("imageTraceFile");
    auto* apply = window->findChild<QObject*>("imageTraceApply");
    QVERIFY(file && apply);
    file->setProperty("text", path);
    const int before = part.features().size();
    QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
    QTRY_COMPARE(part.features().size(), before + 2);
    QTRY_VERIFY(!dialog->property("visible").toBool());
  }


  void gear_dialog_creates_a_gear() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
    auto* loader = window->findChild<QObject*>("partPane");
    QVERIFY(loader);
    QTRY_VERIFY(qvariant_cast<QObject*>(loader->property("item")) != nullptr);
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
    auto* gear_button = item("gearGenerator");
    QVERIFY(gear_button);
    QVERIFY(QMetaObject::invokeMethod(gear_button, "clicked"));
    auto* dialog = window->findChild<QObject*>("gearDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto* teeth = item("gearTeeth");
    auto* apply = item("gearApply");
    auto* error = item("gearError");
    QVERIFY(teeth && apply && error);
    teeth->setProperty("text", "4");
    QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
    QTRY_VERIFY(dialog->property("visible").toBool());
    QVERIFY(!part.has_extrusion());
    QTRY_VERIFY(!error->property("text").toString().isEmpty());
    teeth->setProperty("text", "18");
    QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
    QTRY_VERIFY(part.has_extrusion());
    QTRY_COMPARE(int(part.features().size()), 8);
    QTRY_VERIFY(!dialog->property("visible").toBool());
    QVERIFY(!part.can_add_gear());
  }

  void offset_dialog_creates_a_new_sketch() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(part.import_script_body(QStringLiteral("cube([100,80,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    sketch.set_snap_enabled(false);
    sketch.set_tool("rectangle");
    for (const auto point : {sketch.screen_of(-40, -30),
                             sketch.screen_of(40, 30)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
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
      const auto point =
          target->mapToScene(QPointF(target->width() / 2, target->height() / 2));
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier, point.toPoint());
      QTest::qWait(80);
    };
    if (auto* flick = item("partToolFlick")) {
      flick->setProperty("contentY",
                         std::max(0.0, flick->property("contentHeight").toDouble() -
                                           flick->height()));
      QTest::qWait(80);
    }
    QTRY_VERIFY(item("offsetSketch"));
    click("offsetSketch");
    auto* dialog = window->findChild<QObject*>("offsetDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto* distance = window->findChild<QObject*>("offsetDistance");
    auto* apply = window->findChild<QObject*>("offsetApply");
    QVERIFY(distance && apply);
    distance->setProperty("text", "0.5");
    const int before = part.features().size();
    click("offsetApply");
    QTRY_COMPARE(part.features().size(), before + 1);
    QTRY_VERIFY(!dialog->property("visible").toBool());
  }

  void parameter_panel_adds_and_removes_values() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    sketch.set_snap_enabled(false);
    sketch.set_tool("rectangle");
    for (const auto point : {sketch.screen_of(10, 10), sketch.screen_of(60, 30)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    auto* export_stl = window->findChild<QObject*>("exportStl");
    auto* export_step = window->findChild<QObject*>("exportStep");
    QVERIFY(export_stl);
    QVERIFY(export_step);
    QVERIFY(export_stl->property("visible").toBool());
    QVERIFY(export_step->property("visible").toBool());
    auto* export_mf = window->findChild<QObject*>("export3mf");
    QVERIFY(export_mf);
    QVERIFY(export_mf->property("visible").toBool());
    auto* pick_plane = window->findChild<QObject*>("pickAnyFace");
    QVERIFY(pick_plane);
    QVERIFY(pick_plane->property("visible").toBool());
    auto* part_script = window->findChild<QObject*>("openScriptPart");
    QVERIFY(part_script);
    QVERIFY(part_script->property("visible").toBool());
    auto* panel = window->findChild<QObject*>("parametersPanel");
    QVERIFY(panel);
    QTRY_VERIFY(panel->property("visible").toBool());
    auto* name = window->findChild<QObject*>("newParameterName");
    auto* expression = window->findChild<QObject*>("newParameterExpression");
    auto* add = window->findChild<QObject*>("addParameter");
    QVERIFY(name);
    QVERIFY(expression);
    QVERIFY(add);
    name->setProperty("text", "h");
    expression->setProperty("text", "10");
    QVERIFY(QMetaObject::invokeMethod(add, "clicked"));
    QTRY_COMPARE(part.parameters().size(), 1);
    QCOMPARE(part.parameters().front().toMap().value("name").toString(),
             QStringLiteral("h"));
    QVERIFY(part.previewing() == false);
    // Editing the row expression keeps the body rebuilt through the controller.
    QVERIFY(part.set_parameter(QStringLiteral("h"), QStringLiteral("20")));
    QVERIFY(part.set_parameter(QStringLiteral("h"), QStringLiteral("1/0")) == false);
    QVERIFY(!part.error().isEmpty());
  }
  void dimension_formula_editor_binds_parameter() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    sketch.set_auto_dimensions(false);
    sketch.set_auto_constraints(false);
    sketch.set_snap_enabled(false);
    sketch.set_tool("rectangle");
    for (const auto point : {sketch.screen_of(10, 10), sketch.screen_of(60, 30)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(10));
    QVERIFY(part.confirm());
    sketchcad::EntityId line = 0;
    for (const auto& [id, entity] : sketch.document().sketch().entities())
      if (std::holds_alternative<sketchcad::SketchLine>(entity) && !line)
        line = id;
    QVERIFY(line);
    const auto dimension =
        sketch.add_dimension(QStringLiteral("length"), line, 0);
    QVERIFY(dimension != 0);
    QVERIFY(part.set_parameter(QStringLiteral("w"), QStringLiteral("50")));
    auto* editor = window->findChild<QObject*>("dimensionEditorPopup");
    QVERIFY(editor);
    QVERIFY(QMetaObject::invokeMethod(
        editor, "edit", Q_ARG(QVariant, QVariant::fromValue<qulonglong>(dimension))));
    QTRY_VERIFY(editor->property("visible").toBool());
    auto* formula = window->findChild<QObject*>("dimensionFormula");
    QVERIFY(formula);
    QVERIFY(formula->property("visible").toBool());
    QVERIFY(formula->property("text").toString().isEmpty());
    editor->setProperty("expression", QStringLiteral("w"));
    QVERIFY(QMetaObject::invokeMethod(editor, "accept"));
    QTRY_VERIFY(!editor->property("visible").toBool());
    const auto constraint = sketch.document().sketch().constraint(dimension);
    QVERIFY(constraint);
    QCOMPARE(QString::fromStdString(constraint->expression), QStringLiteral("w"));
    QVERIFY(part.set_parameter(QStringLiteral("w"), QStringLiteral("120")));
    const auto width = sketchcad::measure(sketch.document().sketch(),
                                          sketchcad::ConstraintKind::kLength,
                                          line);
    QVERIFY(width);
    QVERIFY(std::abs(*width - 120) < 1e-6);
  }
  void any_planar_face_requires_explicit_confirmation() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ScriptController script;
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20, 20, 5]);"), 0));
    const auto before = part.features().size();
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("script", &script);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    auto* loader = window->findChild<QObject*>("partPane");
    QVERIFY(loader);
    QTRY_VERIFY(qvariant_cast<QObject*>(loader->property("item")) != nullptr);
    auto* pane = qvariant_cast<QObject*>(loader->property("item"));
    QVERIFY(pane);
    const auto find_visual = [&](const QString& name) -> QQuickItem* {
      std::function<QQuickItem*(QQuickItem*)> find =
          [&](QQuickItem* parent) -> QQuickItem* {
        if (parent->objectName() == name) return parent;
        for (auto* child : parent->childItems())
          if (auto* found = find(child)) return found;
        return nullptr;
      };
      return find(window->contentItem());
    };
    // The six bounding-box planes are gone; the button now picks any planar
    // face, including a non-axis-aligned one.
    QVERIFY(!window->findChild<QObject*>("pickSupportPlane3d"));
    auto* pick_any_face = find_visual(QStringLiteral("pickAnyFace"));
    QVERIFY(pick_any_face);
    QVERIFY(pick_any_face->isVisible());
    QVERIFY(QMetaObject::invokeMethod(pick_any_face, "clicked"));
    QTRY_VERIFY(pane->property("pickingPlane").toBool());
    auto* cad = window->findChild<QObject*>("cadView");
    QVERIFY(cad);
    const QVariantList inclined{10., 10., 5., 0., 0.6, 0.8, 1., 0., 0.};
    QVERIFY(QMetaObject::invokeMethod(cad, "face_picked",
                                      Q_ARG(QVariantList, inclined)));
    QTRY_VERIFY(pane->property("selectedPlane").toList() == inclined);
    QVERIFY(!pane->property("pickingPlane").toBool());
    QCOMPARE(part.features().size(), before);
    auto* confirm = find_visual(QStringLiteral("createPickedPlaneSketch"));
    QVERIFY(confirm);
    QVERIFY(confirm->isVisible());
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/picked_plane.png"));
    auto* cancel = find_visual(QStringLiteral("cancelPickedPlane"));
    QVERIFY(cancel);
    QVERIFY(QMetaObject::invokeMethod(cancel, "clicked"));
    QTRY_VERIFY(pane->property("selectedPlane").isNull());
    QCOMPARE(part.features().size(), before);

    QVERIFY(QMetaObject::invokeMethod(pick_any_face, "clicked"));
    QTRY_VERIFY(pane->property("pickingPlane").toBool());
    QVERIFY(QMetaObject::invokeMethod(cad, "face_picked",
                                      Q_ARG(QVariantList, inclined)));
    QTRY_VERIFY(find_visual(QStringLiteral("createPickedPlaneSketch")));
    QVERIFY(window->property("partMode").toBool());
    auto* confirm_again = find_visual(QStringLiteral("createPickedPlaneSketch"));
    auto* offset = find_visual(QStringLiteral("offsetPlaneDistance"));
    QVERIFY(offset);
    QVERIFY(offset->isVisible());
    offset->setProperty("text", "5");
    QVERIFY(QMetaObject::invokeMethod(confirm_again, "clicked"));
    QTRY_COMPARE(part.features().size(), before + 1);
    QTRY_VERIFY(!window->property("partMode").toBool());
    const auto* added = std::get_if<sketchcad::PartSketch>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(added);
    QVERIFY(added->support.is_fixed());
    QVERIFY(std::abs(added->support.fixed.normal[1] - 0.6) < 1e-9);
    QVERIFY(std::abs(added->support.fixed.normal[2] - 0.8) < 1e-9);
    QVERIFY(std::abs(added->support.fixed.origin[0] - 10.0) < 1e-6);
    QVERIFY(std::abs(added->support.fixed.origin[1] - 13.0) < 1e-6);
    QVERIFY(std::abs(added->support.fixed.origin[2] - 9.0) < 1e-6);

  }

  void picked_face_creates_a_through_hole() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ScriptController script;
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20, 20, 5]);"), 0));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("script", &script);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
    auto* loader = window->findChild<QObject*>("partPane");
    QVERIFY(loader);
    QTRY_VERIFY(qvariant_cast<QObject*>(loader->property("item")) != nullptr);
    auto* pane = qvariant_cast<QObject*>(loader->property("item"));
    QVERIFY(pane);
    const auto find_visual = [&](const QString& name) -> QQuickItem* {
      std::function<QQuickItem*(QQuickItem*)> find =
          [&](QQuickItem* parent) -> QQuickItem* {
        if (parent->objectName() == name) return parent;
        for (auto* child : parent->childItems())
          if (auto* found = find(child)) return found;
        return nullptr;
      };
      return find(window->contentItem());
    };
    auto* pick_face = find_visual(QStringLiteral("pickAnyFace"));
    QVERIFY(pick_face);
    QVERIFY(QMetaObject::invokeMethod(pick_face, "clicked"));
    QTRY_VERIFY(pane->property("pickingPlane").toBool());
    auto* cad = pane->findChild<QObject*>("cadView");
    QVERIFY(cad);
    const QVariantList top{10., 10., 5., 0., 0., 1., 1., 0., 0.};
    QVERIFY(QMetaObject::invokeMethod(cad, "face_picked",
                                      Q_ARG(QVariantList, top)));
    QTRY_VERIFY(pane->property("selectedPlane").toList() == top);
    const int before = part.features().size();
    const double before_volume = part.volume();
    auto* hole_button = find_visual(QStringLiteral("pickedPlaneHole"));
    QVERIFY(hole_button);
    QVERIFY(QMetaObject::invokeMethod(hole_button, "clicked"));
    auto* dialog = window->findChild<QObject*>("holeDialog");
    QVERIFY(dialog);
    QTRY_VERIFY(dialog->property("visible").toBool());
    auto* diameter = find_visual(QStringLiteral("holeDiameter"));
    QVERIFY(diameter);
    diameter->setProperty("text", "6");
    auto* apply = find_visual(QStringLiteral("holeApply"));
    QVERIFY(apply);
    QVERIFY(QMetaObject::invokeMethod(apply, "clicked"));
    QTRY_COMPARE(part.features().size(), before + 2);
    QTRY_VERIFY(part.volume() < before_volume - 1.0);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - before_volume) < 1e-4);
    QCOMPARE(part.features().size(), before);
    QVERIFY(sketch.redo());
    QVERIFY(part.volume() < before_volume - 1.0);
  }

  void body_array_dialogs_create_pattern_and_mirror() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ScriptController script;
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_body(
        QStringLiteral("translate([20,0,0]) cube([10,10,10]);"), 0));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("script", &script);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
    auto* loader = window->findChild<QObject*>("partPane");
    QVERIFY(loader);
    QTRY_VERIFY(qvariant_cast<QObject*>(loader->property("item")) != nullptr);
    auto* pane = qvariant_cast<QObject*>(loader->property("item"));
    QVERIFY(pane);
    const auto find_visual = [&](const QString& name) -> QQuickItem* {
      std::function<QQuickItem*(QQuickItem*)> find =
          [&](QQuickItem* parent) -> QQuickItem* {
        if (parent->objectName() == name) return parent;
        for (auto* child : parent->childItems())
          if (auto* found = find(child)) return found;
        return nullptr;
      };
      return find(window->contentItem());
    };
    const int before = part.features().size();
    const double original = part.volume();

    auto* mirror = find_visual(QStringLiteral("beginBodyMirror"));
    QVERIFY(mirror);
    QVERIFY(QMetaObject::invokeMethod(mirror, "clicked"));
    auto* mirror_dialog = window->findChild<QObject*>("bodyMirrorDialog");
    QVERIFY(mirror_dialog);
    QTRY_VERIFY(mirror_dialog->property("visible").toBool());
    auto* mirror_axis = find_visual(QStringLiteral("bodyMirrorAxis"));
    QVERIFY(mirror_axis);
    mirror_axis->setProperty("currentIndex", 0);
    auto* mirror_apply = find_visual(QStringLiteral("bodyMirrorApply"));
    QVERIFY(mirror_apply);
    QVERIFY(QMetaObject::invokeMethod(mirror_apply, "clicked"));
    QTRY_COMPARE(part.features().size(), before + 1);
    QTRY_VERIFY(part.volume() > original);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - original) < 1e-4);

    auto* pattern = find_visual(QStringLiteral("beginBodyPattern"));
    QVERIFY(pattern);
    QVERIFY(QMetaObject::invokeMethod(pattern, "clicked"));
    auto* pattern_dialog = window->findChild<QObject*>("bodyPatternDialog");
    QVERIFY(pattern_dialog);
    QTRY_VERIFY(pattern_dialog->property("visible").toBool());
    for (const auto& entry : {std::pair<const char*, const char*>{
             "bodyPatternCountX", "2"},
                              {"bodyPatternCountY", "2"},
                              {"bodyPatternStepX", "20"},
                              {"bodyPatternStepY", "20"}}) {
      auto* field = find_visual(QString::fromLatin1(entry.first));
      QVERIFY(field);
      field->setProperty("text", entry.second);
    }
    auto* pattern_apply = find_visual(QStringLiteral("bodyPatternApply"));
    QVERIFY(pattern_apply);
    QVERIFY(QMetaObject::invokeMethod(pattern_apply, "clicked"));
    QTRY_COMPARE(part.features().size(), before + 1);
    QTRY_VERIFY(std::abs(part.volume() - 4000.0) < 1e-2);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - original) < 1e-4);
  }

  void feature_reorder_buttons_move_selected_operation() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ScriptController script;
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    QVERIFY(part.add_fixed_plane_sketch(
        QVariantList{10., 10., 20., 0., 0., 1., 1., 0., 0.}));
    QVERIFY(part.add_shell(2, 0, QString()));
    const auto initial = part.features();
    QCOMPARE(initial.size(), 3);
    const QString script_id = initial[0].toMap().value("id").toString();
    const QString sketch_id = initial[1].toMap().value("id").toString();
    const QString shell_id = initial[2].toMap().value("id").toString();
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("script", &script);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
    auto* loader = window->findChild<QObject*>("partPane");
    QVERIFY(loader);
    QTRY_VERIFY(qvariant_cast<QObject*>(loader->property("item")) != nullptr);
    auto* pane = qvariant_cast<QObject*>(loader->property("item"));
    QVERIFY(pane);
    const auto find_visual = [&](const QString& name) -> QQuickItem* {
      std::function<QQuickItem*(QQuickItem*)> find =
          [&](QQuickItem* parent) -> QQuickItem* {
        if (parent->objectName() == name) return parent;
        for (auto* child : parent->childItems())
          if (auto* found = find(child)) return found;
        return nullptr;
      };
      return find(window->contentItem());
    };
    auto* up = find_visual(QStringLiteral("featureMoveUp"));
    auto* down = find_visual(QStringLiteral("featureMoveDown"));
    QVERIFY(up);
    QVERIFY(down);
    pane->setProperty("selectedId", sketch_id);
    QTRY_VERIFY(down->isEnabled());
    QVERIFY(QMetaObject::invokeMethod(down, "clicked"));
    QTRY_COMPARE(part.features()[1].toMap().value("id").toString(), shell_id);
    QCOMPARE(part.features()[2].toMap().value("id").toString(), sketch_id);
    QVERIFY(sketch.undo());
    QCOMPARE(part.features()[1].toMap().value("id").toString(), sketch_id);
    pane->setProperty("selectedId", script_id);
    QTRY_VERIFY(!up->isEnabled());
    pane->setProperty("selectedId", shell_id);
    QTRY_VERIFY(!down->isEnabled());
  }

  void picked_faces_create_a_midplane_sketch() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ScriptController script;
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("script", &script);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
    auto* loader = window->findChild<QObject*>("partPane");
    QVERIFY(loader);
    QTRY_VERIFY(qvariant_cast<QObject*>(loader->property("item")) != nullptr);
    auto* pane = qvariant_cast<QObject*>(loader->property("item"));
    QVERIFY(pane);
    const auto find_visual = [&](const QString& name) -> QQuickItem* {
      std::function<QQuickItem*(QQuickItem*)> find =
          [&](QQuickItem* parent) -> QQuickItem* {
        if (parent->objectName() == name) return parent;
        for (auto* child : parent->childItems())
          if (auto* found = find(child)) return found;
        return nullptr;
      };
      return find(window->contentItem());
    };
    const int before = part.features().size();
    auto* pick_face = find_visual(QStringLiteral("pickAnyFace"));
    QVERIFY(pick_face);
    QVERIFY(QMetaObject::invokeMethod(pick_face, "clicked"));
    QTRY_VERIFY(pane->property("pickingPlane").toBool());
    auto* cad = pane->findChild<QObject*>("cadView");
    QVERIFY(cad);
    const QVariantList top{10., 10., 20., 0., 0., 1., 1., 0., 0.};
    const QVariantList bottom{10., 10., 0., 0., 0., -1., 1., 0., 0.};
    QVERIFY(QMetaObject::invokeMethod(cad, "face_picked",
                                      Q_ARG(QVariantList, top)));
    QTRY_VERIFY(pane->property("selectedPlane").toList() == top);
    auto* mid_button = find_visual(QStringLiteral("startMidPlanePick"));
    QVERIFY(mid_button);
    QVERIFY(QMetaObject::invokeMethod(mid_button, "clicked"));
    QTRY_VERIFY(pane->property("midPlaneFirst").toList() == top);
    QTRY_VERIFY(pane->property("pickingPlane").toBool());
    QVERIFY(QMetaObject::invokeMethod(cad, "face_picked",
                                      Q_ARG(QVariantList, bottom)));
    QTRY_COMPARE(part.features().size(), before + 1);
    QTRY_VERIFY(!window->property("partMode").toBool());
    const auto* added = std::get_if<sketchcad::PartSketch>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(added);
    QVERIFY(added->support.is_fixed());
    QVERIFY(std::abs(added->support.fixed.origin[2] - 10.0) < 1e-6);
    QVERIFY(std::abs(added->support.fixed.normal[2] - 1.0) < 1e-9);
  }

  void picked_face_sketch_uses_stable_face_support() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ScriptController script;
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("script", &script);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
    auto* loader = window->findChild<QObject*>("partPane");
    QVERIFY(loader);
    QTRY_VERIFY(qvariant_cast<QObject*>(loader->property("item")) != nullptr);
    auto* pane = qvariant_cast<QObject*>(loader->property("item"));
    QVERIFY(pane);
    const auto find_visual = [&](const QString& name) -> QQuickItem* {
      std::function<QQuickItem*(QQuickItem*)> find =
          [&](QQuickItem* parent) -> QQuickItem* {
        if (parent->objectName() == name) return parent;
        for (auto* child : parent->childItems())
          if (auto* found = find(child)) return found;
        return nullptr;
      };
      return find(window->contentItem());
    };
    const int before = part.features().size();
    auto* pick_face = find_visual(QStringLiteral("pickAnyFace"));
    QVERIFY(pick_face);
    QVERIFY(QMetaObject::invokeMethod(pick_face, "clicked"));
    QTRY_VERIFY(pane->property("pickingPlane").toBool());
    auto* cad = pane->findChild<QObject*>("cadView");
    QVERIFY(cad);
    const QVariantList top{10., 10., 20., 0., 0., 1., 1., 0., 0.};
    QVERIFY(QMetaObject::invokeMethod(cad, "face_picked",
                                      Q_ARG(QVariantList, top)));
    QTRY_VERIFY(pane->property("selectedPlane").toList() == top);
    auto* create = find_visual(QStringLiteral("createPickedPlaneSketch"));
    QVERIFY(create);
    QVERIFY(QMetaObject::invokeMethod(create, "clicked"));
    QTRY_COMPARE(part.features().size(), before + 1);
    QTRY_VERIFY(!window->property("partMode").toBool());
    const auto* added = std::get_if<sketchcad::PartSketch>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(added);
    QVERIFY(added->support.is_face());
  }

  void assembly_project_exposes_component_colors() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto write_project = [&](const QString& path,
                                   const sketchcad::PartDefinition& definition) {
      const auto encoded = sketchcad::encode_project(
          sketchcad::ProjectData{sketchcad::Sketch{}, 0, std::nullopt,
                                 definition, 4});
      if (!encoded) return false;
      QFile file(path);
      if (!file.open(QIODevice::WriteOnly)) return false;
      return file.write(encoded->data(), qint64(encoded->size())) ==
             qint64(encoded->size());
    };
    const auto colored_model = [](const char* color) {
      sketchcad::PartDefinition model{
          {{1, sketchcad::PartScriptBody{"cube([10, 10, 10]);", 0}}}};
      model.layers.push_back(sketchcad::PartLayer{"main", color, true, ""});
      return model;
    };
    const QString red_path = dir.filePath(QStringLiteral("red.sketchcad"));
    const QString green_path = dir.filePath(QStringLiteral("green.sketchcad"));
    QVERIFY(write_project(red_path, colored_model("#FF0000FF")));
    QVERIFY(write_project(green_path, colored_model("#00FF00FF")));
    sketchcad::PartDefinition assembly;
    sketchcad::AssemblyModel red;
    red.id = 1;
    red.name = "Red";
    red.path = red_path.toStdString();
    red.translation = {-15, 0, 0};
    assembly.assembly.models.push_back(red);
    sketchcad::AssemblyModel green;
    green.id = 2;
    green.name = "Green";
    green.path = green_path.toStdString();
    green.translation = {15, 0, 0};
    assembly.assembly.models.push_back(green);
    assembly.assembly.next_model_id = 3;
    const QString assembly_path =
        dir.filePath(QStringLiteral("assembly.sketchcad"));
    QVERIFY(write_project(assembly_path, assembly));

    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir recovery_dir;
    auto store = std::make_unique<recovery::Store>(recovery_dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    project.request_open();
    project.accept_file(QUrl::fromLocalFile(assembly_path));
    QTRY_VERIFY(part.assembly_only());
    QTRY_VERIFY(window->property("assemblyMode").toBool());
    QTRY_VERIFY(!part.assembly_loading());
    QTRY_COMPARE(part.assembly_components().size(), 2);
    QTRY_VERIFY(part.assembly_components().at(0).toMap()
                    .value("present").toBool());
    QTRY_VERIFY(part.assembly_components().at(1).toMap()
                    .value("present").toBool());
    const auto rows = part.assembly_components();
    QCOMPARE(QColor(rows.at(0).toMap().value("color").toString()),
             QColor(255, 0, 0));
    QCOMPARE(QColor(rows.at(1).toMap().value("color").toString()),
             QColor(0, 255, 0));
  }

  void settings_dialog_saves_connection_and_secret() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto secret_store = make_memory_secret_store();
    AiSettings settings(secret_store, dir.filePath("ai-settings.ini"));
    AiController ai(part, &settings);
    ScriptController script;
    ProjectSession project(sketch);
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("script", &script);
    engine.rootContext()->setContextProperty("aiSettings", &settings);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    auto* open = window->findChild<QObject*>("openSettings");
    QVERIFY(open);
    QVERIFY(open->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(open, "clicked"));
    auto* settings_dialog = window->findChild<QObject*>("settingsDialog");
    QTRY_VERIFY(settings_dialog);
    QTRY_VERIFY(settings_dialog->property("visible").toBool());
    QTest::qWait(100);
    auto* base_url = window->findChild<QObject*>("settingsBaseUrl");
    auto* model = window->findChild<QObject*>("settingsModel");
    auto* key = window->findChild<QObject*>("settingsApiKey");
    auto* save = window->findChild<QObject*>("settingsSave");
    QVERIFY(base_url && model && key && save);
    auto* operation_status = window->findChild<QObject*>("settingsStatus");
    QVERIFY(operation_status);
    QVERIFY(operation_status->property("text").toString().isEmpty());
    base_url->setProperty("text", "https://gateway.example/v1");
    model->setProperty("text", "model-x");
    key->setProperty("text", "sk-qml-secret");
    QVERIFY(QMetaObject::invokeMethod(save, "clicked"));
    QTRY_VERIFY(settings.has_key());
    QCOMPARE(settings.base_url(), QStringLiteral("https://gateway.example/v1"));
    QCOMPARE(settings.model(), QStringLiteral("model-x"));
    QCOMPARE(key->property("text").toString(), QString());
    QCOMPARE(settings.metaObject()->indexOfProperty("apiKey"), -1);
    QFile settings_file(dir.filePath("ai-settings.ini"));
    QVERIFY(settings_file.open(QIODevice::ReadOnly));
    QVERIFY(!settings_file.readAll().contains("sk-qml-secret"));
    auto* status = window->findChild<QObject*>("settingsKeyStatus");
    QVERIFY(status);
    QTRY_VERIFY(status->property("text").toString().contains(
        QStringLiteral("сохранён")));
    QCOMPARE(operation_status->property("text").toString(),
             QStringLiteral("Адрес и модель сохранены."));
    QVERIFY(status->property("text").toString() !=
            operation_status->property("text").toString());
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/settings_dialog.png"));
    auto* remove = window->findChild<QObject*>("settingsRemoveKey");
    QVERIFY(remove);
    QVERIFY(remove->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(remove, "clicked"));
    QTRY_VERIFY(!settings.has_key());
  }

  void script_dialog_builds_the_layout() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ScriptController script;
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("script", &script);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    auto* open = window->findChild<QObject*>("openScript");
    QVERIFY(open);
    QVERIFY(open->property("visible").toBool());
    QVERIFY(QMetaObject::invokeMethod(open, "clicked"));
    auto* script_dialog = window->findChild<QObject*>("scriptDialog");
    QTRY_VERIFY(script_dialog);
    QTRY_VERIFY(script_dialog->property("visible").toBool());
    QTest::qWait(100);
    auto* code = window->findChild<QObject*>("scriptCode");
    QVERIFY(code);
    code->setProperty("text", QStringLiteral(R"(
width = 10;
cube([width, 10, 10]);
translate([20, 0, 0]) cube([5, 5, 5]);
)"));
    auto* build = window->findChild<QObject*>("buildScript");
    QVERIFY(build);
    QVERIFY(QMetaObject::invokeMethod(build, "clicked"));
    QTRY_COMPARE(script.solids(), 2);
    QVERIFY(std::abs(script.volume() - 1125.0) < 1e-3);
    QTRY_COMPARE(script.parameters().size(), 1);
    const auto find_visual = [&](const QString& name) -> QQuickItem* {
      std::function<QQuickItem*(QQuickItem*)> find =
          [&](QQuickItem* parent) -> QQuickItem* {
        if (parent->objectName() == name) return parent;
        for (auto* child : parent->childItems())
          if (auto* found = find(child)) return found;
        return nullptr;
      };
      return find(window->contentItem());
    };
    QTRY_VERIFY(find_visual(QStringLiteral("scriptParametersPanel")));
    QTRY_VERIFY(find_visual(QStringLiteral("scriptParameter_width")));
    auto* parameter = find_visual(QStringLiteral("scriptParameter_width"));
    QVERIFY(parameter);
    QCOMPARE(parameter->property("text").toString(), QStringLiteral("10"));
    parameter->setProperty("text", "20");
    QVERIFY(QMetaObject::invokeMethod(parameter, "editingFinished"));
    QTRY_VERIFY(std::abs(script.volume() - 2125.0) < 1e-3);
    QVERIFY(code->property("text").toString().contains(
        QStringLiteral("width = 20;")));
    QVERIFY(window->grabWindow().save(
        QCoreApplication::applicationDirPath() + "/script_parameters.png"));
    auto* preview = window->findChild<QObject*>("scriptPreview");
    QVERIFY(preview);
    QVERIFY(preview->property("visible").toBool());
    auto* status = window->findChild<QObject*>("scriptStatus");
    QVERIFY(status);
    QVERIFY(!status->property("text").toString().isEmpty());
    auto* import = window->findChild<QObject*>("importScriptAll");
    QVERIFY(import);
    QVERIFY(import->property("enabled").toBool());
    QVERIFY(QMetaObject::invokeMethod(import, "clicked"));
    QTRY_VERIFY(part.has_body());
    QVERIFY(std::abs(part.volume() - 2125.0) < 1e-3);
  }

  void assembly_project_autostarts_and_imports_models() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto write_project = [&](const QString& path,
                                   const sketchcad::PartDefinition& definition) {
      const auto encoded = sketchcad::encode_project(
          sketchcad::ProjectData{sketchcad::Sketch{}, 0, std::nullopt,
                                 definition, 4});
      if (!encoded) return false;
      QFile file(path);
      if (!file.open(QIODevice::WriteOnly)) return false;
      return file.write(encoded->data(), qint64(encoded->size())) ==
             qint64(encoded->size());
    };
    sketchcad::PartDefinition model_a{
        {{1, sketchcad::PartScriptBody{"cube([10, 10, 10]);", 0}}}};
    sketchcad::PartDefinition model_b = model_a;
    const QString model_a_path = dir.filePath(QStringLiteral("model_a.sketchcad"));
    const QString model_b_path = dir.filePath(QStringLiteral("model_b.sketchcad"));
    QVERIFY(write_project(model_a_path, model_a));
    QVERIFY(write_project(model_b_path, model_b));
    sketchcad::PartDefinition assembly;
    sketchcad::AssemblyModel model;
    model.id = 1;
    model.name = "Model A";
    model.path = model_a_path.toStdString();
    assembly.assembly.models.push_back(model);
    assembly.assembly.next_model_id = 2;
    const QString assembly_path =
        dir.filePath(QStringLiteral("assembly.sketchcad"));
    QVERIFY(write_project(assembly_path, assembly));

    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir recovery_dir;
    auto store = std::make_unique<recovery::Store>(recovery_dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    auto item = [&](const char* name) {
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
    project.request_open();
    project.accept_file(QUrl::fromLocalFile(assembly_path));
    QTRY_VERIFY(part.assembly_only());
    QTRY_VERIFY(window->property("assemblyMode").toBool());
    QVERIFY(part.assembly_mode());
    QTRY_VERIFY(!part.assembly_loading());
    QTRY_VERIFY(item("assemblyImportModel"));
    QTRY_VERIFY(item("assemblyComponents"));
    QVERIFY(!item("mode_part")->isEnabled());
    QVERIFY(!item("mode_drawing")->isEnabled());
    QTRY_COMPARE(part.assembly_components().size(), 1);
    QTRY_VERIFY(part.assembly_components().at(0).toMap()
                    .value("present").toBool());
    const auto first = part.assembly_components().at(0).toMap();
    QCOMPARE(first.value("source").toString(), QStringLiteral("model"));
    QVERIFY(part.import_assembly_model(model_b_path));
    QTRY_COMPARE(part.assembly_components().size(), 2);
  }
  void export_buttons_keep_full_labels() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);
    QVERIFY(part.import_script_all(QStringLiteral("cube([10, 10, 10]);"), 1));
    QCOMPARE(part.bodyCount(), 1);
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    QTest::qWait(100);
    QVERIFY(QMetaObject::invokeMethod(window, "enterPartMode"));
    QTRY_VERIFY(window->property("partMode").toBool());
    QObject* export_stl = nullptr;
    QObject* export_step = nullptr;
    QObject* export_mf = nullptr;
    QObject* export_set = nullptr;
    QTRY_VERIFY((export_stl = window->findChild<QObject*>("exportStl")) != nullptr);
    QTRY_VERIFY((export_step = window->findChild<QObject*>("exportStep")) != nullptr);
    QTRY_VERIFY((export_mf = window->findChild<QObject*>("export3mf")) != nullptr);
    QTRY_VERIFY((export_set = window->findChild<QObject*>("exportStlSet")) != nullptr);
    auto readable = [](QObject* button) {
      QTRY_VERIFY(button->property("visible").toBool());
      QTRY_VERIFY(button->property("width").toDouble() >=
                  button->property("implicitWidth").toDouble());
    };
    readable(export_stl);
    readable(export_step);
    readable(export_mf);
    QTRY_VERIFY(!export_set->property("visible").toBool());
    // With three buttons the 3MF button spans both columns.
    QTRY_VERIFY(export_mf->property("width").toDouble() >
                1.5 * export_stl->property("width").toDouble());
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]);\ntranslate([20, 0, 0]) "
                       "cube([10, 10, 10]);\n"),
        2));
    QTRY_COMPARE(part.bodyCount(), 2);
    readable(export_stl);
    readable(export_step);
    readable(export_mf);
    readable(export_set);
  }
};
QTEST_MAIN(PartWorkflowQmlTest)
#include "part_workflow_qml_test.moc"
