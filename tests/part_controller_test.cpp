#include "part_controller.h"
#include "image_regions.h"

#include <QColor>
#include <algorithm>
#include <QImage>
#include <QPainter>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QFile>
#include <QDir>
#include <QtTest>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

#include <TopExp_Explorer.hxx>

#include "project_file.h"
#include "project_session.h"
#include "sketchcad/constraint.h"
#include "sketchcad/assembly_geometry.h"
#include "sketchcad/part_definition.h"
#include "sketchcad/script_model.h"
#include "sketchcad/script_rebuild.h"
#include "sketchcad/shape_export.h"
#include "sketchcad/sketch_offset.h"
#include "sketchcad/sketch_profile.h"
#include "sketchcad/sketch_view.h"
#include "sketchcad/solver.h"
#include "recovery_coordinator.h"
#include "sketch_controller.h"

namespace {
void rectangle(SketchController& controller) {
  controller.set_snap_enabled(false);
  controller.set_tool("rectangle");
  for (const QPointF p : {controller.screen_of(10, 10), controller.screen_of(60, 30)}) {
    controller.press(p.x(), p.y());
    controller.release(p.x(), p.y());
  }
}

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
}

class PartControllerTest : public QObject {
  Q_OBJECT
 private slots:
  void assembly_places_bodies_and_undoes() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]);\ntranslate([20, 0, 0]) "
                       "cube([10, 10, 10]);\n"),
        2));
    QVERIFY(part.assembly_available());
    QVERIFY(!part.assembly_mode());
    QVERIFY(part.enter_assembly_mode());
    QVERIFY(part.assembly_mode());
    QVariantList components = part.assembly_components();
    QCOMPARE(components.size(), 2);
    const QString body = components.at(0).toMap().value("id").toString();
    QVERIFY(body.startsWith(QStringLiteral("body:")));
    QVERIFY(part.set_assembly_placement(body, 5, 0, 0, 0, 0, 90, true));
    components = part.assembly_components();
    QCOMPARE(components.at(0).toMap().value("translation").toList().at(0).toDouble(), 5.0);
    QCOMPARE(components.at(0).toMap().value("rotation").toList().at(2).toDouble(), 90.0);
    QVERIFY(sketch.undo());
    QVERIFY(part.assembly_mode());
    components = part.assembly_components();
    QCOMPARE(components.at(0).toMap().value("translation").toList().at(0).toDouble(), 0.0);
    QVERIFY(sketch.redo());
    components = part.assembly_components();
    QCOMPARE(components.at(0).toMap().value("translation").toList().at(0).toDouble(), 5.0);
    QVERIFY(part.set_assembly_visibility(body, false));
    components = part.assembly_components();
    QCOMPARE(components.at(0).toMap().value("visible").toBool(), false);
    QVERIFY(part.reset_assembly_placement(body));
    components = part.assembly_components();
    QCOMPARE(components.at(0).toMap().value("translation").toList().at(0).toDouble(), 0.0);
    QCOMPARE(components.at(0).toMap().value("visible").toBool(), true);
    part.leave_assembly_mode();
    QVERIFY(!part.assembly_mode());
  }

  void assembly_imports_stl_shells_and_reports_missing_files() {
    SketchController sketch;
    PartController part(sketch);
    const QString script = QStringLiteral("cube([10, 10, 10]);");
    const auto parsed = sketchcad::parse_script(script.toStdString());
    QVERIFY(std::holds_alternative<sketchcad::ScriptProgram>(parsed));
    const auto built =
        sketchcad::build_script_model(std::get<sketchcad::ScriptProgram>(parsed));
    QVERIFY(std::holds_alternative<sketchcad::ScriptBuild>(built));
    const auto& shape = std::get<sketchcad::ScriptBuild>(built).shape;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("parts.stl");
    QVERIFY(sketchcad::write_stl(shape, path.toStdString()));
    QVERIFY(part.import_script_all(script, 1));
    QVERIFY(part.enter_assembly_mode());
    QVERIFY(part.import_assembly_stl(path));
    QVERIFY(part.assembly_message().isEmpty());
    QVariantList components = part.assembly_components();
    QCOMPARE(components.size(), 2);
    const QString mesh = components.at(1).toMap().value("id").toString();
    QVERIFY(mesh.startsWith(QStringLiteral("mesh:")));
    QVERIFY(components.at(1).toMap().value("present").toBool());
    QVERIFY(part.set_assembly_placement(mesh, 0, 0, 30, 0, 0, 0, true));
    QVERIFY(part.set_assembly_visibility(mesh, false));
    components = part.assembly_components();
    QCOMPARE(components.at(1).toMap().value("visible").toBool(), false);
    QVERIFY(part.import_assembly_stl(path));
    QCOMPARE(part.assembly_components().size(), 3);
    QVERIFY(!part.import_assembly_stl(dir.filePath("missing.stl")));
    QVERIFY(!part.assembly_message().isEmpty());
    // A deleted source is diagnosed on the next assembly entry, but the
    // component stays in the list.
    const QString second = part.assembly_components().at(2).toMap().value("id").toString();
    QVERIFY(part.set_assembly_placement(second, 0, 0, 0, 0, 0, 0, true));
    QVERIFY(QFile::remove(path));
    part.leave_assembly_mode();
    QVERIFY(part.enter_assembly_mode());
    components = part.assembly_components();
    bool found_missing = false;
    for (const auto& row : components) {
      const auto map = row.toMap();
      if (map.value("source").toString() == QStringLiteral("mesh") &&
          !map.value("present").toBool()) {
        found_missing = true;
        QVERIFY(!map.value("message").toString().isEmpty());
      }
    }
    QVERIFY(found_missing);
  }

  void assembly_survives_save_and_reopen() {
    SketchController sketch;
    PartController part(sketch);
    ProjectSession session(sketch);
    const QString script = QStringLiteral(
        "cube([10, 10, 10]);\ntranslate([20, 0, 0]) cube([10, 10, 10]);\n");
    const auto parsed = sketchcad::parse_script(script.toStdString());
    QVERIFY(std::holds_alternative<sketchcad::ScriptProgram>(parsed));
    const auto built =
        sketchcad::build_script_model(std::get<sketchcad::ScriptProgram>(parsed));
    QVERIFY(std::holds_alternative<sketchcad::ScriptBuild>(built));
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString stl = dir.filePath("two-parts.stl");
    QVERIFY(sketchcad::write_stl(std::get<sketchcad::ScriptBuild>(built).shape,
                                 stl.toStdString()));
    QVERIFY(part.import_script_all(script, 2));
    QVERIFY(part.enter_assembly_mode());
    const QString body = part.assembly_components().at(0).toMap().value("id").toString();
    QVERIFY(part.set_assembly_placement(body, 5, 0, 0, 0, 0, 90, false));
    QVERIFY(part.import_assembly_stl(stl));
    QVariantList components = part.assembly_components();
    QCOMPARE(components.size(), 4);
    const QString mesh = components.at(2).toMap().value("id").toString();
    QVERIFY(mesh.startsWith(QStringLiteral("mesh:")));
    QVERIFY(part.set_assembly_placement(mesh, 0, 0, 42, 0, 0, 0, true));
    QVERIFY(part.add_assembly_constraint(QStringLiteral("fixed"), body,
                                         QString(), QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    const auto url = QUrl::fromLocalFile(dir.filePath("assembly.sketchcad"));
    session.request_save_as();
    session.accept_file(url);
    QVERIFY(!session.dirty());

    SketchController reopened;
    PartController reopened_part(reopened);
    ProjectSession reopened_session(reopened);
    reopened_session.request_open();
    reopened_session.accept_file(url);
    QVERIFY(reopened_part.assembly_available());
    QVERIFY(reopened_part.enter_assembly_mode());
    components = reopened_part.assembly_components();
    QCOMPARE(components.size(), 4);
    QCOMPARE(reopened_part.assembly_constraints().size(), 1);
    QVERIFY(reopened_part.assembly_constraints().at(0).toMap()
                .value("text").toString().contains(QStringLiteral("Фиксация")));
    const auto body_row = components.at(0).toMap();
    QCOMPARE(body_row.value("id").toString(), body);
    QCOMPARE(body_row.value("translation").toList().at(0).toDouble(), 5.0);
    QCOMPARE(body_row.value("rotation").toList().at(2).toDouble(), 90.0);
    QCOMPARE(body_row.value("visible").toBool(), false);
    bool found_mesh = false;
    for (const auto& row : components) {
      const auto map = row.toMap();
      if (map.value("id").toString() != mesh) continue;
      found_mesh = true;
      QCOMPARE(map.value("translation").toList().at(2).toDouble(), 42.0);
      QVERIFY(map.value("present").toBool());
    }
    QVERIFY(found_mesh);
  }

  void assembly_loads_separate_models_and_keeps_paths() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto write_model = [&](const QString& path, const char* script) {
      sketchcad::PartDefinition model{
          {{1, sketchcad::PartScriptBody{script, 0}}}};
      return !project_file::write(
          QUrl::fromLocalFile(path),
          sketchcad::ProjectData{sketchcad::Sketch{}, 0, std::nullopt,
                                 model, 4});
    };
    const QString model_a = dir.filePath(QStringLiteral("model_a.sketchcad"));
    const QString model_b = dir.filePath(QStringLiteral("model_b.sketchcad"));
    QVERIFY(write_model(model_a, "cube([10, 10, 10]);"));
    QVERIFY(write_model(model_b, "cube([10, 10, 10]);"));

    sketchcad::PartDefinition assembly;
    sketchcad::AssemblyModel first;
    first.id = 1;
    first.name = "Model A";
    first.path = "model_a.sketchcad";
    assembly.assembly.models.push_back(first);
    assembly.assembly.next_model_id = 2;
    const QUrl assembly_url =
        QUrl::fromLocalFile(dir.filePath(QStringLiteral("assembly.sketchcad")));
    QVERIFY(!project_file::write(
        assembly_url,
        sketchcad::ProjectData{sketchcad::Sketch{}, 0, std::nullopt,
                               assembly, 4}));

    SketchController sketch;
    PartController part(sketch);
    ProjectSession session(sketch);
    part.set_project_directory(dir.path());
    session.request_open();
    session.accept_file(assembly_url);
    QVERIFY(part.assembly_available());
    QVERIFY(part.assembly_only());
    QVERIFY(part.enter_assembly_mode());
    QVERIFY(part.assembly_loading());
    QVariantList components = part.assembly_components();
    QCOMPARE(components.size(), 1);
    auto first_row = components.at(0).toMap();
    QCOMPARE(first_row.value("source").toString(), QStringLiteral("model"));
    QVERIFY(first_row.value("id").toString().startsWith(
        QStringLiteral("model:")));
    QVERIFY(!first_row.value("present").toBool());
    QTRY_VERIFY(!part.assembly_loading());
    components = part.assembly_components();
    first_row = components.at(0).toMap();
    QVERIFY(first_row.value("present").toBool());
    const QString first_key = first_row.value("id").toString();

    QVERIFY(part.import_assembly_model(model_b));
    QVERIFY(part.assembly_message().isEmpty());
    components = part.assembly_components();
    QCOMPARE(components.size(), 2);
    const QString second_key =
        components.at(1).toMap().value("id").toString();
    QVERIFY(second_key.startsWith(QStringLiteral("model:")));
    QVERIFY(components.at(1).toMap().value("present").toBool());

    QVERIFY(part.set_assembly_placement(first_key, 0, 0, 0, 0, 0, 0, true));
    QVERIFY(part.set_assembly_placement(second_key, 5, 0, 0, 0, 0, 0, true));
    QVERIFY(!part.assembly_conflicts().isEmpty());
    QVERIFY(part.assembly_conflicts().first().contains(QStringLiteral("мм³")));
    QVERIFY(part.set_assembly_placement(second_key, 20, 0, 0, 0, 0, 0, true));
    QVERIFY(part.assembly_conflicts().isEmpty());

    QVERIFY(part.add_assembly_constraint(
        QStringLiteral("fixed"), first_key, QString(), QStringLiteral("z"),
        QStringLiteral("z"), 0));
    QVERIFY(part.add_assembly_constraint(
        QStringLiteral("distance"), first_key, second_key, QString(),
        QString(), 20));
    QCOMPARE(part.assembly_constraints().size(), 2);

    const QUrl saved_url =
        QUrl::fromLocalFile(dir.filePath(QStringLiteral("assembly_saved.sketchcad")));
    session.request_save_as();
    session.accept_file(saved_url);
    QVERIFY(!session.dirty());

    SketchController reopened;
    PartController reopened_part(reopened);
    ProjectSession reopened_session(reopened);
    reopened_part.set_project_directory(dir.path());
    reopened_session.request_open();
    reopened_session.accept_file(saved_url);
    QVERIFY(reopened_part.assembly_available());
    QVERIFY(reopened_part.assembly_only());
    QVERIFY(reopened_part.enter_assembly_mode());
    QTRY_VERIFY(!reopened_part.assembly_loading());
    components = reopened_part.assembly_components();
    QCOMPARE(components.size(), 2);
    QCOMPARE(reopened_part.assembly_constraints().size(), 2);
    bool found_second = false;
    for (const auto& row : components) {
      const auto map = row.toMap();
      if (map.value("id").toString() != second_key) continue;
      found_second = true;
      QCOMPARE(map.value("translation").toList().at(0).toDouble(), 20.0);
      QVERIFY(map.value("present").toBool());
    }
    QVERIFY(found_second);

    QVERIFY(QFile::remove(model_b));
    reopened_part.leave_assembly_mode();
    QVERIFY(reopened_part.enter_assembly_mode());
    QTRY_VERIFY(!reopened_part.assembly_loading());
    components = reopened_part.assembly_components();
    bool found_missing = false;
    for (const auto& row : components) {
      const auto map = row.toMap();
      if (map.value("id").toString() != second_key) continue;
      found_missing = true;
      QVERIFY(!map.value("present").toBool());
      QVERIFY(!map.value("message").toString().isEmpty());
    }
    QVERIFY(found_missing);
  }

  void assembly_constraints_solve_report_dof_and_undo() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]);\ntranslate([20, 0, 0]) "
                       "cube([10, 10, 10]);\n"),
        2));
    QVERIFY(part.enter_assembly_mode());
    const QString first = part.assembly_components().at(0).toMap()
                              .value("id").toString();
    const QString second = part.assembly_components().at(1).toMap()
                               .value("id").toString();
    QVERIFY(part.add_assembly_constraint(QStringLiteral("fixed"), first,
                                         QString(), QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    QCOMPARE(part.assembly_dof(), 6);
    QVERIFY(part.assembly_status().contains(QStringLiteral("DOF 6")));
    QVERIFY(!part.set_assembly_placement(first, 5, 0, 0, 0, 0, 0, true));
    QVERIFY(!part.assembly_message().isEmpty());
    QVERIFY(part.add_assembly_constraint(QStringLiteral("coincident"), first,
                                         second, QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    QCOMPARE(part.assembly_dof(), 3);
    QVERIFY(part.assembly_status().contains(QStringLiteral("DOF 3")));
    auto components = part.assembly_components();
    QCOMPARE(components.at(1).toMap().value("translation").toList().at(0)
                 .toDouble(), -20.0);
    QCOMPARE(part.assembly_constraints().size(), 2);
    QVERIFY(sketch.undo());
    QCOMPARE(part.assembly_constraints().size(), 1);
    components = part.assembly_components();
    QCOMPARE(components.at(1).toMap().value("translation").toList().at(0)
                 .toDouble(), 0.0);
    QCOMPARE(part.assembly_dof(), 6);
    QVERIFY(sketch.redo());
    components = part.assembly_components();
    QCOMPARE(components.at(1).toMap().value("translation").toList().at(0)
                 .toDouble(), -20.0);
    QCOMPARE(part.assembly_dof(), 3);
    QVERIFY(part.add_assembly_constraint(QStringLiteral("coincident"), first,
                                         second, QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    QVERIFY(part.assembly_status().contains(QStringLiteral("Избыточно")));
    QCOMPARE(part.assembly_dof(), 3);
    QVERIFY(part.assembly_constraints().at(2).toMap().value("dependent").toBool());
    const QString redundant =
        part.assembly_constraints().at(2).toMap().value("id").toString();
    QVERIFY(part.remove_assembly_constraint(redundant));
    QVERIFY(part.assembly_status().contains(QStringLiteral("DOF 3")));
    QCOMPARE(part.assembly_constraints().size(), 2);
  }

  void assembly_constraints_apply_to_imported_stl() {
    SketchController sketch;
    PartController part(sketch);
    const QString part_script = QStringLiteral("cube([10, 10, 10]);");
    const QString stl_script =
        QStringLiteral("translate([30, 0, 0]) cube([10, 10, 10]);");
    const auto parsed = sketchcad::parse_script(stl_script.toStdString());
    QVERIFY(std::holds_alternative<sketchcad::ScriptProgram>(parsed));
    const auto built =
        sketchcad::build_script_model(std::get<sketchcad::ScriptProgram>(parsed));
    QVERIFY(std::holds_alternative<sketchcad::ScriptBuild>(built));
    QTemporaryDir dir;
    const QString path = dir.filePath("offset.stl");
    QVERIFY(sketchcad::write_stl(std::get<sketchcad::ScriptBuild>(built).shape,
                                 path.toStdString()));
    QVERIFY(part.import_script_all(part_script, 1));
    QVERIFY(part.enter_assembly_mode());
    QVERIFY(part.import_assembly_stl(path));
    QVariantList components = part.assembly_components();
    QCOMPARE(components.size(), 2);
    const QString body = components.at(0).toMap().value("id").toString();
    const QString mesh = components.at(1).toMap().value("id").toString();
    QVERIFY(mesh.startsWith(QStringLiteral("mesh:")));
    QVERIFY(part.add_assembly_constraint(QStringLiteral("fixed"), body,
                                         QString(), QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    QVERIFY(part.add_assembly_constraint(QStringLiteral("coincident"), body,
                                         mesh, QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    components = part.assembly_components();
    QCOMPARE(components.at(1).toMap().value("translation").toList().at(0)
                 .toDouble(), -30.0);
    QCOMPARE(part.assembly_dof(), 3);
    QVERIFY(!part.assembly_status().contains(QStringLiteral("Конфликт")));
  }

  void assembly_constraints_keep_manual_moves_within_the_links() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]);\ntranslate([20, 0, 0]) "
                       "cube([10, 10, 10]);\n"),
        2));
    QVERIFY(part.enter_assembly_mode());
    const QString first = part.assembly_components().at(0).toMap()
                              .value("id").toString();
    const QString second = part.assembly_components().at(1).toMap()
                               .value("id").toString();
    QVERIFY(part.add_assembly_constraint(QStringLiteral("fixed"), first,
                                         QString(), QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    QVERIFY(part.add_assembly_constraint(QStringLiteral("coincident"), first,
                                         second, QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    QCOMPARE(part.assembly_dof(), 3);
    QVERIFY(part.set_assembly_placement(second, 50, 0, 0, 0, 0, 0, true));
    auto components = part.assembly_components();
    QCOMPARE(components.at(1).toMap().value("translation").toList().at(0)
                 .toDouble(), -20.0);
    QVERIFY(!part.assembly_status().contains(QStringLiteral("Конфликт")));
    QCOMPARE(part.assembly_dof(), 3);
    QCOMPARE(part.assembly_constraints().size(), 2);
  }

  void assembly_constraints_diagnose_conflicts_without_moving_fixed() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]);\ntranslate([20, 0, 0]) "
                       "cube([10, 10, 10]);\n"),
        2));
    QVERIFY(part.enter_assembly_mode());
    const QString first = part.assembly_components().at(0).toMap()
                              .value("id").toString();
    const QString second = part.assembly_components().at(1).toMap()
                               .value("id").toString();
    QVERIFY(part.add_assembly_constraint(QStringLiteral("fixed"), first,
                                         QString(), QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    QVERIFY(part.add_assembly_constraint(QStringLiteral("fixed"), second,
                                         QString(), QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    QVERIFY(part.add_assembly_constraint(QStringLiteral("coincident"), first,
                                         second, QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    QVERIFY(part.assembly_status().contains(QStringLiteral("Конфликт")));
    QCOMPARE(part.assembly_dof(), 0);
    auto components = part.assembly_components();
    QCOMPARE(components.at(0).toMap().value("translation").toList().at(0)
                 .toDouble(), 0.0);
    QCOMPARE(components.at(1).toMap().value("translation").toList().at(0)
                 .toDouble(), 0.0);
    QVERIFY(part.assembly_constraints().at(2).toMap().value("conflicting").toBool());
    const QString conflicting =
        part.assembly_constraints().at(2).toMap().value("id").toString();
    QVERIFY(part.remove_assembly_constraint(conflicting));
    QVERIFY(!part.assembly_status().contains(QStringLiteral("Конфликт")));
    QCOMPARE(part.assembly_dof(), 0);
    QVERIFY(sketch.undo());
    QVERIFY(part.assembly_status().contains(QStringLiteral("Конфликт")));
  }

  void assembly_reports_gross_aabb_overlaps() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]);\ntranslate([20, 0, 0]) "
                       "cube([10, 10, 10]);\n"),
        2));
    QVERIFY(part.enter_assembly_mode());
    QVERIFY(part.assembly_conflicts().isEmpty());
    const QString first = part.assembly_components().at(0).toMap()
                              .value("id").toString();
    QVERIFY(part.set_assembly_placement(first, 25, 0, 0, 0, 0, 0, true));
    QVERIFY(!part.assembly_conflicts().isEmpty());
    QVERIFY(part.assembly_conflicts().first().contains(QStringLiteral("мм³")));
    QVERIFY(sketch.undo());
    QVERIFY(part.assembly_conflicts().isEmpty());
  }

  void assembly_reference_constraint_moves_bodies() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10,10,10]);\ntranslate([20,0,0]) "
                       "cube([10,10,10]);"),
        2));
    QVERIFY(part.enter_assembly_mode());
    const QString first = part.assembly_components().at(0).toMap()
                              .value("id").toString();
    const QString second = part.assembly_components().at(1).toMap()
                               .value("id").toString();
    QVERIFY(part.add_assembly_constraint(QStringLiteral("fixed"), first,
                                         QString(), QStringLiteral("z"),
                                         QStringLiteral("z"), 0));
    const QVariantList first_reference{
        QStringLiteral("plane"), 0.0, 5.0, 5.0, -1.0, 0.0, 0.0};
    const QVariantList second_reference{
        QStringLiteral("plane"), 20.0, 5.0, 5.0, -1.0, 0.0, 0.0};
    QVERIFY2(part.add_assembly_reference_constraint(
                 QStringLiteral("coincident"), first, second, first_reference,
                 second_reference),
             qPrintable(part.assembly_message()));
    QCOMPARE(part.assembly_constraints().size(), 2);
    QVERIFY(part.assembly_constraints().back().toMap().value("text").toString()
                .contains(QStringLiteral("Совпадение граней")));
    QVariantMap moved;
    for (const auto& row : part.assembly_components())
      if (row.toMap().value("id").toString() == second) moved = row.toMap();
    QVERIFY(!moved.isEmpty());
    QVERIFY(std::abs(moved.value("translation").toList().at(0).toDouble() +
                     20.0) < 1e-5);
    const QVariantList mismatched{
        QStringLiteral("plane"), 0.0, 0.0, 0.0, 0.0, 0.0, 1.0};
    QVERIFY(!part.add_assembly_reference_constraint(
        QStringLiteral("coaxial"), first, second, mismatched,
        second_reference));
    QVERIFY(sketch.undo());
    QCOMPARE(part.assembly_constraints().size(), 1);
    QVERIFY(sketch.redo());
    QCOMPARE(part.assembly_constraints().size(), 2);
  }

  void assembly_localizes_world_reference_to_body() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10,10,10]);\ntranslate([20,0,0]) "
                       "cube([10,10,10]);"),
        2));
    QVERIFY(part.enter_assembly_mode());
    const QString first = part.assembly_components().at(0).toMap()
                              .value("id").toString();
    const QVariantList identity{
        QStringLiteral("point"), 0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    auto local = part.localize_assembly_reference(first, identity);
    QCOMPARE(local.size(), 7);
    QCOMPARE(local.at(0).toString(), QStringLiteral("point"));
    QCOMPARE(local.at(1).toDouble(), 0.0);
    QVERIFY(part.set_assembly_placement(first, 20, 0, 0, 0, 0, 0, true));
    const QVariantList translated{
        QStringLiteral("point"), 20.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    local = part.localize_assembly_reference(first, translated);
    QCOMPARE(local.size(), 7);
    QVERIFY(std::abs(local.at(1).toDouble()) < 1e-5);
    QVERIFY(part.set_assembly_placement(first, 0, 0, 0, 0, 0, 90, true));
    const QVariantList plane{
        QStringLiteral("plane"), 10.0, 10.0, 5.0, 0.0, 1.0, 0.0};
    local = part.localize_assembly_reference(first, plane);
    QCOMPARE(local.size(), 7);
    QCOMPARE(local.at(0).toString(), QStringLiteral("plane"));
    QVERIFY(std::abs(local.at(4).toDouble() - 1.0) < 1e-5);
    QVERIFY(std::abs(local.at(5).toDouble()) < 1e-5);
    const QVariantList outside{
        QStringLiteral("point"), 200.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    QVERIFY(part.localize_assembly_reference(first, outside).isEmpty());
  }

  void assembly_reference_loss_is_diagnosed() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10,10,10]);\ntranslate([20,0,0]) "
                       "cube([10,10,10]);"),
        2));
    QVERIFY(part.enter_assembly_mode());
    const QString first = part.assembly_components().at(0).toMap()
                              .value("id").toString();
    const QString second = part.assembly_components().at(1).toMap()
                               .value("id").toString();
    const QVariantList fake_first{
        QStringLiteral("point"), 1.0, 1.0, 1.0, 0.0, 0.0, 0.0};
    const QVariantList fake_second{
        QStringLiteral("point"), 21.0, 1.0, 1.0, 0.0, 0.0, 0.0};
    QVERIFY(part.add_assembly_reference_constraint(
        QStringLiteral("coincident"), first, second, fake_first, fake_second));
    QVERIFY2(part.assembly_message().contains(
                 QStringLiteral("Геометрическая ссылка потеряна")),
             qPrintable(part.assembly_message()));
  }

  void assembly_exact_interference_skips_hollow_gap() {
    SketchController sketch;
    PartController part(sketch);
    const QString script = QStringLiteral(
        "difference() { cube([20,20,20]); translate([5,5,-5]) "
        "cube([10,10,30]); }\ntranslate([6,6,0]) cube([8,8,20]);");
    QVERIFY(part.import_script_all(script, 2));
    QVERIFY(part.enter_assembly_mode());
    QCOMPARE(part.assembly_components().size(), 2);
    QVERIFY(part.assembly_conflicts().isEmpty());
    const QString second = part.assembly_components().at(1).toMap()
                               .value("id").toString();
    QVERIFY(part.set_assembly_placement(second, 2, 0, 0, 0, 0, 0, true));
    QVERIFY(!part.assembly_conflicts().isEmpty());
    QVERIFY(part.assembly_conflicts().first().contains(QStringLiteral("мм³")));
  }

  void assembly_marks_stl_overlap_as_approximate() {
    SketchController sketch;
    PartController part(sketch);
    const QString script = QStringLiteral("cube([10, 10, 10]);");
    const auto parsed = sketchcad::parse_script(script.toStdString());
    QVERIFY(std::holds_alternative<sketchcad::ScriptProgram>(parsed));
    const auto built =
        sketchcad::build_script_model(std::get<sketchcad::ScriptProgram>(parsed));
    QVERIFY(std::holds_alternative<sketchcad::ScriptBuild>(built));
    const auto& shape = std::get<sketchcad::ScriptBuild>(built).shape;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("parts.stl");
    QVERIFY(sketchcad::write_stl(shape, path.toStdString()));
    QVERIFY(part.import_script_all(script, 1));
    QVERIFY(part.enter_assembly_mode());
    QVERIFY(part.import_assembly_stl(path));
    QCOMPARE(part.assembly_components().size(), 2);
    QVERIFY(!part.assembly_conflicts().isEmpty());
    QVERIFY(part.assembly_conflicts().first().contains(QStringLiteral("AABB")));
    const QString mesh = part.assembly_components().at(1).toMap()
                             .value("id").toString();
    QVERIFY(part.set_assembly_placement(mesh, 20, 0, 0, 0, 0, 0, true));
    QVERIFY(part.assembly_conflicts().isEmpty());
  }

  void assembly_mode_is_native_to_the_current_project() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(!part.assembly_available());
    QVERIFY(!part.enter_assembly_mode());
    QVERIFY(!part.assembly_mode());
  }

  void undo_promotion_save_reopen_retains_feature_watermark() {
    SketchController sketch;
    PartController part(sketch);
    ProjectSession session(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview()); QVERIFY(part.confirm());
    QVERIFY(part.add_top_sketch());
    const auto consumed = part.active_sketch().toULongLong();
    QVERIFY(sketch.undo());
    QVERIFY(!sketch.document().part_definition());
    QTemporaryDir dir;
    const auto url = QUrl::fromLocalFile(dir.filePath("undone.sketchcad"));
    session.request_save_as(); session.accept_file(url);
    QVERIFY(!session.dirty());
    SketchController reopened;
    PartController reopened_part(reopened);
    ProjectSession reopened_session(reopened);
    reopened_session.request_open(); reopened_session.accept_file(url);
    QVERIFY(reopened_part.add_top_sketch());
    QVERIFY(reopened_part.active_sketch().toULongLong() > consumed);
  }
  void parameters_rebuild_part_and_reject_invalid_edits() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    QVERIFY(part.set_parameter(QStringLiteral("h"), QStringLiteral("10")));
    QCOMPARE(part.parameters().size(), 1);
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(QStringLiteral("h*2")));
    QVERIFY(part.confirm());
    QVERIFY(std::abs(part.volume() - 1000 * 20) < 1e-4);
    QVERIFY(part.set_parameter(QStringLiteral("h"), QStringLiteral("5")));
    QVERIFY(std::abs(part.volume() - 1000 * 10) < 1e-4);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - 1000 * 20) < 1e-4);
    QVERIFY(!part.set_parameter(QStringLiteral("h"), QStringLiteral("1/0")));
    QVERIFY(!part.error().isEmpty());
    QVERIFY(std::abs(part.volume() - 1000 * 20) < 1e-4);
    QVERIFY(!part.remove_parameter(QStringLiteral("h")));
  }
  void fixed_plane_cut_targets_the_selected_body() {
    SketchController sketch;
    PartController part(sketch);
    const QString script = QStringLiteral(
        "cube([10, 10, 10]);\ntranslate([20, 0, 0]) cube([5, 5, 5]);\n");
    QVERIFY(part.import_script_all(script, 2));
    const auto rows = part.features();
    QCOMPARE(rows.size(), 2);
    const QString first_body = rows[0].toMap().value("id").toString();
    part.select_body(first_body);
    QVERIFY(part.add_fixed_plane_sketch(
        QVariantList{5.0, 5.0, 10.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0}));
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(-2, -2), sketch.screen_of(2, 2)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    const auto top = part.active_sketch();
    QVERIFY(part.begin_cut_depth(top, 2));
    QVERIFY(part.confirm());
    QVERIFY(std::abs(part.volume() - (968.0 + 125.0)) < 1e-2);
  }
  void fixed_plane_cut_defaults_to_the_last_body() {
    SketchController sketch;
    PartController part(sketch);
    const QString script = QStringLiteral(
        "cube([10, 10, 10]);\ntranslate([20, 0, 0]) cube([5, 5, 5]);\n");
    QVERIFY(part.import_script_all(script, 2));
    QVERIFY(part.add_fixed_plane_sketch(
        QVariantList{22.5, 2.5, 5.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0}));
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(-1, -1), sketch.screen_of(1, 1)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    const auto top = part.active_sketch();
    QVERIFY(part.begin_cut_depth(top, 1));
    QVERIFY(part.confirm());
    // The 2D grid snaps the 2x2 sketch to a 4x4 pocket: body 2 loses 16 mm3.
    QVERIFY(std::abs(part.volume() - (1000.0 + 109.0)) < 1e-2);
  }
  void cuts_a_selected_body_in_a_multi_body_part() {
    SketchController sketch;
    PartController part(sketch);
    const QString script = QStringLiteral(
        "cube([10, 10, 10]);\ntranslate([20, 0, 0]) cube([5, 5, 5]);\n");
    QVERIFY(part.import_script_all(script, 2));
    QVERIFY(std::abs(part.volume() - 1125.0) < 1e-3);
    const auto rows = part.features();
    QCOMPARE(rows.size(), 2);
    const QString first_body = rows[0].toMap().value("id").toString();
    QVERIFY(part.add_body_sketch(QStringLiteral("top"), first_body));
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(-2, -2), sketch.screen_of(2, 2)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    const auto top = part.active_sketch();
    QVERIFY(part.begin_cut_depth(top, 2));
    QVERIFY(part.confirm());
    QVERIFY(std::abs(part.volume() - (968.0 + 125.0)) < 1e-2);
    // The first body was consumed by the cut, so it can no longer be used.
    QVERIFY(!part.add_body_sketch(QStringLiteral("top"), first_body));
    QVERIFY(!part.error().isEmpty());
    QVERIFY(sketch.undo());
  }



  void writes_text_on_a_side_face() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([40,40,40]);"), 0));
    const auto before = part.volume();
    QVERIFY2(part.add_parametric_text(QStringLiteral("TEXT"), 6, 1, true,
                                      QStringLiteral("right")),
             qPrintable(part.property("error").toString()));
    QVERIFY(part.volume() > before);
  }

  void draws_the_current_part_with_exact_dimensions() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([80, 60, 20]);"), 0));
    const auto image = part.render_drawing_sheet(800, 600);
    QVERIFY(image.startsWith(QStringLiteral("data:image/png;base64,")));
    bool x = false, y = false, z = false;
    for (const auto& row : part.drawing_dimensions()) {
      const auto map = row.toMap();
      const auto kind = map.value("kind").toString();
      if (kind == "overall_x" && qAbs(map.value("value").toDouble() - 80.0) < 1e-9)
        x = true;
      if (kind == "overall_y" && qAbs(map.value("value").toDouble() - 60.0) < 1e-9)
        y = true;
      if (kind == "overall_z" && qAbs(map.value("value").toDouble() - 20.0) < 1e-9)
        z = true;
    }
    QVERIFY(x && y && z);
  }

  void drawing_lists_geometry_dimensions() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral(
        "difference() {\n"
        "  union() { cube([80, 60, 10]); translate([30,20,10]) cube([20,20,20]); }\n"
        "  translate([40,30,-1]) cylinder(h = 12, d = 10);\n"
        "}\n"),
        0));
    QVERIFY(part.render_drawing_sheet(800, 600).startsWith(
        QStringLiteral("data:image/png;base64,")));
    bool diameter = false;
    bool linear = false;
    for (const auto& row : part.drawing_dimensions()) {
      const auto map = row.toMap();
      if (map.value("kind").toString() == QStringLiteral("diameter") &&
          std::abs(map.value("value").toDouble() - 10.0) < 1e-6)
        diameter = true;
      if (map.value("kind").toString() == QStringLiteral("linear") &&
          map.value("detail").toString().contains(QStringLiteral("view=top")))
        linear = true;
    }
    QVERIFY(diameter);
    QVERIFY(linear);
  }

  void shows_the_top_face_reference_in_the_sketch() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([80,60,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    QVERIFY(sketch.has_support_reference());
    QVERIFY(sketch.support_reference_path().startsWith(QStringLiteral("M ")));
    const auto label = sketch.support_reference_label();
    QVERIFY2(label.contains(QStringLiteral("верхняя грань")),
             qPrintable(label));
    QVERIFY2(label.contains(QStringLiteral("80")), qPrintable(label));
    QVERIFY2(label.contains(QStringLiteral("60")), qPrintable(label));
  }

  void sketch_support_shows_face_holes_as_inner_loops() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral(
        "difference() { cube([40,30,10]); "
        "translate([20,15,-1]) cylinder(h = 12, d = 10); }"),
        0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    QVERIFY(sketch.has_support_reference());
    const QString path = sketch.support_reference_path();
    QVERIFY2(path.count(QStringLiteral("M ")) >= 2,
             qPrintable(path));
    QVERIFY2(sketch.support_reference_label().contains(
                 QStringLiteral("отверсти")),
             qPrintable(sketch.support_reference_label()));
  }

  void fills_a_top_face_with_diamonds_and_cuts_them() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([100,80,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    const auto boundary = part.active_sketch();
    sketch.set_snap_enabled(false);
    sketch.set_tool("rectangle");
    for (const auto point : {sketch.screen_of(-40, -30),
                             sketch.screen_of(40, 30)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    QVERIFY(part.add_diamond_fill_sketch(20, 20, 8, 8, 2));
    const auto fill = part.active_sketch();
    QVERIFY(fill != boundary);
    const auto& definition = *sketch.document().part_definition();
    const auto* fill_sketch =
        std::get_if<sketchcad::PartSketch>(&definition.features.back().operation);
    QVERIFY(fill_sketch);
    const auto profiles = sketchcad::analyze_profiles(fill_sketch->sketch);
    QVERIFY(profiles.ready_for_extrude());
    QCOMPARE(profiles.faces.size(), std::size_t(9));
    const double before = part.volume();
    QVERIFY(part.begin_cut(fill));
    QVERIFY(part.confirm());
    const double expected = 100.0 * 80.0 * 20.0 -
                            9.0 * (8.0 * 8.0 / 2.0) * 20.0;
    QVERIFY2(std::abs(part.volume() - expected) < 10.0,
             qPrintable(QStringLiteral("volume=%1 expected=%2")
                            .arg(part.volume())
                            .arg(expected)));
    QVERIFY(part.volume() < before);
    bool diamond_width = false;
    for (const auto& row : part.drawing_dimensions()) {
      const auto map = row.toMap();
      if (map.value("kind").toString() == "diamond" &&
          map.value("label").toString() == "width" &&
          std::abs(map.value("value").toDouble() - 8.0) < 1e-9) {
        diamond_width = map.value("detail").toString().contains(
            QStringLiteral("count=9"));
      }
    }
    QVERIFY(diamond_width);
  }

  void fills_a_top_face_with_honeycomb_and_cuts_them() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([100,80,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    const auto boundary = part.active_sketch();
    sketch.set_snap_enabled(false);
    sketch.set_tool("rectangle");
    for (const auto point : {sketch.screen_of(-40, -30),
                             sketch.screen_of(40, 30)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    QVERIFY(part.add_honeycomb_fill_sketch(6, 2, 0.5, false));
    const auto fill = part.active_sketch();
    QVERIFY(fill != boundary);
    const auto& definition = *sketch.document().part_definition();
    const auto* fill_sketch =
        std::get_if<sketchcad::PartSketch>(&definition.features.back().operation);
    QVERIFY(fill_sketch);
    const auto profiles = sketchcad::analyze_profiles(fill_sketch->sketch);
    QVERIFY(profiles.ready_for_extrude());
    QCOMPARE(profiles.faces.size(), std::size_t(67));
    const double before = part.volume();
    QVERIFY(part.begin_cut(fill));
    QVERIFY(part.confirm());
    const double hole_area = std::numbers::sqrt3 / 2.0 * 6.0 * 6.0;
    const double expected = 100.0 * 80.0 * 20.0 - 67.0 * hole_area * 20.0;
    QVERIFY2(std::abs(part.volume() - expected) < 50.0,
             qPrintable(QStringLiteral("volume=%1 expected=%2")
                            .arg(part.volume())
                            .arg(expected)));
    QVERIFY(part.volume() < before);
  }

  void imports_custom_font_text_as_a_new_sketch() {
    const QString font = system_ttf_font();
    if (font.isEmpty()) QSKIP("No system TTF font for the custom-font test");
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([60,40,10]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    const auto support = part.active_sketch();
    QVERIFY2(part.add_font_sketch(font, QStringLiteral("A"), 8.0),
             qPrintable(part.error()));
    const auto glyph = part.active_sketch();
    QVERIFY(glyph != support);
    const auto& definition = *sketch.document().part_definition();
    const auto* font_sketch =
        std::get_if<sketchcad::PartSketch>(&definition.features.back().operation);
    QVERIFY(font_sketch);
    const auto profiles = sketchcad::analyze_profiles(font_sketch->sketch);
    QVERIFY(profiles.ready_for_extrude());
    QCOMPARE(profiles.faces.size(), std::size_t(1));
    QCOMPARE(profiles.faces.front().holes.size(), std::size_t(1));
    const auto box = sketchcad::bounds(font_sketch->sketch);
    QVERIFY(box);
    QVERIFY(std::abs((box->max.y - box->min.y) - 8.0) < 1e-6);
  }

  void custom_font_keeps_spline_curves() {
    const QString font = system_ttf_font();
    if (font.isEmpty()) QSKIP("No system TTF font for the custom-font test");
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([60,40,10]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    QVERIFY2(part.add_font_sketch(font, QStringLiteral("O"), 8.0),
             qPrintable(part.error()));
    const auto& definition = *sketch.document().part_definition();
    const auto* font_sketch =
        std::get_if<sketchcad::PartSketch>(&definition.features.back().operation);
    QVERIFY(font_sketch);
    const int splines = static_cast<int>(std::count_if(
        font_sketch->sketch.entities().begin(),
        font_sketch->sketch.entities().end(), [](const auto& entry) {
          return std::get_if<sketchcad::SketchSpline>(&entry.second) != nullptr;
        }));
    QVERIFY(splines > 0);
    const auto profiles = analyze_profiles(font_sketch->sketch);
    QVERIFY(profiles.ready_for_extrude());
    QCOMPARE(profiles.faces.size(), std::size_t(1));
    QCOMPARE(profiles.faces.front().holes.size(), std::size_t(1));
  }

  void imports_custom_font_wordmark_and_debosses_it() {
    const QString font = system_ttf_font();
    if (font.isEmpty()) QSKIP("No system TTF font for the custom-font test");
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([80,60,12]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    QVERIFY2(part.add_font_sketch(font, QStringLiteral("Text"), 8.0),
             qPrintable(part.error()));
    const auto word = part.active_sketch();
    const double before = part.volume();
    QVERIFY2(part.begin_cut_depth(word, 0.5), qPrintable(part.error()));
    QVERIFY(part.confirm());
    QVERIFY(part.volume() < before);
  }

  void rejects_bad_custom_font_imports() {
    const QString font = system_ttf_font();
    if (font.isEmpty()) QSKIP("No system TTF font for the custom-font test");
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([60,40,10]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    const auto before = part.active_sketch();
    QTemporaryDir dir;
    QFile invalid(dir.filePath("not-a-font.ttf"));
    QVERIFY(invalid.open(QIODevice::WriteOnly));
    invalid.write("not a font file");
    invalid.close();
    QVERIFY(!part.add_font_sketch(font, QString(), 8.0));
    QVERIFY(!part.add_font_sketch(font, QStringLiteral("A"), 0.0));
    QVERIFY(!part.add_font_sketch(dir.filePath("missing.ttf"), QStringLiteral("A"), 8.0));
    QVERIFY(!part.add_font_sketch(invalid.fileName(), QStringLiteral("A"), 8.0));
    QCOMPARE(part.active_sketch(), before);
  }

  void imports_colored_svg_as_separate_sketches_and_layers() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([60,40,10]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    const auto before = part.active_sketch();
    QTemporaryDir dir;
    QFile file(dir.filePath("paint.svg"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    file.write(
        "<svg xmlns=\"http://www.w3.org/2000/svg\">\n"
        "<g fill=\"#FF0000\"><path d=\"M -20 -10 L -5 -10 L -5 10 L -20 10 Z\"/></g>\n"
        "<g fill=\"#0000FF\"><path d=\"M 5 -10 L 20 -10 L 20 10 L 5 10 Z\"/></g>\n"
        "</svg>\n");
    file.close();
    const int before_features = part.features().size();
    QVERIFY2(part.import_artwork_regions(before, file.fileName()),
             qPrintable(part.error()));
    QCOMPARE(part.features().size(), before_features + 2);
    QVERIFY(part.active_sketch() != before);
    const auto& definition = *sketch.document().part_definition();
    QVERIFY(definition.features.size() >= 2);
    const auto& second = definition.features[definition.features.size() - 1];
    const auto& first = definition.features[definition.features.size() - 2];
    const auto* first_sketch =
        std::get_if<sketchcad::PartSketch>(&first.operation);
    const auto* second_sketch =
        std::get_if<sketchcad::PartSketch>(&second.operation);
    QVERIFY(first_sketch && second_sketch);
    QCOMPARE(first.layer, std::string("SVG #FF0000"));
    QCOMPARE(second.layer, std::string("SVG #0000FF"));
    QVERIFY(first_sketch->support.is_body());
    QVERIFY(second_sketch->support.is_body());
    bool red = false, blue = false;
    for (const auto& row : part.layers()) {
      const auto map = row.toMap();
      if (map.value("name").toString() == QStringLiteral("SVG #FF0000")) {
        const QColor color(map.value("color").toString());
        red = color.isValid() && color.red() == 255 && color.green() == 0 &&
              color.blue() == 0;
      }
      if (map.value("name").toString() == QStringLiteral("SVG #0000FF")) {
        const QColor color(map.value("color").toString());
        blue = color.isValid() && color.red() == 0 && color.green() == 0 &&
               color.blue() == 255;
      }
    }
    QVERIFY(red && blue);
    QVERIFY(!part.import_artwork_regions(before, dir.filePath("missing.svg")));
    QCOMPARE(part.features().size(), before_features + 2);
    QVERIFY(sketch.undo());
    QCOMPARE(part.features().size(), before_features);
    QCOMPARE(part.layers().size(), 0);
  }

  void traces_image_regions_into_separate_sketches() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([80,60,10]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    const auto before = part.active_sketch();
    QTemporaryDir dir;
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
    ImageRegionTraceOptions trace_options;
    trace_options.width_mm = 50.0;
    const auto contours = trace_image_regions(path, trace_options);
    QCOMPARE(contours.size(), std::size_t(2));
    double contour_min = std::numeric_limits<double>::infinity();
    double contour_max = -std::numeric_limits<double>::infinity();
    for (const auto& region : contours)
      for (const auto& point : region.outer) {
        contour_min = std::min(contour_min, point.x);
        contour_max = std::max(contour_max, point.x);
      }
    QVERIFY(std::abs((contour_max - contour_min) - 50.0) < 1e-6);
    QVERIFY(std::abs(contour_min + contour_max) < 1e-6);
    const int before_features = part.features().size();
    QVERIFY2(part.add_image_trace_sketches(before, path, 50.0, true, false,
                                          true),
             qPrintable(part.error()));
    QCOMPARE(part.features().size(), before_features + 2);
    const auto rows = part.features();
    QCOMPARE(part.active_sketch(),
             rows[before_features].toMap().value("id").toString());
    double min_x = std::numeric_limits<double>::infinity();
    double max_x = -std::numeric_limits<double>::infinity();
    const auto& definition = *sketch.document().part_definition();
    for (std::size_t i = definition.features.size() - 2;
         i < definition.features.size(); ++i) {
      const auto& feature = definition.features[i];
      const auto* traced =
          std::get_if<sketchcad::PartSketch>(&feature.operation);
      QVERIFY(traced);
      QVERIFY(traced->support.is_body());
      const auto profiles = analyze_profiles(traced->sketch);
      QVERIFY(profiles.ready_for_extrude());
      QCOMPARE(profiles.faces.size(), std::size_t(1));
      const auto box = bounds(traced->sketch);
      QVERIFY(box);
      min_x = std::min(min_x, box->min.x);
      max_x = std::max(max_x, box->max.x);
      if (i == definition.features.size() - 2)
        QCOMPARE(profiles.faces[0].holes.size(), std::size_t(1));
    }
    QVERIFY(max_x - min_x < 60.0);
    QVERIFY(sketch.undo());
    QCOMPARE(part.features().size(), before_features);
    QVERIFY(part.add_image_trace_sketches(before, path, 50.0, false, false,
                                          true));
    QCOMPARE(part.features().size(), before_features + 1);
    QVERIFY(sketch.undo());
    QVERIFY(part.add_image_trace_sketches(before, path, 20.0, true, true,
                                          true));
    QCOMPARE(part.features().size(), before_features + 1);
    QVERIFY(sketch.undo());
    QVERIFY(!part.add_image_trace_sketches(before, dir.filePath("missing.png"),
                                           50.0, true, false, true));
    QCOMPARE(part.features().size(), before_features);
  }

  void offsets_sketch_with_inherited_layer_and_undo() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([100,80,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    rectangle(sketch);
    const auto before = part.active_sketch();
    QVERIFY(part.add_layer(QStringLiteral("Paint"),
                           QStringLiteral("#112233FF")));
    QVERIFY(part.set_feature_layer(before, QStringLiteral("Paint")));
    const auto& original_definition = *sketch.document().part_definition();
    const auto& source_feature = original_definition.features.back();
    const auto* source_sketch =
        std::get_if<sketchcad::PartSketch>(&source_feature.operation);
    QVERIFY(source_sketch);
    auto source_profiles = analyze_profiles(source_sketch->sketch);
    QVERIFY(source_profiles.ready_for_extrude());
    const double source_area = source_profiles.faces.front().area;
    const int before_features = part.features().size();
    QVERIFY2(part.offset_sketch(before, 0.5, true), qPrintable(part.error()));
    QCOMPARE(part.features().size(), before_features + 1);
    const auto& definition = *sketch.document().part_definition();
    const auto& offset_feature = definition.features.back();
    const auto* offset_sketch =
        std::get_if<sketchcad::PartSketch>(&offset_feature.operation);
    QVERIFY(offset_sketch);
    QCOMPARE(offset_feature.layer, std::string("Paint"));
    QCOMPARE(offset_sketch->support, source_sketch->support);
    const auto offset_profiles = analyze_profiles(offset_sketch->sketch);
    QVERIFY(offset_profiles.ready_for_extrude());
    QVERIFY(offset_profiles.faces.front().area > source_area);
    QCOMPARE(part.active_sketch(), QString::number(offset_feature.id));
    QVERIFY(sketch.undo());
    QCOMPARE(part.features().size(), before_features);
    QVERIFY(!part.offset_sketch(before, 0.0, true));
    QVERIFY(!part.offset_sketch(before, -1000.0, true));
  }

  void edits_parametric_text() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([40, 40, 20]);"), 0));
    QVERIFY2(part.add_parametric_text(QStringLiteral("PASTA"), 8, 1, false),
             qPrintable(part.property("error").toString()));
    QString text_id;
    for (const auto& row : part.features()) {
      const auto map = row.toMap();
      if (map.value("kind").toString() == "text")
        text_id = map.value("id").toString();
    }
    QVERIFY(!text_id.isEmpty());
    const double before = part.volume();
    QVERIFY(part.set_text_parameters(text_id, QStringLiteral("PA"), 12));
    QVERIFY(part.volume() != before);
  }

  void debosses_text_on_a_body() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([40, 40, 20]);"), 0));
    const auto before = part.volume();
    QVERIFY2(part.add_text(QStringLiteral("PASTA"), 8, 1),
             qPrintable(part.property("error").toString()));
    QVERIFY(part.volume() < before);
  }

  void unions_two_bodies() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10,10,10]); translate([5,0,0]) cube([10,10,10]);"),
        2));
    const auto rows = part.features();
    QVERIFY(rows.size() >= 2);
    const auto a = rows.at(0).toMap().value("id").toString();
    const auto b = rows.at(1).toMap().value("id").toString();
    QVERIFY2(part.boolean_bodies(a, b, false),
             qPrintable(part.property("error").toString()));
    QVERIFY(part.bodyCount() == 1);
    QVERIFY(part.volume() > 1400.0);
  }

  void nested_layers_inherit_visibility() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10,10,10]); translate([20,0,0]) cube([10,10,10]);"),
        2));
    QVERIFY(part.add_layer("group", "#22C55EFF", QString()));
    QVERIFY(part.add_layer("decor", "#F59E0BFF", "group"));
    const auto rows = part.features();
    QVERIFY(part.set_feature_layer(rows.at(0).toMap().value("id").toString(),
                                   "decor"));
    const double before = part.volume();
    QVERIFY(part.set_layer_visible("group", false));
    QVERIFY(part.volume() < before);
  }

  void hides_bodies_by_layer() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10,10,10]); translate([20,0,0]) cube([10,10,10]);"),
        2));
    QVERIFY(part.add_layer("decor", "#22C55EFF"));
    const auto rows = part.features();
    QVERIFY(rows.size() >= 2);
    QVERIFY(part.set_feature_layer(rows.at(0).toMap().value("id").toString(),
                                   "decor"));
    const double before = part.volume();
    QVERIFY(part.set_layer_visible("decor", false));
    QVERIFY(part.volume() < before);
    QVERIFY(part.set_layer_visible("decor", true));
    QVERIFY(part.volume() == before || part.volume() > before);
  }

  void colors_layers_and_uses_them_as_3mf_materials() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10,10,10]); translate([20,0,0]) cube([10,10,10]);"),
        2));
    QVERIFY(part.add_layer("Graphite", "#000000FF"));
    QVERIFY(part.add_layer("Silver", "#FFFFFFFF"));
    QVERIFY(part.set_layer_color("Graphite", QColor(27, 31, 36)));
    QVERIFY(part.set_layer_color("Silver", QColor(232, 230, 227)));
    const auto rows = part.features();
    QVERIFY(rows.size() >= 2);
    QVERIFY(part.set_feature_layer(rows.at(0).toMap().value("id").toString(),
                                   "Graphite"));
    QVERIFY(part.set_feature_layer(rows.at(1).toMap().value("id").toString(),
                                   "Silver"));
    bool graphite = false;
    for (const auto& row : part.layers()) {
      const auto map = row.toMap();
      if (map.value("name").toString() != QStringLiteral("Graphite")) continue;
      const QColor color(map.value("color").toString());
      graphite = color.isValid() && color.red() == 27 && color.green() == 31 &&
                 color.blue() == 36 && color.alpha() == 255;
    }
    QVERIFY(graphite);
    QTemporaryDir dir;
    const QString path = dir.filePath("materials.3mf");
    QVERIFY(part.export_3mf(path));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    QVERIFY(bytes.contains("<m:colorgroup"));
    QVERIFY(bytes.contains("<m:color color=\"#1B1F24FF\"/>"));
    QVERIFY(bytes.contains("<m:color color=\"#E8E6E3FF\"/>"));
    QVERIFY(!bytes.contains("basematerials"));
    QVERIFY(bytes.contains("name=\"Тело из скрипта · №1\""));
    QVERIFY(bytes.contains("name=\"Тело из скрипта · №2\""));
    QVERIFY(bytes.contains("pindex=\"0\""));
    QVERIFY(bytes.contains("p1=\"0\""));
    QVERIFY(!part.set_layer_color("missing", QColor(1, 2, 3)));
    QVERIFY(!part.set_layer_color("Graphite", QColor()));
    QVERIFY(part.set_layer_color("Graphite", QColor(255, 0, 0)));
    QVERIFY(sketch.undo());
    bool restored = false;
    for (const auto& row : part.layers()) {
      const auto map = row.toMap();
      if (map.value("name").toString() != QStringLiteral("Graphite")) continue;
      const QColor color(map.value("color").toString());
      restored = color.red() == 27 && color.green() == 31 && color.blue() == 36;
    }
    QVERIFY(restored);
  }

  void exports_a_single_body_with_its_layer_material() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([10,10,10]);"), 0));
    QVERIFY(part.add_layer("Graphite", "#000000FF"));
    QVERIFY(part.set_layer_color("Graphite", QColor(27, 31, 36)));
    const auto rows = part.features();
    QVERIFY(!rows.isEmpty());
    QVERIFY(part.set_feature_layer(rows.at(0).toMap().value("id").toString(),
                                   "Graphite"));
    QTemporaryDir dir;
    const QString path = dir.filePath("single-material.3mf");
    QVERIFY(part.export_3mf(path));
    QFile file(path);
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QByteArray bytes = file.readAll();
    QVERIFY(bytes.contains("<m:colorgroup"));
    QVERIFY(bytes.contains("<m:color color=\"#1B1F24FF\"/>"));
    QVERIFY(!bytes.contains("basematerials"));
    QVERIFY(bytes.contains("pindex=\"0\""));
    QVERIFY(bytes.contains("p1=\"0\""));
  }

  void exports_an_stl_set_for_multiple_bodies() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_all(
        QStringLiteral("cube([10, 10, 10]); translate([20, 0, 0]) cube([10, 10, 10]);"),
        2));
    QCOMPARE(part.bodyCount(), 2);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString path = dir.filePath("parts.stl");
    QVERIFY(part.export_stl_set(path));
    QVERIFY(QFileInfo::exists(dir.filePath("parts-1.stl")));
    QVERIFY(QFileInfo::exists(dir.filePath("parts-2.stl")));
  }

  void raises_text_above_a_body() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([40, 40, 20]);"), 0));
    const auto before = part.volume();
    QVERIFY2(part.add_text(QStringLiteral("P"), 8, 1, true),
             qPrintable(part.property("error").toString()));
    QVERIFY(part.volume() > before);
  }

  void sets_clearance_with_validation() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.add_helix(10, 12, 60, 8, 3, true));
    QVERIFY(part.set_clearance(0.4));
    QCOMPARE(part.clearance(), 0.4);
    QVERIFY(!part.set_clearance(-1));
    QCOMPARE(part.clearance(), 0.4);
  }

  void patterns_a_body_sketch() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.add_helix(10, 12, 60, 8, 3, true));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(-5, -5), sketch.screen_of(5, 5)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    const auto top = part.active_sketch();
    QVERIFY(part.pattern_sketch(top, 2, 20, 2, 10));
    const auto part_definition = sketch.document().part_definition();
    QVERIFY(part_definition);
    bool found = false;
    for (const auto& feature : part_definition->features) {
      if (const auto* body = std::get_if<sketchcad::PartSketch>(
              &feature.operation)) {
        if (feature.id == top.toULongLong()) {
          QCOMPARE(body->sketch.entities().size(), std::size_t(32));
          found = true;
        }
      }
    }
    QVERIFY(found);
  }
  void creates_and_edits_parametric_mirror() {
    SketchController sketch;
    PartController part(sketch);
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(2, 2), sketch.screen_of(4, 4)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    sketch.set_tool("select");
    const auto p = sketch.screen_of(3, 2);
    sketch.press(p.x(), p.y());
    sketch.release(p.x(), p.y());
    QVERIFY(sketch.has_selection());
    QVERIFY2(part.add_parametric_mirror(false),
             qPrintable(part.property("error").toString()));
    QString mirror_id;
    for (const auto& row : part.features()) {
      const auto map = row.toMap();
      if (map.value("kind").toString() == "mirror")
        mirror_id = map.value("id").toString();
    }
    QVERIFY(!mirror_id.isEmpty());
    QVERIFY(part.set_mirror_axis(mirror_id, true));
  }

  void cuts_with_a_parametric_pattern() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([40,40,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(2, 2), sketch.screen_of(4, 4)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    sketch.set_tool("select");
    const auto p = sketch.screen_of(3, 2);
    sketch.press(p.x(), p.y());
    sketch.release(p.x(), p.y());
    QVERIFY(sketch.has_selection());
    QVERIFY2(part.add_parametric_pattern(4, 90),
             qPrintable(part.property("error").toString()));
    QString pattern_id;
    for (const auto& row : part.features()) {
      const auto map = row.toMap();
      if (map.value("kind").toString() == "pattern")
        pattern_id = map.value("id").toString();
    }
    QVERIFY(!pattern_id.isEmpty());
    const double before = part.volume();
    QVERIFY2(part.begin_cut(pattern_id), qPrintable(part.property("error").toString()));
    QVERIFY(part.confirm());
    QVERIFY(part.volume() < before);
  }

  void creates_and_edits_parametric_pattern() {
    SketchController sketch;
    PartController part(sketch);
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(2, 2), sketch.screen_of(4, 4)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    sketch.set_tool("select");
    for (const auto& [id, entity] : sketch.document().sketch().entities())
      if (std::holds_alternative<sketchcad::SketchLine>(entity)) {
        const auto p = sketch.screen_of(3, 2);
        sketch.press(p.x(), p.y());
        sketch.release(p.x(), p.y());
        break;
      }
    QVERIFY(sketch.has_selection());
    QVERIFY2(part.add_parametric_pattern(4, 90),
             qPrintable(part.property("error").toString()));
    auto patterns = part.features();
    QString pattern_id;
    for (const auto& row : patterns) {
      const auto map = row.toMap();
      if (map.value("kind").toString() == "pattern")
        pattern_id = map.value("id").toString();
    }
    QVERIFY(!pattern_id.isEmpty());
    QVERIFY(part.set_pattern_parameters(pattern_id, 6, 60));
  }

  void picking_an_existing_plane_edits_its_sketch() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([40,40,20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    const auto before = part.features().size();
    const QVariantList plane{20.0, 20.0, 20.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0};
    QVERIFY(part.add_fixed_plane_sketch(plane));
    QCOMPARE(part.features().size(), before);
  }

  void builds_helix_from_a_sketch_profile() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.add_base_sketch(QStringLiteral("xy")));
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(-1, -1), sketch.screen_of(1, 1)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    QVERIFY2(part.add_helix(10, 12, 60, 0, 0, true, QStringLiteral("current")),
             qPrintable(part.property("error").toString()));
    QVERIFY(part.volume() > 1000.0);

  }

  void adds_helix_body() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.add_helix(10, 12, 60, 8, 3, true));
    QVERIFY(part.volume() > 7000.0);
    QVERIFY(part.volume() < 8500.0);
    QVERIFY(!part.add_helix(0, 12, 60, 8, 3, true));
  }
  void removes_a_middle_feature_with_dependents() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20, 20, 20]);"), 0));
    QVERIFY(part.add_body_sketch(QStringLiteral("top")));
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(-5, -5), sketch.screen_of(5, 5)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    const auto top = part.active_sketch();
    QVERIFY(part.begin_cut_depth(top, 5));
    QVERIFY(part.confirm());
    QVERIFY(part.volume() < 8000.0);
    QString sketch_id;
    for (const auto& row : part.features()) {
      const auto map = row.toMap();
      if (map.value("kind").toString() == "sketch")
        sketch_id = map.value("id").toString();
    }
    QVERIFY(!sketch_id.isEmpty());
    QVERIFY(part.remove_feature(sketch_id));
    QVERIFY(std::abs(part.volume() - 8000.0) < 1e-3);
    QVERIFY(sketch.undo());
    QVERIFY(part.volume() < 8000.0);
  }
  void imports_the_whole_script_layout() {
    SketchController sketch;
    PartController part(sketch);
    const QString script = QStringLiteral(
        "cube([10, 10, 10]);\ntranslate([20, 0, 0]) cube([5, 5, 5]);\n");
    QVERIFY(part.import_script_all(script, 2));
    QVERIFY(std::abs(part.volume() - 1125.0) < 1e-3);
    QTemporaryDir dir;
    const QString stl = dir.filePath("layout.stl");
    QVERIFY(part.export_stl(stl));
    QVERIFY(QFileInfo(stl).size() > 84);
    const QString step = dir.filePath("layout.step");
    QVERIFY(part.export_step(step));
    QFile step_file(step);
    QVERIFY(step_file.open(QIODevice::ReadOnly));
    QCOMPARE(step_file.readLine().trimmed(), QByteArray("ISO-10303-21;"));
    step_file.close();
    const QString mf = dir.filePath("layout.3mf");
    QVERIFY(part.export_3mf(mf));
    QFile mf_file(mf);
    QVERIFY(mf_file.open(QIODevice::ReadOnly));
    const QByteArray mf_bytes = mf_file.readAll();
    mf_file.close();
    QVERIFY(mf_bytes.startsWith("PK"));
    QVERIFY(mf_bytes.contains("3D/3dmodel.model"));
    QVERIFY(mf_bytes.contains("unit=\"millimeter\""));
    QVERIFY(sketch.undo());
    QVERIFY(!sketch.document().part_definition());
    QVERIFY(!part.import_script_all(script, 0));
    QVERIFY(!part.error().isEmpty());
  }
  void imports_a_script_body_into_the_workspace() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    QVERIFY(std::abs(part.volume() - 10000.0) < 1e-3);
    QVERIFY(part.import_script_body(QStringLiteral("cube([10, 10, 10]);"), 0));
    QVERIFY(std::abs(part.volume() - 1000.0) < 1e-3);
    QVERIFY(part.has_body());
    QVERIFY(sketch.undo());
    QVERIFY(!sketch.document().part_definition());
    QVERIFY(std::abs(part.volume() - 10000.0) < 1e-3);
    QVERIFY(!part.import_script_body(QStringLiteral("cube([10, 10, 10]);"), 2));
    QVERIFY(!part.error().isEmpty());
    QVERIFY(!part.import_script_body(QStringLiteral("cube([1, 2, 3);"), 0));
    QVERIFY(part.error().contains(QStringLiteral("Скрипт")));
  }
  void fixed_plane_sketch_cuts_the_body() {
    SketchController sketch;
    PartController part(sketch);
    sketch.set_auto_dimensions(false);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(10));
    QVERIFY(part.confirm());
    QVERIFY(std::abs(part.volume() - 10000.0) < 1e-3);
    QVERIFY(part.add_fixed_plane_sketch(
        QVariantList{35.0, 20.0, 10.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0}));
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(-5, -5), sketch.screen_of(5, 5)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    const auto top = part.active_sketch();
    QVERIFY(part.begin_cut_depth(top, 2));
    QVERIFY(part.confirm());
    QVERIFY(std::abs(part.volume() - 9800.0) < 1e-2);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - 10000.0) < 1e-3);
  }
  void rejects_invalid_fixed_planes() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    QVERIFY(!part.add_fixed_plane_sketch(QVariantList{1.0, 2.0, 3.0}));
    QVERIFY(!part.add_fixed_plane_sketch(
        QVariantList{0.0, 0.0, 10.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0}));
    QVERIFY(!part.add_fixed_plane_sketch(
        QVariantList{0.0, 0.0, 10.0, 0.0, 0.0, 1.0, 0.0, 0.0, 2.0}));
  }
  void offset_plane_sketch_shifts_origin_and_reuses_exact_plane() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    const auto initial = part.features().size();
    const QVariantList plane{10.0, 10.0, 5.0, 0.0, 0.6, 0.8, 1.0, 0.0, 0.0};
    QVERIFY(part.add_offset_plane_sketch(plane, 5.0));
    QCOMPARE(part.features().size(), initial + 1);
    const auto* added = std::get_if<sketchcad::PartSketch>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(added);
    QVERIFY(added->support.is_fixed());
    QVERIFY(std::abs(added->support.fixed.origin[0] - 10.0) < 1e-6);
    QVERIFY(std::abs(added->support.fixed.origin[1] - 13.0) < 1e-6);
    QVERIFY(std::abs(added->support.fixed.origin[2] - 9.0) < 1e-6);
    QVERIFY(std::abs(added->support.fixed.normal[1] - 0.6) < 1e-9);
    QVERIFY(std::abs(added->support.fixed.x_axis[0] - 1.0) < 1e-9);
    QVERIFY(part.add_offset_plane_sketch(plane, 5.0));
    QCOMPARE(part.features().size(), initial + 1);
    QVERIFY(part.add_offset_plane_sketch(plane, 0.0));
    QCOMPARE(part.features().size(), initial + 2);
    const auto before_invalid =
        sketch.document().part_definition()->features.size();
    QVERIFY(!part.add_offset_plane_sketch(
        plane, std::numeric_limits<double>::quiet_NaN()));
    QVERIFY(!part.add_offset_plane_sketch(
        plane, std::numeric_limits<double>::infinity()));
    QVERIFY(!part.add_offset_plane_sketch(plane, 10001.0));
    QCOMPARE(sketch.document().part_definition()->features.size(),
             before_invalid);
  }
  void shell_creates_a_hollow_body_and_rejects_bad_thickness() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    const double original = part.volume();
    const auto before = part.features().size();
    QVERIFY(!part.add_shell(0, 0, QString()));
    QVERIFY(!part.add_shell(-1, 0, QString()));
    QVERIFY(!part.add_shell(2, 99, QString()));
    QCOMPARE(part.features().size(), before);
    QVERIFY(part.add_shell(2, 0, QString()));
    QVERIFY(part.volume() < original);
    QVERIFY(std::abs(part.volume() - 3392.0) < 1e-2);
    QCOMPARE(part.features().size(), before + 1);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - original) < 1e-2);
    QVERIFY(sketch.redo());
    QVERIFY(std::abs(part.volume() - 3392.0) < 1e-2);
  }
  void edited_fillet_parameters_recompute_and_undo() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    QVERIFY(part.begin_fillet(2));
    QVERIFY(part.confirm());
    const QString fillet_id =
        part.features().last().toMap().value("id").toString();
    const double fillet_volume = part.volume();
    QVERIFY(part.set_fillet_radius(fillet_id, 3));
    QVERIFY(part.volume() < fillet_volume);
    const double edited_volume = part.volume();
    QVERIFY(!part.set_fillet_radius(fillet_id, 0));
    QVERIFY(std::abs(part.volume() - edited_volume) < 1e-4);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - fillet_volume) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(std::abs(part.volume() - edited_volume) < 1e-4);
  }
  void edited_chamfer_parameters_recompute_and_undo() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    QVERIFY(part.begin_chamfer(2));
    QVERIFY(part.confirm());
    const QString chamfer_id =
        part.features().last().toMap().value("id").toString();
    const double chamfer_volume = part.volume();
    QVERIFY(part.set_chamfer_distance(chamfer_id, 3));
    QVERIFY(part.volume() < chamfer_volume);
    const double edited_volume = part.volume();
    QVERIFY(!part.set_chamfer_distance(chamfer_id, 0));
    QVERIFY(std::abs(part.volume() - edited_volume) < 1e-4);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - chamfer_volume) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(std::abs(part.volume() - edited_volume) < 1e-4);
  }
  void edited_shell_parameters_recompute_and_undo() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    QVERIFY(part.add_shell(2, 0, QString()));
    const QString shell_id =
        part.features().last().toMap().value("id").toString();
    QVERIFY(std::abs(part.volume() - 3392.0) < 1e-2);
    QVERIFY(part.set_shell_parameters(shell_id, 3, 0));
    QVERIFY(std::abs(part.volume() - 4668.0) < 1e-2);
    QVERIFY(!part.set_shell_parameters(shell_id, 0, 0));
    QVERIFY(!part.set_shell_parameters(shell_id, 3, 99));
    QVERIFY(part.set_shell_parameters(shell_id, 3, 4));
    QCOMPARE(part.features().last().toMap().value("opening").toInt(), 4);
    QVERIFY(sketch.undo());
    QCOMPARE(part.features().last().toMap().value("opening").toInt(), 0);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - 3392.0) < 1e-2);
  }
  void through_hole_sketch_and_cut_are_one_undo_step() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    const QVariantList plane{10.0, 10.0, 20.0, 0.0, 0.0, 1.0,
                             1.0, 0.0, 0.0};
    const double original = part.volume();
    QVERIFY(!part.add_through_hole(plane, 0, 0, 0, QString()));
    QVERIFY(!part.add_through_hole(plane, 6, std::numeric_limits<double>::quiet_NaN(), 0,
                                   QString()));
    QVERIFY(!part.add_through_hole(plane, 6, 10001, 0, QString()));
    QCOMPARE(part.volume(), original);
    QVERIFY(part.add_through_hole(plane, 6, 0, 0, QString()));
    QVERIFY(std::abs(part.volume() -
                     (8000.0 - std::numbers::pi_v<double> * 3.0 * 3.0 * 20.0)) < 1e-1);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - original) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(std::abs(part.volume() -
                     (8000.0 - std::numbers::pi_v<double> * 3.0 * 3.0 * 20.0)) < 1e-1);
  }
  void body_mirror_and_pattern_create_compounds() {
    SketchController mirror_sketch;
    PartController mirror_part(mirror_sketch);
    QVERIFY(mirror_part.import_script_body(
        QStringLiteral("translate([20,0,0]) cube([10,10,10]);"), 0));
    const double mirror_original = mirror_part.volume();
    QVERIFY(!mirror_part.add_body_mirror(99, QString()));
    QVERIFY(std::abs(mirror_part.volume() - mirror_original) < 1e-4);
    QVERIFY(mirror_part.add_body_mirror(0, QString()));
    QVERIFY(std::abs(mirror_part.volume() - 2000.0) < 1e-3);
    QCOMPARE(mirror_part.features().last().toMap().value("kind").toString(),
             QStringLiteral("body_mirror"));
    QVERIFY(mirror_sketch.undo());
    QVERIFY(std::abs(mirror_part.volume() - mirror_original) < 1e-4);
    QVERIFY(mirror_sketch.redo());
    QVERIFY(std::abs(mirror_part.volume() - 2000.0) < 1e-3);

    SketchController pattern_sketch;
    PartController pattern_part(pattern_sketch);
    QVERIFY(pattern_part.import_script_body(
        QStringLiteral("cube([10,10,10]);"), 0));
    QVERIFY(!pattern_part.add_body_pattern(1, 1, 0, 0, QString()));
    QVERIFY(std::abs(pattern_part.volume() - 1000.0) < 1e-3);
    QVERIFY(pattern_part.add_body_pattern(2, 2, 20, 20, QString()));
    QVERIFY(std::abs(pattern_part.volume() - 4000.0) < 1e-3);
    QCOMPARE(pattern_part.features().last().toMap().value("kind").toString(),
             QStringLiteral("body_pattern"));
    QVERIFY(pattern_sketch.undo());
    QVERIFY(std::abs(pattern_part.volume() - 1000.0) < 1e-3);
    QVERIFY(pattern_sketch.redo());
    QVERIFY(std::abs(pattern_part.volume() - 4000.0) < 1e-3);
  }
  void feature_order_can_move_one_step_and_rejects_broken_order() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    QVERIFY(part.add_fixed_plane_sketch(
        QVariantList{10.0, 10.0, 20.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0}));
    QVERIFY(part.add_shell(2.0, 0, QString()));
    const auto first_rows = part.features();
    QCOMPARE(first_rows.size(), 3);
    const QString script_id = first_rows[0].toMap().value("id").toString();
    const QString sketch_id = first_rows[1].toMap().value("id").toString();
    const QString shell_id = first_rows[2].toMap().value("id").toString();
    QVERIFY(part.move_feature(sketch_id, 1));
    auto moved = part.features();
    QCOMPARE(moved[0].toMap().value("id").toString(), script_id);
    QCOMPARE(moved[1].toMap().value("id").toString(), shell_id);
    QCOMPARE(moved[2].toMap().value("id").toString(), sketch_id);
    QVERIFY(!part.move_feature(script_id, 1));  // shell would come before its body
    QVERIFY(!part.move_feature(script_id, -1));
    QVERIFY(!part.move_feature(sketch_id, 1));
    QVERIFY(sketch.undo());
    const auto restored = part.features();
    QCOMPARE(restored[1].toMap().value("id").toString(), sketch_id);
    QCOMPARE(restored[2].toMap().value("id").toString(), shell_id);
    QVERIFY(sketch.redo());
    QCOMPARE(part.features()[1].toMap().value("id").toString(), shell_id);
  }
  void midplane_sketch_between_parallel_faces() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    const QVariantList top{10.0, 10.0, 20.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0};
    const QVariantList bottom{10.0, 10.0, 0.0, 0.0, 0.0, -1.0, 1.0, 0.0, 0.0};
    const QVariantList oblique{10.0, 10.0, 10.0, 1.0, 0.0, 0.0, 0.0, 1.0, 0.0};
    const int before = part.features().size();
    QVERIFY(!part.add_mid_plane_sketch(top, oblique));
    QVERIFY(!part.add_mid_plane_sketch(top, top));
    QCOMPARE(part.features().size(), before);
    QVERIFY(part.add_mid_plane_sketch(top, bottom));
    QCOMPARE(part.features().size(), before + 1);
    const auto* added = std::get_if<sketchcad::PartSketch>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(added);
    QVERIFY(added->support.is_fixed());
    QVERIFY(std::abs(added->support.fixed.origin[2] - 10.0) < 1e-6);
    QVERIFY(std::abs(added->support.fixed.normal[2] - 1.0) < 1e-9);
    QVERIFY(part.add_mid_plane_sketch(top, bottom));
    QCOMPARE(part.features().size(), before + 1);
    QVERIFY(sketch.undo());
    QCOMPARE(part.features().size(), before);
    QVERIFY(sketch.redo());
    QCOMPARE(part.features().size(), before + 1);
  }
  void face_plane_sketch_uses_stable_support_and_falls_back() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    const auto body_row = part.features().last().toMap();
    const auto body_id = body_row.value("id").toString().toULongLong();
    const QVariantList top{10.0, 10.0, 20.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0};
    const int before = part.features().size();
    QVERIFY(part.add_face_plane_sketch(top, 0, QString()));
    QCOMPARE(part.features().size(), before + 1);
    const auto* face = std::get_if<sketchcad::PartSketch>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(face);
    QVERIFY(face->support.is_face());
    QCOMPARE(face->support.support, body_id);
    QVERIFY(part.add_face_plane_sketch(top, 0, QString()));
    QCOMPARE(part.features().size(), before + 1);
    const QVariantList fake{10.0, 10.0, 5.0, 0.0, 0.6, 0.8, 1.0, 0.0, 0.0};
    QVERIFY(part.add_face_plane_sketch(fake, 0, QString()));
    QCOMPARE(part.features().size(), before + 2);
    const auto* fallback = std::get_if<sketchcad::PartSketch>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(fallback);
    QVERIFY(fallback->support.is_fixed());
    QVERIFY(part.add_face_plane_sketch(top, 5, QString()));
    QCOMPARE(part.features().size(), before + 3);
    const auto* offset = std::get_if<sketchcad::PartSketch>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(offset);
    QVERIFY(offset->support.is_face());
    QVERIFY(std::abs(offset->support.offset - 5.0) < 1e-9);
    QVERIFY(sketch.undo());
    QCOMPARE(part.features().size(), before + 2);
    QVERIFY(sketch.redo());
    QCOMPARE(part.features().size(), before + 3);
  }
  void face_supported_sketch_cuts_its_owner_body() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.import_script_body(QStringLiteral("cube([20,20,20]);"), 0));
    const QVariantList top{10.0, 10.0, 20.0, 0.0, 0.0, 1.0, 1.0, 0.0, 0.0};
    QVERIFY(part.add_face_plane_sketch(top, 0, QString()));
    sketch.set_tool("rectangle");
    for (const QPointF point :
         {sketch.screen_of(-2, -2), sketch.screen_of(2, 2)}) {
      sketch.press(point.x(), point.y());
      sketch.release(point.x(), point.y());
    }
    const auto face = part.active_sketch();
    QVERIFY(!face.isEmpty());
    QVERIFY(part.begin_cut_depth(face, 2));
    QVERIFY(part.confirm());
    QVERIFY(std::abs(part.volume() - 7968.0) < 1e-2);
  }
  void assembly_components_expose_model_and_body_colors() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    sketchcad::PartDefinition model{
        {{1, sketchcad::PartScriptBody{"cube([10, 10, 10]);", 0}}}};
    model.layers.push_back(
        sketchcad::PartLayer{"main", "#FF0000FF", true, ""});
    const QString model_path = dir.filePath(QStringLiteral("red.sketchcad"));
    QVERIFY(!project_file::write(
        QUrl::fromLocalFile(model_path),
        sketchcad::ProjectData{sketchcad::Sketch{}, 0, std::nullopt, model, 4}));
    sketchcad::PartDefinition assembly;
    sketchcad::AssemblyModel entry;
    entry.id = 1;
    entry.name = "Red model";
    entry.path = "red.sketchcad";
    assembly.assembly.models.push_back(entry);
    assembly.assembly.next_model_id = 2;
    const QString assembly_path =
        dir.filePath(QStringLiteral("assembly.sketchcad"));
    QVERIFY(!project_file::write(
        QUrl::fromLocalFile(assembly_path),
        sketchcad::ProjectData{sketchcad::Sketch{}, 0, std::nullopt,
                               assembly, 4}));
    SketchController sketch;
    PartController part(sketch);
    ProjectSession session(sketch);
    part.set_project_directory(dir.path());
    session.request_open();
    session.accept_file(QUrl::fromLocalFile(assembly_path));
    QVERIFY(part.assembly_only());
    QVERIFY(part.enter_assembly_mode());
    QTRY_VERIFY(!part.assembly_loading());
    auto rows = part.assembly_components();
    QCOMPARE(rows.size(), 1);
    auto row = rows.at(0).toMap();
    QCOMPARE(row.value("source").toString(), QStringLiteral("model"));
    QVERIFY(row.value("present").toBool());
    QCOMPARE(QColor(row.value("color").toString()), QColor(255, 0, 0));

    SketchController body_sketch;
    PartController body_part(body_sketch);
    QVERIFY(body_part.import_script_body(
        QStringLiteral("cube([10,10,10]);"), 0));
    QVERIFY(body_part.add_layer(QStringLiteral("main"),
                                QStringLiteral("#00FF00FF")));
    QVERIFY(body_part.enter_assembly_mode());
    rows = body_part.assembly_components();
    QCOMPARE(rows.size(), 1);
    row = rows.at(0).toMap();
    QCOMPARE(row.value("source").toString(), QStringLiteral("body"));
    QCOMPARE(QColor(row.value("color").toString()), QColor(0, 255, 0));
  }
  void exports_the_built_body_to_stl_and_step() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(10));
    QVERIFY(part.confirm());
    QTemporaryDir dir;
    const QString stl = dir.filePath("part.stl");
    QVERIFY(part.export_stl(stl));
    QFileInfo stl_file(stl);
    QVERIFY(stl_file.exists());
    QVERIFY(stl_file.size() > 84);
    QFile binary(stl);
    QVERIFY(binary.open(QIODevice::ReadOnly));
    QVERIFY(binary.seek(80));
    quint32 triangles = 0;
    QCOMPARE(binary.read(reinterpret_cast<char*>(&triangles),
                         sizeof(triangles)),
             qint64(sizeof(triangles)));
    QVERIFY(triangles > 0);
    QCOMPARE(stl_file.size(), qint64(84) + qint64(triangles) * 50);
    binary.close();

    const QString step = dir.filePath("part.step");
    QVERIFY(part.export_step(step));
    QFile text(step);
    QVERIFY(text.open(QIODevice::ReadOnly));
    QCOMPARE(text.readLine().trimmed(), QByteArray("ISO-10303-21;"));
    text.close();

    SketchController empty;
    PartController no_body(empty);
    QVERIFY(!no_body.export_stl(dir.filePath("missing.stl")));
    QVERIFY(!no_body.error().isEmpty());
    QVERIFY(!no_body.export_step(dir.filePath("missing.step")));
  }
  void parameter_drives_a_sketch_dimension() {
    SketchController sketch;
    PartController part(sketch);
    sketch.set_auto_dimensions(false);
    rectangle(sketch);
    const auto& drawn = sketch.document().sketch();
    std::vector<sketchcad::EntityId> lines;
    for (const auto& [id, entity] : drawn.entities())
      if (std::holds_alternative<sketchcad::SketchLine>(entity))
        lines.push_back(id);
    QCOMPARE(lines.size(), std::size_t(4));
    QVERIFY(sketch.document().execute(
        "Constrain", [&](sketchcad::Sketch& s) {
          const auto position = [&](sketchcad::EntityId point) {
            return std::get<sketchcad::SketchPoint>(s.entities().at(point))
                .position;
          };
          for (const auto id : lines) {
            const auto& line =
                std::get<sketchcad::SketchLine>(s.entities().at(id));
            const auto start = position(line.start);
            const auto end = position(line.end);
            const auto kind = std::abs(start.y - end.y) < 1e-9
                                  ? sketchcad::ConstraintKind::kHorizontal
                                  : sketchcad::ConstraintKind::kVertical;
            if (!s.add_constraint(kind, id, 0)) return false;
          }
          return true;
        }));
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(10));
    QVERIFY(part.confirm());
    sketchcad::EntityId width_line = 0;
    sketchcad::EntityId side_line = 0;
    for (const auto id : lines) {
      const auto& line = std::get<sketchcad::SketchLine>(
          sketch.document().sketch().entities().at(id));
      const auto& start = std::get<sketchcad::SketchPoint>(
          sketch.document().sketch().entities().at(line.start)).position;
      const auto& end = std::get<sketchcad::SketchPoint>(
          sketch.document().sketch().entities().at(line.end)).position;
      if (std::abs(start.y - end.y) < 1e-9 && !width_line) width_line = id;
      if (std::abs(start.x - end.x) < 1e-9 && !side_line) side_line = id;
    }
    QVERIFY(width_line);
    QVERIFY(side_line);
    const auto width_dimension =
        sketch.add_dimension(QStringLiteral("length"), width_line, 0);
    QVERIFY(width_dimension != 0);
    QVERIFY(sketch.add_dimension(QStringLiteral("length"), side_line, 0) != 0);
    QVERIFY(part.set_parameter(QStringLiteral("w"), QStringLiteral("50")));
    QVERIFY(sketch.set_dimension_expression(width_dimension,
                                            QStringLiteral("w")));
    QVERIFY(std::abs(part.volume() - 50 * 20 * 10) < 1e-4);
    QVERIFY(part.set_parameter(QStringLiteral("w"), QStringLiteral("120")));
    QVERIFY(std::abs(part.volume() - 120 * 20 * 10) < 1e-4);
    const auto width = sketchcad::measure(sketch.document().sketch(),
                                          sketchcad::ConstraintKind::kLength,
                                          width_line);
    QVERIFY(width);
    QVERIFY(std::abs(*width - 120) < 1e-6);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - 50 * 20 * 10) < 1e-4);
    QVERIFY(sketch.set_dimension(width_dimension, 70));
    QVERIFY(
        sketch.document().sketch().constraint(width_dimension)->expression.empty());
    QVERIFY(part.set_parameter(QStringLiteral("w"), QStringLiteral("10")));
    QVERIFY(std::abs(part.volume() - 70 * 20 * 10) < 1e-4);
  }
  void chain_cut_history_save_and_reopen() {
    SketchController sketch;
    PartController part(sketch);
    ProjectSession session(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    QVERIFY(part.add_top_sketch());
    const auto top = part.active_sketch();
    QVERIFY(top != QStringLiteral("1"));
    sketch.set_tool("circle");
    for (const QPointF p : {sketch.screen_of(0, 0), sketch.screen_of(3, 0)}) {
      sketch.press(p.x(), p.y()); sketch.release(p.x(), p.y());
    }
    const auto revision = sketch.document().revision();
    QVERIFY(part.begin_cut(top));
    QVERIFY(part.can_confirm());
    QCOMPARE(sketch.document().revision(), revision);
    part.cancel();
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(part.begin_cut(top));
    QVERIFY(part.confirm());
    QVERIFY(std::abs(part.volume() - (1000 - 9 * std::acos(-1.)) * 10) < 1e-4);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - 10000) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(part.edit_sketch("1"));
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(20));
    QVERIFY(part.confirm());
    QVERIFY(std::abs(part.volume() - (1000 - 9 * std::acos(-1.)) * 20) < 1e-4);
    QTemporaryDir dir;
    const auto url = QUrl::fromLocalFile(dir.filePath("chain.sketchcad"));
    session.request_save_as(); session.accept_file(url);
    QVERIFY(!session.dirty());
    const auto decoded = project_file::read(url);
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    QVERIFY(std::get<sketchcad::ProjectData>(decoded).part);
    SketchController other;
    PartController other_part(other);
    ProjectSession other_session(other);
    other_session.request_open(); other_session.accept_file(url);
    QVERIFY(!other_session.dirty());
    QVERIFY(other.document().part_definition());
    QVERIFY(std::abs(other_part.volume() - part.volume()) < 1e-4);
    QVERIFY(other_part.edit_sketch(top));
    QCOMPARE(other.document().sketch().entities().size(), std::size_t(2));
    // A structurally valid, nonintersecting cutter must fail kernel preflight
    // without replacing an already open project or its history/path.
    auto bad = std::get<sketchcad::ProjectData>(decoded);
    auto& profile = std::get<sketchcad::PartSketch>(bad.part->features[2].operation).sketch;
    sketchcad::Sketch outside;
    const auto p = outside.create_point({1000, 1000});
    QVERIFY(p);
    QVERIFY(outside.create_circle(*p, 3));
    profile = outside;
    const auto bad_url = QUrl::fromLocalFile(dir.filePath("bad-chain.sketchcad"));
    QVERIFY(!project_file::write(bad_url, bad));
    const auto before_revision = other.document().revision();
    const auto before_chain = other.document().part_definition();
    QSignalSpy errors(&other_session, &ProjectSession::error);
    other_session.request_open(); other_session.accept_file(bad_url);
    QCOMPARE(errors.size(), 1);
    QCOMPARE(other_session.file_url(), url);
    QCOMPARE(other.document().revision(), before_revision);
    QCOMPARE(other.document().part_definition(), before_chain);
    SketchController unsupported;
    ProjectSession unsupported_session(unsupported);
    QSignalSpy unsupported_errors(&unsupported_session, &ProjectSession::error);
    unsupported_session.request_open(); unsupported_session.accept_file(url);
    QCOMPARE(unsupported_errors.size(), 1);
    QVERIFY(!unsupported.document().part_definition());
    const auto cut_id = QString::number(other.document().part_definition()->features.back().id);
    QVERIFY(other_part.remove_feature(cut_id));
    QVERIFY(other_part.remove_feature(top));
    const auto watermark = other.document().next_feature_id();
    QVERIFY(other_part.remove());
    QVERIFY(other.document().part_definition());
    QVERIFY(other_part.begin_preview());
    QVERIFY(other_part.confirm());
    QVERIFY(other.document().part_definition()->features.back().id >= watermark);
  }
  void top_sketch_on_ring_profile() {
    SketchController sketch;
    PartController part(sketch);
    sketchcad::Sketch source;
    QVERIFY(source.create_rectangle({-10, -10}, 20, 20));
    QVERIFY(source.create_rectangle({-9, -9}, 18, 18));
    sketchcad::PartDefinition definition{{
        {1, sketchcad::PartSketch{source,
                                  sketchcad::SketchSupport::plane(
                                      sketchcad::SketchPlane::kXy)}},
        {2, sketchcad::PartExtrusion{1, 5}}}};
    QVERIFY(sketch.document().set_part(definition, "Ring"));
    QVERIFY(part.add_top_sketch());
    QVERIFY(part.active_sketch() != QStringLiteral("1"));
    const auto& features = sketch.document().part_definition()->features;
    const auto* top =
        std::get_if<sketchcad::PartSketch>(&features.back().operation);
    QVERIFY(top);
    QVERIFY(top->support.is_body());
    QCOMPARE(top->support.face, sketchcad::BodyFace::kTop);
  }

  void extrusion_direction_toggles_and_persists() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(20));
    QVERIFY(part.set_extrusion_direction(true));
    QVERIFY(part.extrusion_reversed());
    QVERIFY(part.can_confirm());
    part.cancel();
    QVERIFY(!sketch.document().part_definition());
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(20));
    QVERIFY(part.set_extrusion_direction(true));
    QVERIFY(part.confirm());
    const auto part_definition = sketch.document().part_definition();
    QVERIFY(part_definition);
    const auto* extrusion = std::get_if<sketchcad::PartExtrusion>(
        &part_definition->features.back().operation);
    QVERIFY(extrusion);
    QVERIFY(extrusion->reversed);
    QVERIFY(std::abs(part.volume() - 20000) < 1e-4);
  }

  void preview_confirmation_history_and_rollback() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    const auto revision = sketch.document().revision();
    const auto source = sketch.document().sketch();
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(20));
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(!sketch.document().extrusion_height());
    part.cancel();
    QCOMPARE(sketch.document().sketch(), source);
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(10));
    QVERIFY(part.confirm());
    QVERIFY(part.has_extrusion());
    QVERIFY(std::abs(part.volume() - 10000) < 1e-4);
    QVERIFY(sketch.undo());
    QVERIFY(!part.has_extrusion());
    QVERIFY(sketch.redo());
    QVERIFY(part.has_extrusion());
    QVERIFY(part.begin_preview());
    QVERIFY(!part.preview_height(-1));
    QVERIFY(!part.can_confirm());
    QVERIFY(!part.confirm());
    part.cancel();
    QCOMPARE(sketch.document().extrusion_height(), std::optional(10.));
    QVERIFY(std::abs(part.volume() - 10000) < 1e-4);
    auto& document = const_cast<sketchcad::Document&>(sketch.document());
    const auto saved_revision = document.revision();
    QVERIFY(!document.execute("Break contour", [](sketchcad::Sketch& s) {
      for (const auto& [id, entity] : s.entities())
        if (std::holds_alternative<sketchcad::SketchLine>(entity)) return s.erase(id);
      return false;
    }));
    QCOMPARE(document.revision(), saved_revision);
    QCOMPARE(document.sketch(), source);
    QVERIFY(part.remove());
    QVERIFY(!part.has_extrusion());
    QVERIFY(sketch.undo());
    QVERIFY(part.has_extrusion());
  }

  void save_reopen_and_unsupported_backend_preserve_operation() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto url = QUrl::fromLocalFile(dir.filePath("part.sketchcad"));
    SketchController sketch;
    PartController part(sketch);
    ProjectSession session(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    session.request_save_as();
    session.accept_file(url);
    QVERIFY(!session.dirty());
    auto data = project_file::read(url);
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(data));
    QCOMPARE(std::get<sketchcad::ProjectData>(data).extrusion_height, std::optional(10.));

    SketchController second;
    PartController second_part(second);
    ProjectSession second_session(second);
    second_session.request_open();
    second_session.accept_file(url);
    QVERIFY(second_part.has_extrusion());
    QVERIFY(std::abs(second_part.volume() - 10000) < 1e-4);
    QVERIFY(!second_session.dirty());

    SketchController unsupported;
    ProjectSession unsupported_session(unsupported);
    QSignalSpy errors(&unsupported_session, &ProjectSession::error);
    unsupported_session.request_open();
    unsupported_session.accept_file(url);
    QCOMPARE(errors.size(), 1);
    QVERIFY(unsupported_session.file_url().isEmpty());
    QVERIFY(unsupported.document().sketch().entities().empty());
  }

  void checkpoint_and_restore_preserve_extrusion_and_failed_claim() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString session_id;
    {
      SketchController sketch;
      PartController part(sketch);
      ProjectSession session(sketch);
      auto store = std::make_unique<recovery::Store>(dir.path());
      QVERIFY(store->start());
      session_id = store->session_id();
      std::int64_t now = 0;
      RecoveryCoordinator recovery(sketch, session, std::move(store),
                                    {{[&] { return now; }}, false});
      session.set_recovery(&recovery);
      rectangle(sketch);
      QVERIFY(part.begin_preview());
      QVERIFY(part.confirm());
      QVERIFY(part.add_top_sketch());
      const auto top = part.active_sketch();
      sketch.set_tool("circle");
      for (const auto p : {sketch.screen_of(0, 0), sketch.screen_of(3, 0)}) {
        sketch.press(p.x(), p.y()); sketch.release(p.x(), p.y());
      }
      QVERIFY(part.begin_cut(top));
      QVERIFY(part.confirm());
      now = 6000;
      recovery.poll();
      QFile file(QDir(dir.path()).filePath(session_id + ".sketchcad-recovery"));
      QVERIFY(file.open(QIODevice::ReadOnly));
      const auto bytes = file.readAll();
      const auto decoded = sketchcad::decode_recovery(
          std::string_view(bytes.constData(), bytes.size()));
      QVERIFY(std::holds_alternative<sketchcad::RecoveryData>(decoded));
      QCOMPARE(std::get<sketchcad::RecoveryData>(decoded).project.extrusion_height,
               std::optional(10.));
      QVERIFY(std::get<sketchcad::RecoveryData>(decoded).project.part);
    }
    {
      SketchController unsupported;
      ProjectSession session(unsupported);
      auto store = std::make_unique<recovery::Store>(dir.path());
      QVERIFY(store->start());
      RecoveryCoordinator recovery(unsupported, session, std::move(store));
      session.set_recovery(&recovery);
      QSignalSpy errors(&session, &ProjectSession::error);
      session.request_restore(session_id);
      QCOMPARE(errors.size(), 1);
      QVERIFY(QFile::exists(QDir(dir.path()).filePath(session_id + ".sketchcad-recovery")));
    }
    SketchController restored;
    PartController restored_part(restored);
    ProjectSession session(restored);
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(restored, session, std::move(store));
    session.set_recovery(&recovery);
    session.request_restore(session_id);
    QVERIFY(restored_part.has_extrusion());
    QVERIFY(std::abs(restored_part.volume() - (1000 - 9 * std::acos(-1.)) * 10) < 1e-4);
    QVERIFY(restored.document().part_definition());
    QVERIFY(session.dirty());
  }
  void all_edges_fillet_preview_commit_undo_and_redo() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    const double original = part.volume();
    const auto revision = sketch.document().revision();
    QVERIFY(part.begin_fillet(2));
    QVERIFY(part.can_confirm());
    QVERIFY(part.volume() < original);
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(!part.preview_fillet(1000));
    QVERIFY(!part.can_confirm());
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(part.preview_fillet(2));
    QVERIFY(part.confirm());
    QVERIFY(part.volume() < original);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - original) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(part.volume() < original);
  }
  void all_edges_chamfer_preview_commit_undo_and_redo() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    const double original = part.volume();
    const auto revision = sketch.document().revision();
    QVERIFY(part.begin_chamfer(2));
    QVERIFY(part.can_confirm());
    QVERIFY(part.volume() < original);
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(!part.preview_chamfer(1000));
    QVERIFY(!part.can_confirm());
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(part.preview_chamfer(2));
    QVERIFY(part.confirm());
    QVERIFY(part.volume() < original);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - original) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(part.volume() < original);
  }
  void selected_edges_chamfer_preview_commit_undo_and_redo() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    const double original = part.volume();
    const auto revision = sketch.document().revision();
    const sketchcad::PartDefinition current{
        {{1, sketchcad::PartSketch{sketch.document().sketch(),
                                   sketchcad::SketchSupport::plane(
                                       sketchcad::SketchPlane::kXy)}},
         {2, sketchcad::PartExtrusion{1, *sketch.document().extrusion_height()}}}};
    const auto built = sketchcad::rebuild_part(current);
    QVERIFY(std::holds_alternative<sketchcad::PartBuild>(built));
    const auto& shape = std::get<sketchcad::PartBuild>(built).body.shape;
    std::optional<sketchcad::EdgeReference> vertical;
    for (TopExp_Explorer it(shape, TopAbs_EDGE); it.More() && !vertical; it.Next())
      if (auto described = sketchcad::describe_straight_edge(shape, it.Current());
          described && (*described)[2] == 0 && (*described)[5] == 1)
        vertical = described;
    QVERIFY(vertical);
    const QVariantList reference{(*vertical)[0], (*vertical)[1], (*vertical)[2],
                                 (*vertical)[3], (*vertical)[4], (*vertical)[5]};
    QVERIFY(!part.begin_chamfer_edges(QVariantList{}));
    QVERIFY(!part.previewing());
    QVERIFY(!part.begin_chamfer_edges(QVariantList{QVariantList{0, 0, 0, 0, 0}}));
    QVERIFY(!part.previewing());
    QVERIFY(part.begin_chamfer_edges(QVariantList{reference}));
    QVERIFY(part.previewing());
    part.cancel();
    QVERIFY(!part.previewing());
    QCOMPARE(part.volume(), original);
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(part.begin_chamfer_edges(QVariantList{reference}));
    QVERIFY(part.can_confirm());
    QVERIFY(part.volume() < original);
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(!part.preview_chamfer(1000));
    QVERIFY(!part.can_confirm());
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(part.preview_chamfer(1));
    QVERIFY(part.confirm());
    QVERIFY(part.volume() < original);
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - original) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(part.volume() < original);
  }
  void selected_edges_fillet_preview_commit_undo_and_redo() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    const double original = part.volume();
    // The first extrusion keeps the implicit definition in the controller;
    // rebuild the same value to describe a real edge of the committed body.
    const sketchcad::PartDefinition current{
        {{1, sketchcad::PartSketch{sketch.document().sketch(),
                                   sketchcad::SketchSupport::plane(
                                       sketchcad::SketchPlane::kXy)}},
         {2, sketchcad::PartExtrusion{1, *sketch.document().extrusion_height()}}}};
    const auto built = sketchcad::rebuild_part(current);
    QVERIFY(std::holds_alternative<sketchcad::PartBuild>(built));
    const auto& shape = std::get<sketchcad::PartBuild>(built).body.shape;
    std::optional<sketchcad::EdgeReference> vertical;
    for (TopExp_Explorer it(shape, TopAbs_EDGE); it.More() && !vertical; it.Next())
      if (auto described = sketchcad::describe_straight_edge(shape, it.Current());
          described && (*described)[2] == 0 && (*described)[5] == 1)
        vertical = described;
    QVERIFY(vertical);
    const QVariantList reference{(*vertical)[0], (*vertical)[1], (*vertical)[2],
                                 (*vertical)[3], (*vertical)[4], (*vertical)[5]};
    const auto revision = sketch.document().revision();
    QVERIFY(!part.begin_fillet_edges(QVariantList{}));
    QVERIFY(!part.previewing());
    QVERIFY(!part.begin_fillet_edges(QVariantList{QVariantList{0, 0, 0, 0, 0}}));
    QVERIFY(!part.previewing());
    QVERIFY(!part.begin_fillet_edges(
        QVariantList{QVariantList{0, 0, 0, 0, 0, QStringLiteral("x")}}));
    QVERIFY(!part.previewing());
    // A well-formed but unresolvable reference enters preview like begin_fillet.
    QVERIFY(!part.begin_fillet_edges(QVariantList{QVariantList{0.5, 0, 0, 0.5, 0, 1}}));
    QVERIFY(part.previewing());
    QVERIFY(!part.can_confirm());
    part.cancel();
    QCOMPARE(part.volume(), original);
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(part.begin_fillet_edges(QVariantList{reference}));
    QVERIFY(part.can_confirm());
    QVERIFY(part.volume() < original);
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(!part.preview_fillet(1000));
    QVERIFY(!part.can_confirm());
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(part.preview_fillet(1));
    QVERIFY(part.confirm());
    QVERIFY(part.volume() < original);
    const double filleted_volume = part.volume();
    const QString fillet_id =
        part.features().last().toMap().value("id").toString();
    const auto* stored = std::get_if<sketchcad::PartFilletEdges>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(stored);
    const auto original_edges = stored->edges;
    QCOMPARE(original_edges.size(), std::size_t(1));
    QVERIFY(part.set_fillet_radius(fillet_id, 2));
    QVERIFY(part.volume() < filleted_volume);
    const auto* edited = std::get_if<sketchcad::PartFilletEdges>(
        &sketch.document().part_definition()->features.back().operation);
    QVERIFY(edited);
    QCOMPARE(edited->edges, original_edges);
    QVERIFY(sketch.undo());
    QVERIFY(sketch.undo());
    QVERIFY(std::abs(part.volume() - original) < 1e-4);
    QVERIFY(sketch.redo());
    QVERIFY(part.volume() < original);
  }
  void edge_selection_is_transient_and_toggleable() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    const auto revision = sketch.document().revision();
    const sketchcad::PartDefinition current{
        {{1, sketchcad::PartSketch{sketch.document().sketch(),
                                   sketchcad::SketchSupport::plane(
                                       sketchcad::SketchPlane::kXy)}},
         {2, sketchcad::PartExtrusion{1, *sketch.document().extrusion_height()}}}};
    const auto built = sketchcad::rebuild_part(current);
    QVERIFY(std::holds_alternative<sketchcad::PartBuild>(built));
    const auto& shape = std::get<sketchcad::PartBuild>(built).body.shape;
    std::vector<sketchcad::EdgeReference> references;
    for (TopExp_Explorer it(shape, TopAbs_EDGE); it.More(); it.Next())
      if (auto described = sketchcad::describe_straight_edge(shape, it.Current()))
        references.push_back(*described);
    QVERIFY(references.size() >= 2);
    const auto& first = references.front();
    const auto& second = references.back();
    const QVariantList first_ref{first[0], first[1], first[2], first[3], first[4], first[5]};
    const QVariantList second_ref{second[0], second[1], second[2], second[3], second[4], second[5]};

    QVERIFY(!part.toggle_edge(QVariantList{}));
    QVERIFY(!part.toggle_edge(QVariantList{QVariantList{0, 0, 0}}));
    QVERIFY(!part.toggle_edge(
        QVariantList{QVariantList{0, 0, 0, 0, 0, QStringLiteral("x")}}));
    QCOMPARE(part.selected_edge_count(), 0);
    QVERIFY(part.toggle_edge(first_ref));
    QVERIFY(part.toggle_edge(second_ref));
    QCOMPARE(part.selected_edge_count(), 2);
    QCOMPARE(part.selected_edges().size(), 2);
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(!part.previewing());
    QVERIFY(part.toggle_edge(first_ref));
    QCOMPARE(part.selected_edge_count(), 1);
    QCOMPARE(part.selected_edges().front().toList(), second_ref);

    part.clear_edges();
    QCOMPARE(part.selected_edge_count(), 0);
    QVERIFY(!part.begin_selected_fillet());
    QVERIFY(!part.previewing());
    QVERIFY(!part.error().isEmpty());
    QCOMPARE(sketch.document().revision(), revision);

    QVERIFY(part.toggle_edge(first_ref));
    const double original = part.volume();
    QVERIFY(part.begin_selected_fillet());
    QVERIFY(part.can_confirm());
    QVERIFY(part.volume() < original);
    QCOMPARE(part.selected_edge_count(), 1);
    part.cancel();
    QVERIFY(!part.previewing());
    QCOMPARE(part.selected_edge_count(), 1);
    QCOMPARE(sketch.document().revision(), revision);

    QVERIFY(part.begin_selected_fillet());
    QVERIFY(part.confirm());
    QCOMPARE(part.selected_edge_count(), 0);
    QVERIFY(sketch.document().revision() != revision);
    QVERIFY(sketch.undo());
    QVERIFY(part.has_extrusion());
    QVERIFY(std::abs(part.volume() - original) < 1e-4);
    QCOMPARE(part.selected_edge_count(), 0);
    QVERIFY(part.toggle_edge(first_ref));
    QCOMPARE(part.selected_edge_count(), 1);
    QVERIFY(sketch.redo());
    QCOMPARE(part.selected_edge_count(), 0);
  }
  void base_plane_change_preserves_existing_geometry() {
    SketchController sketch;
    PartController part(sketch);
    rectangle(sketch);
    const auto revision = sketch.document().revision();
    const auto before = sketch.document().sketch().entities().size();
    QVERIFY(before > 0);
    QVERIFY(!part.add_base_sketch(QStringLiteral("xz")));
    QCOMPARE(sketch.document().revision(), revision);
    QCOMPARE(sketch.document().sketch().entities().size(), before);
    QVERIFY(!sketch.document().part_definition());
  }
  void explicit_plane_actions_choose_the_sketch_frame() {
    SketchController sketch;
    PartController part(sketch);
    ProjectSession session(sketch);
    // Base planes are explicit: XZ extrudes toward -Y instead of +Z.
    QVERIFY(part.add_base_sketch(QStringLiteral("xz")));
    // The base feature keeps a stable ID, so assert the stored support instead.
    QVERIFY(sketch.document().part_definition());
    QCOMPARE(std::get<sketchcad::PartSketch>(
                 sketch.document().part_definition()->features.front().operation)
                 .support,
             sketchcad::SketchSupport::plane(sketchcad::SketchPlane::kXz));
    QCOMPARE(part.active_sketch(),
             QString::number(sketch.document().part_definition()->features.front().id));
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.confirm());
    const double base_volume = part.volume();
    QVERIFY(base_volume > 0);
    // A body plane on the existing solid keeps the same volume, a different axis.
    QVERIFY(part.add_body_sketch(QStringLiteral("right")));
    const auto side = part.active_sketch();
    const auto revision = sketch.document().revision();
    sketch.set_tool("circle");
    for (const QPointF p : {sketch.screen_of(0, 0), sketch.screen_of(3, 0)}) {
      sketch.press(p.x(), p.y()); sketch.release(p.x(), p.y());
    }
    QVERIFY(part.begin_cut(side));
    QVERIFY(part.can_confirm());
    QCOMPARE(sketch.document().revision(), revision + 1);
    QVERIFY(part.confirm());
    // The side hole removes a radius-3 cylinder along the right-face normal.
    const double removed = base_volume - part.volume();
    // A radius-3 cylinder bored along the right-face normal through the body.
    QVERIFY(removed > 0);
    QVERIFY(std::abs(removed - 9 * std::acos(-1.) * 50) < 1e-2);
    // Illegal combinations are rejected without touching history.
    const auto after_cut = sketch.document().revision();
    QVERIFY(!part.add_base_sketch(QStringLiteral("yz")));
    QVERIFY(!part.add_body_sketch(QStringLiteral("diagonal")));
    QCOMPARE(sketch.document().revision(), after_cut);
    QCOMPARE(part.error(), QStringLiteral("profile_unsupported_support"));
    // Frames survive save/open.
    QTemporaryDir dir;
    const auto url = QUrl::fromLocalFile(dir.filePath("frames.sketchcad"));
    session.request_save_as(); session.accept_file(url);
    QVERIFY(!session.dirty());
    SketchController reopened;
    PartController reopened_part(reopened);
    ProjectSession reopened_session(reopened);
    reopened_session.request_open(); reopened_session.accept_file(url);
    QVERIFY(std::abs(reopened_part.volume() - part.volume()) < 1e-4);
    const auto& features = reopened.document().part_definition()->features;
    QCOMPARE(std::get<sketchcad::PartSketch>(features.front().operation).support,
             sketchcad::SketchSupport::plane(sketchcad::SketchPlane::kXz));
    // Find the body-supported sketch and check its frame survived the roundtrip.
    bool found_right = false;
    for (const auto& feature : features)
      if (const auto* s = std::get_if<sketchcad::PartSketch>(&feature.operation))
        if (s->support.is_body() && s->support.face == sketchcad::BodyFace::kRight)
          found_right = true;
    QVERIFY(found_right);
    QVERIFY(std::holds_alternative<sketchcad::PartExtrusion>(features[1].operation));
    const auto extrusion_id = features[1].id;
    for (const auto& feature : features)
      if (const auto* s = std::get_if<sketchcad::PartSketch>(&feature.operation))
        if (s->support.is_body()) QCOMPARE(s->support.support, extrusion_id);
  }
  void bounded_cut_preview_depth_commit_and_reopen() {
    SketchController sketch;
    PartController part(sketch);
    ProjectSession session(sketch);
    rectangle(sketch);
    QVERIFY(part.begin_preview());
    QVERIFY(part.preview_height(16));
    QVERIFY(part.confirm());
    const double base = part.volume();
    QVERIFY(part.add_top_sketch());
    const auto top = part.active_sketch();
    sketch.set_tool("circle");
    for (const QPointF p : {sketch.screen_of(0, 0), sketch.screen_of(3, 0)}) {
      sketch.press(p.x(), p.y()); sketch.release(p.x(), p.y());
    }
    const auto revision = sketch.document().revision();
    QVERIFY(!part.begin_cut_depth(top, 0));
    QVERIFY(!part.previewing());
    QVERIFY(part.begin_cut_depth(top, 2));
    QVERIFY(part.previewing());
    QCOMPARE(part.preview_kind(), QStringLiteral("cut_depth"));
    QCOMPARE(part.cut_depth(), 2.);
    QVERIFY(part.can_confirm());
    const double depth2 = part.volume();
    QVERIFY(depth2 < base - 20);
    QVERIFY(part.preview_cut_depth(4));
    QCOMPARE(part.cut_depth(), 4.);
    QVERIFY(part.volume() < depth2);
    for (const double depth : {0., -1., std::numeric_limits<double>::quiet_NaN(),
                               std::numeric_limits<double>::infinity(), 100.}) {
      QVERIFY(!part.preview_cut_depth(depth));
      QVERIFY(!part.can_confirm());
    }
    QCOMPARE(sketch.document().revision(), revision);
    part.cancel();
    QCOMPARE(part.volume(), base);
    QVERIFY(part.begin_cut_depth(top, 2));
    QVERIFY(part.can_confirm());
    QVERIFY(part.confirm());
    QVERIFY(part.volume() < base);
    QVERIFY(sketch.undo());
    QCOMPARE(part.volume(), base);
    QVERIFY(sketch.redo());
    QVERIFY(part.volume() < base);
    QTemporaryDir dir;
    const auto url = QUrl::fromLocalFile(dir.filePath("bounded.sketchcad"));
    session.request_save_as(); session.accept_file(url);
    QVERIFY(!session.dirty());
    SketchController reopened;
    PartController reopened_part(reopened);
    ProjectSession reopened_session(reopened);
    reopened_session.request_open(); reopened_session.accept_file(url);
    QVERIFY(std::abs(reopened_part.volume() - part.volume()) < 1e-4);
    const auto& features = reopened.document().part_definition()->features;
    QCOMPARE(std::get<sketchcad::PartBoundedCut>(features.back().operation).depth, 2.);
    QVERIFY(reopened_part.features().back().toMap()["title"].toString().contains("2"));
  }

  void gear_generator_builds_a_body_and_is_undoable() {
    SketchController sketch;
    PartController part(sketch);
    QVERIFY(part.can_add_gear());
    QVERIFY(part.add_gear(18, 1.5, 14, 12.4, 22, 2));
    QVERIFY(part.has_extrusion());
    QVERIFY(!part.can_add_gear());
    QCOMPARE(int(part.features().size()), 8);
    QVERIFY(part.volume() > 1000);
    QVERIFY(!part.add_gear(18, 1.5, 14, 12.4, 22, 2));
    QVERIFY(!part.error().isEmpty());
    QVERIFY(sketch.undo());
    QVERIFY(!part.has_extrusion());
    QVERIFY(part.can_add_gear());
    QVERIFY(sketch.redo());
    QVERIFY(part.has_extrusion());
    QVERIFY(part.volume() > 1000);
  }

  void gear_generator_rejects_invalid_parameters_and_nonempty_sketch() {
    SketchController sketch;
    PartController part(sketch);
    const int before = int(part.features().size());
    QVERIFY(!part.add_gear(7, 1.5, 14, 12.4, 22, 2));
    QVERIFY(!part.error().isEmpty());
    QVERIFY(part.can_add_gear());
    QCOMPARE(int(part.features().size()), before);
    rectangle(sketch);
    QVERIFY(!part.can_add_gear());
    QVERIFY(!part.add_gear(18, 1.5, 14, 12.4, 22, 2));
    QVERIFY(!part.has_extrusion());
  }
};

QTEST_MAIN(PartControllerTest)
#include "part_controller_test.moc"
