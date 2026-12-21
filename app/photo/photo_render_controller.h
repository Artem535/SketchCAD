#pragma once

#include <QObject>
#include <QString>
#include <QThread>

class HouseController;

class PhotoRenderWorker : public QObject {
  Q_OBJECT
 public:
  explicit PhotoRenderWorker(HouseController* house);
  Q_INVOKABLE void run(quint64 generation, int width, int height, int samples,
                       const QString& backend);

 signals:
  void finished(quint64 generation, bool ok, const QString& error,
                const QString& image_url);

 private:
  HouseController* house_;
};

// Asynchronous Mitsuba final-photo render for the Render workspace. The
// controller owns the worker thread; the result is a PNG data URL.
class PhotoRenderController : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool running READ running NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString image_url READ image_url NOTIFY changed)

 public:
  explicit PhotoRenderController(HouseController& house,
                                 QObject* parent = nullptr);
  ~PhotoRenderController() override;

  bool running() const { return running_; }
  QString error() const { return error_; }
  QString image_url() const { return image_url_; }

  Q_INVOKABLE void render(int width, int height, int samples,
                          const QString& backend = QString());
  Q_INVOKABLE void cancel();
  Q_INVOKABLE bool save(const QString& path);

 signals:
  void changed();

 private:
  void worker_finished(quint64 generation, bool ok, const QString& error,
                       const QString& image_url);

  HouseController& house_;
  QThread thread_;
  PhotoRenderWorker* worker_ = nullptr;
  quint64 generation_ = 0;
  bool running_ = false;
  QString error_;
  QString image_url_;
};
