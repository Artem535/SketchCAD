#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <string_view>

#include "galaxy_speaker.h"
#include "sketchcad/assembly_interference.h"
#include "sketchcad/project_io.h"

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
