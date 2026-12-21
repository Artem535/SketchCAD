#include "photo/photo_render_backend.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>

#include <QStringList>

#include <algorithm>

#ifdef SKETCHCAD_WITH_MITSUBA_EMBED
#include "photo/mitsuba_embed.h"
#endif

namespace sketchcad::photo {
namespace {

QString image_data_url(const QString& path, QString* error) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    if (error) *error = QStringLiteral("cannot read photo render: ") + path;
    return {};
  }
  const QByteArray bytes = file.readAll();
  if (bytes.isEmpty()) {
    if (error) *error = QStringLiteral("empty photo render: ") + path;
    return {};
  }
  return QStringLiteral("data:image/png;base64,") +
         QString::fromLatin1(bytes.toBase64());
}

QString source_root() {
#ifdef SKETCHCAD_SOURCE_DIR
  return QStringLiteral(SKETCHCAD_SOURCE_DIR);
#else
  return {};
#endif
}

class BlenderPhotoRenderBackend final : public PhotoRenderBackend {
 public:
  BlenderPhotoRenderBackend() {
    executable_ = qEnvironmentVariable("SKETCHCAD_BLENDER").trimmed();
    script_ = qEnvironmentVariable("SKETCHCAD_BLENDER_SCRIPT").trimmed();
#ifdef SKETCHCAD_BLENDER_EXECUTABLE
    if (executable_.isEmpty())
      executable_ = QStringLiteral(SKETCHCAD_BLENDER_EXECUTABLE);
#endif
#ifdef SKETCHCAD_BLENDER_SCRIPT
    if (script_.isEmpty())
      script_ = QStringLiteral(SKETCHCAD_BLENDER_SCRIPT);
#endif
  }

  QString name() const override { return QStringLiteral("blender"); }

  QString render(const QString& scene_path, const PhotoRenderOptions& options,
                 QString* error) override {
    const QString image_path = QDir(QDir::tempPath())
                                   .filePath(QStringLiteral("sketchcad-photo-%1.png")
                                                 .arg(QUuid::createUuid().toString(
                                                     QUuid::WithoutBraces)));
    const QString assets = source_root() + QStringLiteral("/assets");
    QProcess process;
    process.start(executable_,
                  {QStringLiteral("--background"),
                   QStringLiteral("--factory-startup"),
                   QStringLiteral("--python"), script_, QStringLiteral("--"),
                   QStringLiteral("--scene"), scene_path,
                   QStringLiteral("--output"), image_path,
                   QStringLiteral("--assets-root"), assets,
                   QStringLiteral("--hdri"),
                   assets +
                       QStringLiteral("/hdri/kloofendal_48d_partly_cloudy_puresky_4k.hdr"),
                   QStringLiteral("--width"), QString::number(options.width),
                   QStringLiteral("--height"), QString::number(options.height),
                   QStringLiteral("--samples"), QString::number(options.samples)});
    if (!process.waitForStarted(5000) ||
        !process.waitForFinished(180000) ||
        process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) {
      QFile::remove(image_path);
      if (error) *error = QStringLiteral("Blender photo backend failed");
      return {};
    }
    const QString result = image_data_url(image_path, error);
    QFile::remove(image_path);
    return result;
  }

 private:
  QString executable_;
  QString script_;
};

class LuxCorePhotoRenderBackend final : public PhotoRenderBackend {
 public:
  LuxCorePhotoRenderBackend() {
    python_ = qEnvironmentVariable("SKETCHCAD_LUXCORE_PYTHON").trimmed();
    script_ = qEnvironmentVariable("SKETCHCAD_LUXCORE_SCRIPT").trimmed();
    if (python_.isEmpty()) {
      const QString root = source_root();
      if (!root.isEmpty())
        python_ = root + QStringLiteral("/build/luxcore-venv/bin/python");
    }
    if (script_.isEmpty()) {
      const QString root = source_root();
      if (!root.isEmpty())
        script_ = root + QStringLiteral("/tools/luxcore/render_house_scene.py");
    }
  }

  QString name() const override { return QStringLiteral("luxcore"); }

  QString render(const QString& scene_path, const PhotoRenderOptions& options,
                 QString* error) override {
    if (python_.isEmpty() || !QFileInfo::exists(python_) ||
        script_.isEmpty() || !QFileInfo::exists(script_)) {
      if (error) *error = QStringLiteral("LuxCore Python environment is not configured");
      return {};
    }
    const QString image_path = QDir(QDir::tempPath())
                                   .filePath(QStringLiteral("sketchcad-luxcore-%1.png")
                                                 .arg(QUuid::createUuid().toString(
                                                     QUuid::WithoutBraces)));
    QProcess process;
    process.start(python_,
                  {script_, QStringLiteral("--scene"), scene_path,
                   QStringLiteral("--output"), image_path,
                   QStringLiteral("--assets-root"),
                   source_root() + QStringLiteral("/assets"),
                   QStringLiteral("--width"), QString::number(options.width),
                   QStringLiteral("--height"), QString::number(options.height),
                   QStringLiteral("--seconds"), QString::number(options.seconds)});
    if (!process.waitForStarted(5000) ||
        !process.waitForFinished(180000) ||
        process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) {
      QFile::remove(image_path);
      if (error) *error = QStringLiteral("LuxCore photo backend failed");
      return {};
    }
    const QString result = image_data_url(image_path, error);
    QFile::remove(image_path);
    return result;
  }

 private:
  QString python_;
  QString script_;
};

class MitsubaPhotoRenderBackend final : public PhotoRenderBackend {
 public:
  MitsubaPhotoRenderBackend() {
    python_ = qEnvironmentVariable("SKETCHCAD_MITSUBA_PYTHON").trimmed();
    script_ = qEnvironmentVariable("SKETCHCAD_MITSUBA_SCRIPT").trimmed();
    if (python_.isEmpty()) {
      const QString root = source_root();
      if (!root.isEmpty())
        python_ = root + QStringLiteral("/build/mitsuba-venv/bin/python");
    }
    if (script_.isEmpty()) {
      const QString root = source_root();
      if (!root.isEmpty())
        script_ = root + QStringLiteral("/tools/mitsuba/render_house_scene.py");
    }
  }

  QString name() const override { return QStringLiteral("mitsuba"); }

  QString render(const QString& scene_path, const PhotoRenderOptions& options,
                 QString* error) override {
    if (python_.isEmpty() || !QFileInfo::exists(python_) ||
        script_.isEmpty() || !QFileInfo::exists(script_)) {
      if (error) *error = QStringLiteral("Mitsuba Python environment is not configured");
      return {};
    }
    const QString image_path = QDir(QDir::tempPath())
                                   .filePath(QStringLiteral("sketchcad-mitsuba-%1.png")
                                                 .arg(QUuid::createUuid().toString(
                                                     QUuid::WithoutBraces)));
    QProcess process;
    process.start(python_,
                  {script_, QStringLiteral("--scene"), scene_path,
                   QStringLiteral("--output"), image_path,
                   QStringLiteral("--assets-root"),
                   source_root() + QStringLiteral("/assets"),
                   QStringLiteral("--width"), QString::number(options.width),
                   QStringLiteral("--height"), QString::number(options.height),
                   QStringLiteral("--samples"), QString::number(options.samples)});
    if (!process.waitForStarted(5000) ||
        !process.waitForFinished(180000) ||
        process.exitStatus() != QProcess::NormalExit ||
        process.exitCode() != 0) {
      QFile::remove(image_path);
      if (error) *error = QStringLiteral("Mitsuba photo backend failed");
      return {};
    }
    const QString result = image_data_url(image_path, error);
    QFile::remove(image_path);
    return result;
  }

 private:
  QString python_;
  QString script_;
};

#ifdef SKETCHCAD_WITH_MITSUBA_EMBED
class MitsubaEmbeddedPhotoRenderBackend final : public PhotoRenderBackend {
 public:
  MitsubaEmbeddedPhotoRenderBackend() {
    python_ = qEnvironmentVariable("SKETCHCAD_MITSUBA_PYTHON").trimmed();
    script_ = qEnvironmentVariable("SKETCHCAD_MITSUBA_SCRIPT").trimmed();
    if (python_.isEmpty()) {
      const QString root = source_root();
      if (!root.isEmpty())
        python_ = root + QStringLiteral("/build/mitsuba-venv/bin/python");
    }
    if (script_.isEmpty()) {
      const QString root = source_root();
      if (!root.isEmpty())
        script_ = root + QStringLiteral("/tools/mitsuba/render_house_scene.py");
    }
  }

  QString name() const override { return QStringLiteral("mitsuba-embedded"); }

  QString render(const QString& scene_path, const PhotoRenderOptions& options,
                 QString* error) override {
    if (python_.isEmpty() || !QFileInfo::exists(python_) ||
        script_.isEmpty() || !QFileInfo::exists(script_)) {
      if (error) *error = QStringLiteral("Mitsuba Python environment is not configured");
      return {};
    }
    QTemporaryDir directory;
    if (!directory.isValid()) {
      if (error) *error = QStringLiteral("cannot create Mitsuba temporary directory");
      return {};
    }
    const QString xml_path = directory.filePath(QStringLiteral("house.xml"));
    const QString export_path = directory.filePath(QStringLiteral("export.png"));
    const int samples = std::max(options.samples, 128);
    QProcess exporter;
    exporter.start(python_,
                   {script_, QStringLiteral("--scene"), scene_path,
                    QStringLiteral("--output"), export_path,
                    QStringLiteral("--export-xml"), xml_path,
                    QStringLiteral("--assets-root"),
                    source_root() + QStringLiteral("/assets"),
                    QStringLiteral("--width"), QString::number(options.width),
                    QStringLiteral("--height"), QString::number(options.height),
                    QStringLiteral("--samples"), QString::number(samples)});
    if (!exporter.waitForStarted(5000) ||
        !exporter.waitForFinished(180000) ||
        exporter.exitStatus() != QProcess::NormalExit ||
        exporter.exitCode() != 0) {
      if (error) *error = QStringLiteral("Mitsuba scene export failed");
      return {};
    }
    const QString image_path = directory.filePath(QStringLiteral("house.png"));
    QString render_error;
    if (!render_mitsuba_xml(xml_path, image_path, &render_error)) {
      if (error) *error = render_error;
      return {};
    }
    return image_data_url(image_path, error);
  }

 private:
  QString python_;
  QString script_;
};
#endif

}  // namespace

std::unique_ptr<PhotoRenderBackend> make_photo_render_backend(QString* error) {
  const QString choice =
      qEnvironmentVariable("SKETCHCAD_PHOTO_BACKEND").trimmed().toLower();
  if (choice == QStringLiteral("luxcore"))
    return std::make_unique<LuxCorePhotoRenderBackend>();
  if (choice == QStringLiteral("mitsuba"))
    return std::make_unique<MitsubaPhotoRenderBackend>();
  if (choice == QStringLiteral("mitsuba-embedded")) {
#ifdef SKETCHCAD_WITH_MITSUBA_EMBED
    return std::make_unique<MitsubaEmbeddedPhotoRenderBackend>();
#else
    if (error)
      *error = QStringLiteral("mitsuba-embedded backend is not compiled into this build");
    return nullptr;
#endif
  }
  if (choice.isEmpty() || choice == QStringLiteral("blender"))
    return std::make_unique<BlenderPhotoRenderBackend>();
  if (error) *error = QStringLiteral("unknown photo backend: ") + choice;
  return nullptr;
}

}  // namespace sketchcad::photo
