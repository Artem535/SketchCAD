#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QGuiApplication>
#include <QTextStream>

#include "galaxy_speaker.h"
#include "sketchcad/project_io.h"

namespace {
QString source_root() { return QStringLiteral(SKETCHCAD_SOURCE_DIR); }
}  // namespace

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  QCoreApplication::setApplicationName(QStringLiteral("SketchCAD Galaxy build"));
  QTextStream err(stderr);
  QTextStream out(stdout);

  QString output_dir;
  QString asset_dir = source_root() + QStringLiteral("/assets/galaxy_speakers");
  QString check_path;
  const QStringList arguments = QCoreApplication::arguments();
  for (int index = 1; index < arguments.size(); ++index) {
    if (arguments[index] == QStringLiteral("--out") && index + 1 < arguments.size())
      output_dir = arguments[++index];
    else if (arguments[index] == QStringLiteral("--assets") &&
             index + 1 < arguments.size())
      asset_dir = arguments[++index];
    else if (arguments[index] == QStringLiteral("--check") &&
             index + 1 < arguments.size())
      check_path = arguments[++index];
  }
  if (!check_path.isEmpty()) {
    QFile file(check_path);
    if (!file.open(QIODevice::ReadOnly)) {
      err << "cannot open " << check_path << '\n';
      return 1;
    }
    const QByteArray bytes = file.readAll();
    const auto decoded = sketchcad::decode_project(
        std::string_view(bytes.constData(), bytes.size()));
    if (std::holds_alternative<sketchcad::ProjectData>(decoded)) {
      out << "decoded features="
          << std::get<sketchcad::ProjectData>(decoded).part->features.size()
          << '\n';
      return 0;
    }
    err << "decode failed: "
        << int(std::get<sketchcad::ProjectError>(decoded)) << '\n';
    return 1;
  }
  if (output_dir.isEmpty()) {
    err << "usage: galaxy_speaker_builder --out <dir> [--assets <dir>]\n";
    return 2;
  }

  galaxy::SpeakerBuildOptions options;
  options.base_script_path = QDir(asset_dir).filePath(
      QStringLiteral("enclosure-v3-fixed.scad"));
  options.galaxy_image_path =
      QDir(asset_dir).filePath(QStringLiteral("galaxy.png"));
  options.star_image_path =
      QDir(asset_dir).filePath(QStringLiteral("star.png"));
  options.font_path =
      QDir(asset_dir).filePath(QStringLiteral("Audiowide-Regular.ttf"));
  const QString print_profile_path =
      QDir(asset_dir).filePath(QStringLiteral("bambu_p1s_print_profile.json"));

  auto built = galaxy::build_galaxy_assembly(options);
  if (const auto* error = std::get_if<QString>(&built)) {
    err << "assembly build failed: " << *error << '\n';
    return 1;
  }
  const auto& assembly = std::get<galaxy::GalaxyAssembly>(built);
  out << "models=" << assembly.models.size()
      << " components=" << assembly.components.size()
      << " base_instances=" << assembly.base_instances
      << " inlay_instances=" << assembly.inlay_instances
      << " grille_instances=" << assembly.grille_instances
      << " honeycomb_cells=" << assembly.honeycomb_cells << '\n';
  QString error;
  if (!galaxy::write_galaxy_assembly_artifacts(
          assembly, output_dir, print_profile_path, &error)) {
    err << "assembly write failed: " << error << '\n';
    return 1;
  }
  out << "wrote " << output_dir << '\n';
  return 0;
}
