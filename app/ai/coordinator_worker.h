#pragma once

#include <QObject>
#include <QString>

#include <string>

#include "sketchcad/part_definition.h"

class HouseController;
class PartController;

// Runs the coordinator and its profile agents in one worker thread. House and
// part agents keep their own prompts/tools; this worker only executes the
// coordinator's high-level delegations and returns their results.
class CoordinatorWorker : public QObject {
  Q_OBJECT
 public:
  CoordinatorWorker(HouseController* house, PartController* part);
  Q_INVOKABLE void run(const QString& goal, const QString& image_path,
                       quint64 generation, const QString& base_url,
                       const QString& model, const QString& api_key,
                       const QString& reasoning_effort,
                       const QString& workspace,
                       const sketchcad::PartDefinition& part_context);

 signals:
  void progress(quint64 generation, const QString& line);
  void finished(quint64 generation, bool ok, const QString& error,
                const QString& text);
  void workspaceRequested(const QString& workspace);

 private:
  HouseController* house_;
  PartController* part_;
};
