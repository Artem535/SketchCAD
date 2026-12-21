#pragma once

#include <QObject>
#include <QString>
#include <QThread>

class AiSettings;
class CoordinatorWorker;
class HouseController;
class MaterialsController;
class PartController;

// Common application chat controller. It always talks to the coordinator and
// delegates to existing house/part agents; it does not choose an agent by the
// active workspace.
class CoordinatorController : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool running READ running NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString text READ text NOTIFY changed)
  Q_PROPERTY(bool previewing READ previewing NOTIFY changed)
  Q_PROPERTY(bool can_apply READ can_apply NOTIFY changed)
  Q_PROPERTY(QString photo_url READ photo_url NOTIFY changed)
  Q_PROPERTY(QString streaming_text READ streaming_text NOTIFY changed)

 public:
  CoordinatorController(HouseController& house, PartController& part,
                        MaterialsController* materials,
                        AiSettings* settings = nullptr,
                        QObject* parent = nullptr);
  ~CoordinatorController() override;

  bool running() const { return running_; }
  QString status() const { return status_; }
  QString error() const { return error_; }
  QString text() const { return text_; }
  bool previewing() const;
  bool can_apply() const;
  QString photo_url() const { return photo_url_; }
  QString streaming_text() const { return streaming_text_; }

  Q_INVOKABLE void run(const QString& goal,
                       const QString& image_path = QString());
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void apply_part();
  Q_INVOKABLE void set_workspace(const QString& workspace);
  Q_INVOKABLE void set_conversation(const QVariantList& conversation);
  Q_INVOKABLE void clear();

 signals:
  void changed();
  void finished(quint64 generation, bool ok, const QString& error,
                const QString& text);
  void workspaceRequested(const QString& workspace);

 private:
  void worker_finished(quint64 generation, bool ok, const QString& error,
                       const QString& text);
  void worker_progress(quint64 generation, const QString& line);
  void worker_workspace(const QString& workspace);
  void worker_photo(quint64 generation, const QString& data_url);
  void worker_token(quint64 generation, const QString& content,
                    const QString& reasoning);

  HouseController& house_;
  PartController& part_;
  MaterialsController* materials_ = nullptr;
  AiSettings* settings_ = nullptr;
  QVariantList conversation_;
  QThread thread_;
  CoordinatorWorker* worker_ = nullptr;
  quint64 generation_ = 0;
  bool running_ = false;
  QString workspace_;
  QString status_;
  QString error_;
  QString text_;
  QString photo_url_;
  QString streaming_text_;
};
