#include "galaxy_speaker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>
#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <string_view>
#include <vector>

#include "sketchcad/assembly_geometry.h"
#include "sketchcad/assembly_interference.h"
#include "sketchcad/project_io.h"
#include "sketchcad/sketch.h"
#include "sketchcad/sketch_view.h"

class GalaxySpeakerTest : public QObject {
  Q_OBJECT
 private:
  galaxy::SpeakerBuildOptions options() const {
    const QString assets =
        QStringLiteral(SKETCHCAD_SOURCE_DIR) + "/assets/galaxy_speakers";
    galaxy::SpeakerBuildOptions value;
    value.base_script_path = assets + "/enclosure-v3-fixed.scad";
    value.galaxy_image_path = assets + "/galaxy.png";
    value.star_image_path = assets + "/star.png";
    value.font_path = assets + "/Audiowide-Regular.ttf";
    return value;
  }

 private slots:
  void builds_pair_and_writes_artifacts() {
    auto built = galaxy::build_galaxy_speaker_pair(options());
    if (const auto* error = std::get_if<QString>(&built))
      QFAIL(qPrintable(*error));
    const auto& pair = std::get<galaxy::SpeakerPair>(built);
    QVERIFY(pair.base_bodies == 8);
    QVERIFY(pair.inlay_bodies == 28);
    QVERIFY(pair.grille_bodies == 2);
    QVERIFY(pair.pocket_count == 10);
    QVERIFY(pair.honeycomb_cells > 0);
    QCOMPARE(pair.bodies.size(), pair.build.bodies.size());
    QCOMPARE(pair.bodies.size(), std::size_t(38));
    const auto panel_count = [&](const QString& prefix) {
      int count = 0;
      for (const auto& named : pair.bodies)
        if (named.name.startsWith(prefix + QLatin1Char(' '))) ++count;
      return count;
    };
    QCOMPARE(panel_count(QStringLiteral("L S1 left galaxy")), 7);
    QCOMPARE(panel_count(QStringLiteral("L S1 right star")), 2);
    QCOMPARE(panel_count(QStringLiteral("L S2 left star")), 2);
    QCOMPARE(panel_count(QStringLiteral("L S2 right star")), 2);
    QCOMPARE(panel_count(QStringLiteral("R S1 left star")), 2);
    QCOMPARE(panel_count(QStringLiteral("R S1 right galaxy")), 7);
    QCOMPARE(panel_count(QStringLiteral("R S2 left star")), 2);
    QCOMPARE(panel_count(QStringLiteral("R S2 right star")), 2);
    QCOMPARE(panel_count(QStringLiteral("L S1 right galaxy")), 0);
    QCOMPARE(panel_count(QStringLiteral("R S1 left galaxy")), 0);
    const auto shape_for = [&](const QString& name) {
      for (const auto& named : pair.bodies) {
        if (named.name != name) continue;
        for (std::size_t index = 0; index < pair.build.body_ids.size();
             ++index)
          if (pair.build.body_ids[index] == named.id)
            return pair.build.bodies[index].shape;
      }
      return TopoDS_Shape{};
    };
    const std::vector<sketchcad::AssemblyCheckShape> checked{
        {shape_for(QStringLiteral("L Grille")), true},
        {shape_for(QStringLiteral("L Baffle")), true},
        {shape_for(QStringLiteral("R Grille")), true},
        {shape_for(QStringLiteral("R Baffle")), true}};
    QVERIFY(checked[0].shape.IsNull() == false);
    QVERIFY(checked[1].shape.IsNull() == false);
    QVERIFY(checked[2].shape.IsNull() == false);
    QVERIFY(checked[3].shape.IsNull() == false);
    QVERIFY(sketchcad::find_assembly_interference(checked).empty());
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString error;
    QVERIFY2(galaxy::write_speaker_pair_artifacts(pair, dir.path(), &error),
             qPrintable(error));
    QVERIFY(QFileInfo(dir.filePath("galaxy_pair.sketchcad")).size() > 0);
    QVERIFY(QFileInfo(dir.filePath("galaxy_pair.3mf")).size() > 0);
    QVERIFY(QFileInfo(dir.filePath("galaxy_pair_all.stl")).size() > 0);
    QFile project_file(dir.filePath("galaxy_pair.sketchcad"));
    QVERIFY(project_file.open(QIODevice::ReadOnly));
    const QByteArray project_bytes = project_file.readAll();
    const auto decoded = sketchcad::decode_project(
        std::string_view(project_bytes.constData(), project_bytes.size()));
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& project = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(project.part.has_value());
    QVERIFY(*project.part == pair.definition);
  }

  void builds_separate_models_and_assembly_with_print_set() {
    auto built = galaxy::build_galaxy_assembly(options());
    if (const auto* error = std::get_if<QString>(&built))
      QFAIL(qPrintable(*error));
    const auto& assembly = std::get<galaxy::GalaxyAssembly>(built);
    QCOMPARE(assembly.models.size(), std::size_t(19));
    QCOMPARE(assembly.components.size(), std::size_t(60));

    const QStringList keys{
        QStringLiteral("Section1_GalaxyLeft"),
        QStringLiteral("Section1_GalaxyRight"),
        QStringLiteral("Section2"),
        QStringLiteral("Baffle"),
        QStringLiteral("Port"),
        QStringLiteral("Grille"),
        QStringLiteral("GalaxyInlay1"),
        QStringLiteral("GalaxyInlay2"),
        QStringLiteral("GalaxyInlay3"),
        QStringLiteral("GalaxyInlay4"),
        QStringLiteral("GalaxyInlay5"),
        QStringLiteral("GalaxyInlay6"),
        QStringLiteral("GalaxyInlay7"),
        QStringLiteral("StarInlay1"),
        QStringLiteral("StarInlay2"),
        QStringLiteral("StarInlay3"),
        QStringLiteral("StarInlay4"),
        QStringLiteral("StarInlay5"),
        QStringLiteral("StarInlay6")};
    QCOMPARE(static_cast<int>(assembly.models.size()), keys.size());
    for (int index = 0; index < keys.size(); ++index)
      QCOMPARE(assembly.models[std::size_t(index)].key, keys.at(index));

    std::map<QString, int> expected_instances{
        {QStringLiteral("Section1_GalaxyLeft"), 1},
        {QStringLiteral("Section1_GalaxyRight"), 1},
        {QStringLiteral("Section2"), 2},
        {QStringLiteral("Baffle"), 2},
        {QStringLiteral("Port"), 2},
        {QStringLiteral("Grille"), 2}};
    for (int index = 1; index <= 7; ++index)
      expected_instances[QStringLiteral("GalaxyInlay%1").arg(index)] = 2;
    for (int index = 1; index <= 6; ++index)
      expected_instances[QStringLiteral("StarInlay%1").arg(index)] = 6;

    const auto center = [](const std::array<double, 6>& bounds) {
      return std::array<double, 3>{(bounds[0] + bounds[3]) / 2.0,
                                   (bounds[1] + bounds[4]) / 2.0,
                                   (bounds[2] + bounds[5]) / 2.0};
    };
    const auto near = [](double a, double b, double tolerance = 1e-4) {
      return std::abs(a - b) <= tolerance;
    };
    for (const auto& model : assembly.models) {
      QVERIFY(sketchcad::valid_part_definition(model.definition));
      QVERIFY(!model.build.body.shape.IsNull());
      QCOMPARE(model.build.bodies.size(), std::size_t(1));
      QCOMPARE(model.bodies.size(), std::size_t(1));
      QCOMPARE(model.instances, expected_instances.at(model.key));
      QCOMPARE(model.file_name, model.key + QStringLiteral(".sketchcad"));
      QVERIFY(model.definition.assembly.models.empty());
    }
    for (std::size_t index = 0; index < 5; ++index) {
      const auto point = center(assembly.models[index].build.body.bounds);
      QVERIFY(near(point[0], 0.0) && near(point[1], 0.0) &&
              near(point[2], 0.0));
    }
    for (std::size_t index = 0; index < 3; ++index) {
      const auto& bounds = assembly.models[index].build.body.bounds;
      QVERIFY(near(bounds[3] - bounds[0], 210.0));
      QVERIFY(near(bounds[4] - bounds[1], 210.0));
      QVERIFY(near(bounds[5] - bounds[2], 150.0));
    }
    QCOMPARE(assembly.honeycomb_cells, 771);
    const auto& grille_bounds = assembly.models[5].build.body.bounds;
    QVERIFY(near(grille_bounds[0], -105.0) && near(grille_bounds[3], 105.0));
    QVERIFY(near(grille_bounds[1], -105.0) && near(grille_bounds[4], 105.0));
    QVERIFY(near(grille_bounds[2], 0.0) && near(grille_bounds[5], 6.0));
    int through_cuts = 0;
    int bounded_cuts = 0;
    sketchcad::FeatureId wordmark_sketch = 0;
    for (const auto& feature : assembly.models[5].definition.features) {
      if (const auto* cut =
              std::get_if<sketchcad::PartThroughCut>(&feature.operation)) {
        ++through_cuts;
        wordmark_sketch = cut->sketch;
      }
      if (std::holds_alternative<sketchcad::PartBoundedCut>(feature.operation))
        ++bounded_cuts;
    }
    QCOMPARE(through_cuts, 2);
    QCOMPARE(bounded_cuts, 0);
    const sketchcad::PartSketch* wordmark = nullptr;
    for (const auto& feature : assembly.models[5].definition.features) {
      if (feature.id != wordmark_sketch) continue;
      wordmark = std::get_if<sketchcad::PartSketch>(&feature.operation);
      break;
    }
    QVERIFY(wordmark != nullptr);
    const auto wordmark_bounds = sketchcad::bounds(wordmark->sketch);
    QVERIFY(wordmark_bounds.has_value());
    QVERIFY(near((wordmark_bounds->min.y + wordmark_bounds->max.y) / 2.0, -87.5,
                 1.0));
    QVERIFY(near((wordmark_bounds->min.x + wordmark_bounds->max.x) / 2.0, 0.0,
                 1.0));
    bool notch_outline = false;
    for (const auto& feature : assembly.models[5].definition.features) {
      const auto* sketch =
          std::get_if<sketchcad::PartSketch>(&feature.operation);
      if (sketch == nullptr) continue;
      int line_count = 0;
      for (const auto& entity : sketch->sketch.entities()) {
        if (std::holds_alternative<sketchcad::SketchLine>(entity.second))
          ++line_count;
      }
      if (line_count == 8) notch_outline = true;
    }
    QVERIFY(notch_outline);
    for (std::size_t index = 6; index < 19; ++index) {
      const auto point = center(assembly.models[index].build.body.bounds);
      QVERIFY(near(point[0], 0.0) && near(point[1], 0.0) &&
              near(point[2], 0.0));
      const auto& bounds = assembly.models[index].build.body.bounds;
      QVERIFY(near(bounds[5] - bounds[2], 1.8));
    }
    std::vector<double> star_widths;
    for (std::size_t index = 13; index < 19; ++index) {
      const auto& bounds = assembly.models[index].build.body.bounds;
      star_widths.push_back(bounds[3] - bounds[0]);
    }
    QVERIFY(star_widths[0] > star_widths[1]);
    QVERIFY(star_widths[1] > star_widths[2]);
    QVERIFY(star_widths[3] > star_widths[4]);
    QVERIFY(star_widths[4] > star_widths[5]);
    QVERIFY(near(star_widths[0], 56.0, 0.6));
    QVERIFY(near(star_widths[3], 46.3, 0.6));
    QVERIFY(near(star_widths[5], 26.0, 0.6));

    QVERIFY(assembly.definition.features.empty());
    QVERIFY(sketchcad::valid_part_definition(assembly.definition));
    QCOMPARE(assembly.definition.assembly.models.size(), std::size_t(60));
    QCOMPARE(assembly.definition.assembly.next_model_id, std::uint64_t(61));
    std::vector<int> counts(19, 0);
    for (std::size_t index = 0; index < assembly.components.size(); ++index) {
      const auto& component = assembly.components[index];
      QVERIFY(component.model_index < assembly.models.size());
      ++counts[component.model_index];
      QVERIFY(!component.name.isEmpty());
      const auto& stored = assembly.definition.assembly.models[index];
      QCOMPARE(QString::fromStdString(stored.name), component.name);
      QCOMPARE(QString::fromStdString(stored.path),
               QStringLiteral("galaxy_models/%1")
                   .arg(assembly.models[component.model_index].file_name));
      QVERIFY(stored.translation == component.translation);
      QVERIFY(stored.rotation == component.rotation);
      QVERIFY(stored.visible);
    }
    for (std::size_t index = 0; index < counts.size(); ++index)
      QCOMPARE(counts[index], assembly.models[index].instances);

    const auto panel_count = [&](const QString& prefix) {
      int count = 0;
      for (const auto& component : assembly.components)
        if (component.name.startsWith(prefix + QLatin1Char(' '))) ++count;
      return count;
    };
    QCOMPARE(panel_count(QStringLiteral("L S1 left galaxy")), 7);
    QCOMPARE(panel_count(QStringLiteral("L S1 right star")), 6);
    QCOMPARE(panel_count(QStringLiteral("L S2 left star")), 6);
    QCOMPARE(panel_count(QStringLiteral("L S2 right star")), 6);
    QCOMPARE(panel_count(QStringLiteral("R S1 left star")), 6);
    QCOMPARE(panel_count(QStringLiteral("R S1 right galaxy")), 7);
    QCOMPARE(panel_count(QStringLiteral("R S2 left star")), 6);
    QCOMPARE(panel_count(QStringLiteral("R S2 right star")), 6);
    QCOMPARE(panel_count(QStringLiteral("L S1 right galaxy")), 0);
    QCOMPARE(panel_count(QStringLiteral("R S1 left galaxy")), 0);

    const QStringList star_panels{
        QStringLiteral("L S1 right"), QStringLiteral("L S2 left"),
        QStringLiteral("L S2 right"), QStringLiteral("R S1 left"),
        QStringLiteral("R S2 left"), QStringLiteral("R S2 right")};
    for (const QString& panel : star_panels) {
      std::vector<std::array<double, 3>> rotations;
      for (const auto& component : assembly.components) {
        if (!component.name.startsWith(panel + QStringLiteral(" star ")))
          continue;
        if (std::find(rotations.begin(), rotations.end(),
                      component.rotation) == rotations.end())
          rotations.push_back(component.rotation);
      }
      QCOMPARE(static_cast<int>(rotations.size()), 6);
    }

    std::vector<TopoDS_Shape> world_shapes(assembly.components.size());
    std::vector<sketchcad::AssemblyCheckShape> checks;
    checks.reserve(assembly.components.size());
    for (std::size_t index = 0; index < assembly.components.size(); ++index) {
      const auto& component = assembly.components[index];
      const auto& model = assembly.models[component.model_index];
      const auto moved = sketchcad::place_assembly_shape(
          model.build.body.shape, model.build.body.bounds,
          component.translation, component.rotation);
      QVERIFY(moved);
      world_shapes[index] = *moved;
      checks.push_back(sketchcad::AssemblyCheckShape{*moved, true});
    }
    const auto world_bounds = [&](const QString& name) {
      for (std::size_t index = 0; index < assembly.components.size(); ++index)
        if (assembly.components[index].name == name)
          return sketchcad::shape_bounds(world_shapes[index]);
      return std::optional<std::array<double, 6>>{};
    };
    const auto check_bounds = [&](const QString& name,
                                  const std::array<double, 6>& expected) {
      const auto actual = world_bounds(name);
      if (!actual) return false;
      for (std::size_t index = 0; index < expected.size(); ++index)
        if (!near((*actual)[index], expected[index], 1e-3)) return false;
      return true;
    };
    QVERIFY(check_bounds(QStringLiteral("L Section1 GalaxyLeft"),
                         {-225, 0, 0, -15, 210, 150}));
    QVERIFY(check_bounds(QStringLiteral("R Section1 GalaxyRight"),
                         {15, 0, 0, 225, 210, 150}));
    QVERIFY(check_bounds(QStringLiteral("L Section2"),
                         {-225, 0, 150, -15, 210, 300}));
    QVERIFY(check_bounds(QStringLiteral("R Section2"),
                         {15, 0, 150, 225, 210, 300}));
    QVERIFY(check_bounds(QStringLiteral("L Baffle"),
                         {-225, 0, -12, -15, 210, 0}));
    QVERIFY(check_bounds(QStringLiteral("R Baffle"),
                         {15, 0, -12, 225, 210, 0}));
    QVERIFY(check_bounds(QStringLiteral("L Grille"),
                         {-225, 0, -18, -15, 210, -12}));
    QVERIFY(check_bounds(QStringLiteral("R Grille"),
                         {15, 0, -18, 225, 210, -12}));

    const auto overlaps = sketchcad::find_assembly_interference(checks);
    for (const auto& overlap : overlaps)
      qWarning().nospace()
          << "overlap " << assembly.components[overlap.first].name.toUtf8()
          << " / " << assembly.components[overlap.second].name.toUtf8()
          << " volume=" << overlap.volume;
    QVERIFY2(overlaps.empty(),
             "Separate Galaxy models must not overlap in the assembly");

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString error;
    QVERIFY2(galaxy::write_galaxy_assembly_artifacts(assembly, dir.path(), &error),
             qPrintable(error));
    QVERIFY(QFileInfo(dir.filePath(QStringLiteral("galaxy_assembly.sketchcad")))
                .size() > 0);
    QVERIFY(QFileInfo(dir.filePath(QStringLiteral("galaxy_models.3mf"))).size() >
            0);
    QCOMPARE(QDir(dir.filePath(QStringLiteral("galaxy_models")))
                 .entryList({QStringLiteral("*.sketchcad")}, QDir::Files)
                 .size(),
             19);
    QCOMPARE(QDir(dir.filePath(QStringLiteral("galaxy_models_stl")))
                 .entryList({QStringLiteral("*.stl")}, QDir::Files)
                 .size(),
             19);
    QFile assembly_file(dir.filePath(QStringLiteral("galaxy_assembly.sketchcad")));
    QVERIFY(assembly_file.open(QIODevice::ReadOnly));
    const QByteArray assembly_bytes = assembly_file.readAll();
    QVERIFY(assembly_bytes.contains("\"version\":33"));
    const auto decoded_assembly = sketchcad::decode_project(
        std::string_view(assembly_bytes.constData(), assembly_bytes.size()));
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded_assembly));
    const auto& assembly_project =
        std::get<sketchcad::ProjectData>(decoded_assembly);
    QVERIFY(assembly_project.part.has_value());
    QVERIFY(*assembly_project.part == assembly.definition);
    for (const auto& model : assembly.models) {
      QFile model_file(
          dir.filePath(QStringLiteral("galaxy_models/%1").arg(model.file_name)));
      QVERIFY(model_file.open(QIODevice::ReadOnly));
      const QByteArray bytes = model_file.readAll();
      QVERIFY(!bytes.contains("\"version\":33"));
      const auto decoded = sketchcad::decode_project(
          std::string_view(bytes.constData(), bytes.size()));
      QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
      const auto& project = std::get<sketchcad::ProjectData>(decoded);
      QVERIFY(project.part.has_value());
      QVERIFY(*project.part == model.definition);
    }
    QFile manifest_file(
        dir.filePath(QStringLiteral("galaxy_models_stl/manifest.csv")));
    QVERIFY(manifest_file.open(QIODevice::ReadOnly));
    const QString manifest = QString::fromUtf8(manifest_file.readAll());
    const auto manifest_line = [&](const QString& key) {
      for (const QString& line : manifest.split(QLatin1Char('\n')))
        if (line.startsWith(key + QLatin1Char(','))) return line;
      return QString();
    };
    QVERIFY(manifest_line(QStringLiteral("Section1_GalaxyLeft")).endsWith(
        QStringLiteral(",1")));
    QVERIFY(manifest_line(QStringLiteral("Section2")).endsWith(
        QStringLiteral(",2")));
    QVERIFY(manifest_line(QStringLiteral("Grille")).endsWith(
        QStringLiteral(",2")));
    QVERIFY(manifest_line(QStringLiteral("Plaque")).isEmpty());
    QVERIFY(manifest_line(QStringLiteral("GalaxyInlay1")).endsWith(
        QStringLiteral(",2")));
    for (int index = 1; index <= 6; ++index)
      QVERIFY(manifest_line(QStringLiteral("StarInlay%1").arg(index))
                  .endsWith(QStringLiteral(",6")));
  }

  void builds_grille_and_writes_artifacts() {
    auto built = galaxy::build_galaxy_grille(options());
    if (const auto* error = std::get_if<QString>(&built))
      QFAIL(qPrintable(*error));
    const auto& grille = std::get<galaxy::GrillePart>(built);
    QVERIFY(grille.grille_bodies == 1);
    QVERIFY(grille.inlay_bodies == 1);
    QVERIFY(grille.honeycomb_cells > 0);
    QVERIFY(grille.pocket_count == 1);
    QCOMPARE(grille.bodies.size(), grille.build.bodies.size());
    QCOMPARE(grille.build.bodies.size(), std::size_t(2));
    const auto& body = grille.build.bodies.front();
    QVERIFY(std::abs(body.bounds[0] + 105.0) < 1e-5);
    QVERIFY(std::abs(body.bounds[1] + 105.0) < 1e-5);
    QVERIFY(std::abs(body.bounds[2]) < 1e-5);
    QVERIFY(std::abs(body.bounds[3] - 105.0) < 1e-5);
    QVERIFY(std::abs(body.bounds[4] - 105.0) < 1e-5);
    QVERIFY(std::abs(body.bounds[5] - 6.0) < 1e-5);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QString error;
    QVERIFY2(galaxy::write_grille_artifacts(grille, dir.path(), &error),
             qPrintable(error));
    QVERIFY(QFileInfo(dir.filePath("galaxy_grille.sketchcad")).size() > 0);
    QVERIFY(QFileInfo(dir.filePath("galaxy_grille.3mf")).size() > 0);
    QVERIFY(QFileInfo(dir.filePath("galaxy_grille_all.stl")).size() > 0);
    QFile project_file(dir.filePath("galaxy_grille.sketchcad"));
    QVERIFY(project_file.open(QIODevice::ReadOnly));
    const QByteArray project_bytes = project_file.readAll();
    const auto decoded = sketchcad::decode_project(
        std::string_view(project_bytes.constData(), project_bytes.size()));
    QVERIFY(std::holds_alternative<sketchcad::ProjectData>(decoded));
    const auto& project = std::get<sketchcad::ProjectData>(decoded);
    QVERIFY(project.part.has_value());
    QVERIFY(*project.part == grille.definition);
  }
};

QTEST_MAIN(GalaxySpeakerTest)
#include "galaxy_speaker_test.moc"
