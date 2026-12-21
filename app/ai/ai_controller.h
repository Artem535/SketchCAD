#pragma once

#include <QMetaType>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QThread>
#include <QTimer>
#include <QVariantList>

#include <memory>

#include "sketchcad/model_builder.h"
#include "sketchcad/part_definition.h"

class PartController;
class SketchController;
class AiSettings;

struct AiBuildResult {
  bool ok = false;
  bool done = false;
  QString text;
  QString notes;
  QStringList errors;
  sketchcad::PartDefinition definition;
  sketchcad::ModelObservation observation;
};
Q_DECLARE_METATYPE(AiBuildResult)
Q_DECLARE_METATYPE(sketchcad::PartDefinition)

class AiWorker : public QObject {
  Q_OBJECT
 public:
  Q_INVOKABLE void run(const QString& goal, const QString& image_path,
                       quint64 generation,
                       const sketchcad::PartDefinition& context,
                       const QString& conversation, const QString& base_url,
                       const QString& model, const QString& api_key);

 signals:
  void finished(quint64 generation, AiBuildResult result);
  void progress(quint64 generation, QString line);
  void token(quint64 generation, QString content, QString reasoning);
  void preview(quint64 generation, AiBuildResult result);
};

class AiController : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool running READ running NOTIFY changed)
  Q_PROPERTY(bool previewing READ previewing NOTIFY changed)
  Q_PROPERTY(bool can_apply READ can_apply NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString text READ text NOTIFY changed)
  Q_PROPERTY(QVariantList features READ features NOTIFY changed)
  Q_PROPERTY(QStringList steps READ steps NOTIFY changed)
  Q_PROPERTY(QVariantList conversation READ conversation NOTIFY changed)
  Q_PROPERTY(QString streamingText READ streamingText NOTIFY changed)

 public:
  explicit AiController(PartController& part, AiSettings* settings = nullptr,
                        QObject* parent = nullptr);
  ~AiController() override;

  bool running() const { return running_; }
  bool previewing() const;
  bool can_apply() const;
  QString status() const { return status_; }
  QString error() const { return error_; }
  QString text() const { return has_result_ ? result_.text : QString{}; }
  QVariantList features() const;
  QStringList steps() const { return steps_; }
  QVariantList conversation() const { return conversation_; }
  QString streamingText() const { return streaming_text_; }

  Q_INVOKABLE void run(const QString& goal,
                       const QString& image_path = QString{});
  Q_INVOKABLE bool has_clipboard_image() const;
  Q_INVOKABLE QString clipboard_image_path() const;
  Q_INVOKABLE void apply();
  Q_INVOKABLE void cancel();
  Q_INVOKABLE void clear_conversation();
  // Replaces the history without starting a request. Ignored while running
  // so a streamed reply can never be rewritten by a concurrent workspace.
  Q_INVOKABLE void set_conversation(const QVariantList& conversation);

 signals:
  void changed();

 private:
  void finished(quint64 generation, AiBuildResult result);
  void progress(quint64 generation, const QString& line);
  void token(quint64 generation, const QString& content,
             const QString& reasoning);
  void flush_stream();
  void preview(quint64 generation, AiBuildResult result);

  PartController& part_;
  std::unique_ptr<AiSettings> owned_settings_;
  AiSettings* settings_ = nullptr;
  QThread thread_;
  AiWorker* worker_ = nullptr;
  quint64 generation_ = 0;
  bool running_ = false;
  bool has_result_ = false;
  bool live_preview_ = false;
  AiBuildResult result_;
  QStringList steps_;
  QString status_;
  QString error_;
  QVariantList conversation_;
  QString streaming_text_;
  QString pending_stream_;
  QTimer stream_timer_;
};
