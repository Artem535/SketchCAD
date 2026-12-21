#include "photo_render_controller.h"

#include <QDir>
#include <QFile>
#include <QMetaObject>
#include <QUrl>
#include <QUuid>

#include "house/house_controller.h"

PhotoRenderWorker::PhotoRenderWorker(HouseController* house) : house_(house) {}

void PhotoRenderWorker::run(quint64 generation, int width, int height,
                            int samples, const QString& backend) {
  if (!house_) {
    emit finished(generation, false, QStringLiteral("house controller unavailable"),
                  QString());
    return;
  }
  const QString scene_path =
      QDir(QDir::tempPath())
          .filePath(QStringLiteral("sketchcad-final-photo-%1.json")
                        .arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
  bool exported = false;
  QMetaObject::invokeMethod(
      house_,
      [this, &scene_path, &exported]() {
        exported = house_->export_render_scene(scene_path);
      },
      Qt::BlockingQueuedConnection);
  if (!exported) {
    QFile::remove(scene_path);
    emit finished(generation, false, QStringLiteral("cannot export render scene"),
                  QString());
    return;
  }
  const QString image =
      house_->render_photo_image(scene_path, width, height, samples, backend);
  QFile::remove(scene_path);
  if (image.isEmpty()) {
    emit finished(generation, false, QStringLiteral("photo render failed"),
                  QString());
    return;
  }
  emit finished(generation, true, QString(), image);
}

PhotoRenderController::PhotoRenderController(HouseController& house,
                                             QObject* parent)
    : QObject(parent), house_(house) {
  worker_ = new PhotoRenderWorker(&house_);
  worker_->moveToThread(&thread_);
  connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
  connect(worker_, &PhotoRenderWorker::finished, this,
          &PhotoRenderController::worker_finished, Qt::QueuedConnection);
  thread_.start();
}

PhotoRenderController::~PhotoRenderController() {
  thread_.quit();
  thread_.wait();
}

void PhotoRenderController::render(int width, int height, int samples,
                                   const QString& backend) {
  if (running_) return;
  generation_++;
  running_ = true;
  error_.clear();
  emit changed();
  const quint64 generation = generation_;
  QMetaObject::invokeMethod(
      worker_,
      [worker = worker_, generation, width, height, samples, backend]() {
        worker->run(generation, width, height, samples, backend);
      },
      Qt::QueuedConnection);
}

void PhotoRenderController::cancel() {
  if (!running_) return;
  generation_++;
  running_ = false;
  error_ = QStringLiteral("photo render cancelled");
  emit changed();
}

void PhotoRenderController::worker_finished(quint64 generation, bool ok,
                                            const QString& error,
                                            const QString& image_url) {
  if (generation != generation_ || !running_) return;
  running_ = false;
  error_ = error;
  if (ok) image_url_ = image_url;
  emit changed();
}

bool PhotoRenderController::save(const QString& path) {
  if (image_url_.isEmpty()) return false;
  const int comma = image_url_.indexOf(',');
  if (comma < 0) return false;
  const QByteArray bytes = QByteArray::fromBase64(
      image_url_.mid(comma + 1).toLatin1());
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly)) return false;
  return file.write(bytes) == bytes.size();
}
