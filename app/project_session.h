#pragma once
#include <QObject>
#include <QUrl>

#include <functional>
#include <optional>

#include "project_file.h"
#include "sketchcad/document.h"
#include "sketchcad/house_levels.h"
class SketchController;
class RecoveryCoordinator;
class ProjectSession : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString display_name READ display_name NOTIFY changed)
  Q_PROPERTY(QUrl file_url READ file_url NOTIFY changed)
  Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
  Q_PROPERTY(bool busy READ busy NOTIFY changed)
 public:
  explicit ProjectSession(SketchController&, QObject* parent = nullptr);
  QString display_name() const;
  QUrl file_url() const { return file_url_; }
  // Informational source written into recovery checkpoints.
  QUrl recovery_source() const;
  bool dirty() const;
  bool busy() const;
  // Null keeps the F01 behaviour without recovery checkpoints.
  void set_recovery(RecoveryCoordinator*);
  // The House plugin supplies the floor-plan data for save/recovery and
  // receives it after open, new-project and recovery installs.
  using HouseExport = std::function<std::optional<sketchcad::HouseProject>()>;
  using HouseImport =
      std::function<void(const std::optional<sketchcad::HouseProject>&)>;
  void set_house_export(HouseExport export_house);
  void set_house_import(HouseImport import_house);
  std::optional<sketchcad::HouseProject> current_house_project() const;
  Q_INVOKABLE void request_restore(const QString& session_id);
  Q_INVOKABLE void request_new();
  Q_INVOKABLE void request_open();
  Q_INVOKABLE void request_save();
  Q_INVOKABLE void request_save_as();
  Q_INVOKABLE void request_close();
  Q_INVOKABLE void answer_unsaved(const QString& choice);
  Q_INVOKABLE void accept_file(const QUrl& url);
  Q_INVOKABLE void cancel_file();
 signals:
  void changed();
  void ask_unsaved();
  void choose_open();
  void choose_save(QUrl suggested_url);
  void close_ready();
  void error(QString key);
  void document_replaced();

 private:
  enum class Action { kNone, kNew, kOpen, kSave, kSaveAs, kClose, kRestore };
  enum class Phase { kIdle, kConfirm, kOpen, kSave };
  void request(Action);
  void proceed();
  void save(const QUrl&);
  void finish();
  void fail(project_file::Error);
  void fail(const QString& key);
  // Deletes the current recovery checkpoint before the document is replaced
  // or closed; false reports the failure and keeps the current project.
  bool retire_for_replacement();
  void restore();
  QUrl suggested_save_url() const;
  SketchController& controller_;
  sketchcad::Document& document_;
  QUrl file_url_;
  RecoveryCoordinator* recovery_ = nullptr;
  bool recovered_ = false;  // Restored from a checkpoint, not yet saved.
  QUrl recovered_from_;
  QString restore_id_;
  HouseExport house_export_;
  HouseImport house_import_;
  std::optional<sketchcad::HouseProject> house_;
  Action pending_ = Action::kNone;
  Phase phase_ = Phase::kIdle;
};
