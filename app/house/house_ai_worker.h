#pragma once

#include <QObject>
#include <QString>

#include <functional>
#include <string>

#include "house/house_ai_types.h"

// Runs the house agent in a worker thread: converts the attached image to a
// data URL, sends the house tool schema through the OpenAI-compatible provider
// and returns the final validated plan/declaration. All Qt Network work stays
// off the GUI thread.
class HouseAiWorker : public QObject {
  Q_OBJECT
 public:
  using ApplyProvider = std::function<sketchcad::house_ai::HouseAiApplyResult(
      const sketchcad::house_ai::HouseAiState&)>;
  void set_apply_provider(ApplyProvider provider) {
    apply_provider_ = std::move(provider);
  }
  Q_INVOKABLE void run(const QString& goal, const QString& image_path,
                       quint64 generation, const QString& base_url,
                       const QString& model, const QString& api_key,
                       const QString& reasoning_effort, int max_rounds,
                       int judge_samples);
 private:
  ApplyProvider apply_provider_;

 signals:
  void progress(quint64 generation, const QString& line);
  void token(quint64 generation, const QString& content,
             const QString& reasoning);
  void finished(quint64 generation, bool ok, const QString& error,
                const QString& arguments_json, const QString& declaration,
                const QString& text);
};
