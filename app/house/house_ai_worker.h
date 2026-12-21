#pragma once

#include <QObject>
#include <QString>

#include <functional>
#include <optional>
#include <string>

// Runs the house photo/text plan in a worker thread: converts the attached
// image to a data URL, sends the request-local facade tool schema through the
// OpenAI-compatible provider and returns the single set_facade_parameters
// arguments object. All Qt Network work stays off the GUI thread.
class HouseAiWorker : public QObject {
  Q_OBJECT
 public:
  using SnapshotProvider = std::function<std::optional<std::string>(
      const std::string& plan_json)>;
  void set_snapshot_provider(SnapshotProvider provider) {
    snapshot_provider_ = std::move(provider);
  }
  Q_INVOKABLE void run(const QString& goal, const QString& image_path,
                       quint64 generation, const QString& base_url,
                       const QString& model, const QString& api_key,
                       const QString& reasoning_effort);
 private:
  SnapshotProvider snapshot_provider_;

 signals:
  void progress(quint64 generation, const QString& line);
  void token(quint64 generation, const QString& content,
             const QString& reasoning);
  void finished(quint64 generation, bool ok, const QString& error,
                const QString& arguments_json, const QString& declaration,
                const QString& text);
};
