#pragma once

#include <QObject>
#include <QString>

#include <atomic>
#include <string>

#include "sketchcad/ai_provider.h"
#include "sketchcad/part_definition.h"

class HouseController;
class MaterialsController;
class PartController;

// Runs the coordinator and its profile agents in one worker thread. House and
// part agents keep their own prompts/tools; this worker only executes the
// coordinator's high-level delegations and returns their results.
class CoordinatorWorker : public QObject {
  Q_OBJECT
 public:
  CoordinatorWorker(HouseController* house, PartController* part,
                    MaterialsController* materials);
  void begin_run() { cancelled_.store(false); }
  void request_cancel() { cancelled_.store(true); }
  Q_INVOKABLE void run(const QString& goal, const QString& image_path,
                       quint64 generation, const QString& base_url,
                       const QString& model, const QString& api_key,
                       const QString& reasoning_effort,
                       const QString& workspace,
                       const sketchcad::PartDefinition& part_context,
                       const std::vector<sketchcad::ProviderMessage>& history,
                       const QString& material_context, int max_rounds,
                       int judge_samples);

 signals:
  void progress(quint64 generation, const QString& line);
  void token(quint64 generation, const QString& content,
             const QString& reasoning);
  void finished(quint64 generation, bool ok, const QString& error,
                const QString& text);
  void workspaceRequested(const QString& workspace);
  void photoReady(quint64 generation, const QString& data_url);

 private:
  HouseController* house_;
  PartController* part_;
  MaterialsController* materials_;
  std::atomic<bool> cancelled_{false};
};
