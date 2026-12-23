#include "house/house_ai_review.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "house/house_ai_judge.h"

namespace sketchcad::house_ai {
namespace {

bool judge_statuses_ok(const QJsonObject& judge) {
  return judge.value(QStringLiteral("geometry")).toString() ==
             QStringLiteral("ok") &&
         judge.value(QStringLiteral("roof")).toString() ==
             QStringLiteral("ok") &&
         judge.value(QStringLiteral("openings")).toString() ==
             QStringLiteral("ok");
}

std::string next_goal(double score, const QJsonObject& judge) {
  QString text = QStringLiteral(
      "Continue improving the loaded house; preserve what is "
      "correct. Previous judge score: %1/100.\nDefects:\n")
      .arg(score, 0, 'f', 1);
  text += QStringLiteral("Status: geometry=%1 roof=%2 openings=%3.\n")
              .arg(judge.value(QStringLiteral("geometry")).toString(),
                   judge.value(QStringLiteral("roof")).toString(),
                   judge.value(QStringLiteral("openings")).toString());
  const QJsonArray structural_issues =
      judge.value(QStringLiteral("structure_issues")).toArray();
  const QJsonArray issues = structural_issues.isEmpty()
                                ? judge.value(QStringLiteral("issues")).toArray()
                                : structural_issues;
  for (const QJsonValue& issue : issues)
    text += QStringLiteral("- ") + issue.toString() + QLatin1Char('\n');
  text += QStringLiteral("Required changes:\n");
  const QJsonArray structural_changes =
      judge.value(QStringLiteral("structure_next_changes")).toArray();
  const QJsonArray changes = structural_changes.isEmpty()
                                 ? judge.value(QStringLiteral("next_changes")).toArray()
                                 : structural_changes;
  for (const QJsonValue& change : changes)
    text += QStringLiteral("- ") + change.toString() + QLatin1Char('\n');
  text += QStringLiteral(
      "Focus on structure (massing, storeys/attic, roof, openings, "
      "porch/terrace); materials, colour and landscaping are deferred and "
      "must not block progress. Use set_house_declaration with the complete "
      "house-decl for the revision. Preserve correct lines. State unsupported "
      "details as assumptions. Return DONE.");
  return text.toStdString();
}

}  // namespace

HouseAiReviewer::HouseAiReviewer(
    sketchcad::AiProvider& provider, std::string goal,
    std::vector<std::string> images, HouseAiAgent::ApplyProvider apply,
    int target_score, int max_rounds, int judge_samples, Progress progress,
    Token token, std::optional<HouseAiState> initial_state,
    std::string initial_snapshot)
    : provider_(provider),
      goal_(std::move(goal)),
      images_(std::move(images)),
      apply_(std::move(apply)),
      target_score_(target_score),
      max_rounds_(std::max(1, max_rounds)),
      judge_samples_(std::max(1, judge_samples)),
      progress_(std::move(progress)),
      token_(std::move(token)),
      initial_state_(std::move(initial_state)),
      initial_snapshot_(std::move(initial_snapshot)) {}

HouseAiReviewResult HouseAiReviewer::run() {
  HouseAiReviewResult result;
  HouseAiState best_state;
  std::string best_text;
  QJsonObject best_judge;
  std::string best_snapshot;
  double best_score = -1.0;
  int best_round = 0;
  bool have_best = false;
  std::string current_goal = goal_;
  if (initial_state_ && !initial_state_->declaration.empty() &&
      !initial_snapshot_.empty() && !images_.empty()) {
    if (token_) token_("\n[Судья]\n", "");
    const HouseAiJudgeResult initial = judge_house_render(
        provider_, images_.front(), initial_snapshot_,
        initial_state_->declaration, judge_samples_, progress_, token_);
    if (initial.ok) {
      have_best = true;
      best_round = 0;
      best_state = *initial_state_;
      best_snapshot = initial_snapshot_;
      best_judge = initial.parsed;
      best_score = initial.structure_score >= 0.0 ? initial.structure_score
                                                   : initial.score;
      best_text = "initial";
      if (best_score >= target_score_ && judge_statuses_ok(initial.parsed)) {
        result.ok = true;
        result.reached_target = true;
        if (progress_) progress_("AI: цель достигнута");
        result.best_round = best_round;
        result.best_score = best_score;
        result.best_state = best_state;
        result.best_text = best_text;
        result.summary = "AI-оценка: " +
                         std::to_string(static_cast<int>(best_score)) +
                         "/100, лучший раунд 0, раундов 0";
        apply_(best_state);
        return result;
      }
      current_goal = next_goal(best_score, best_judge);
    }
  }

  for (int round = 1; round <= max_rounds_; ++round) {
    if (progress_) {
      progress_("AI: раунд " + std::to_string(round) + "/" +
                std::to_string(max_rounds_) + " — агент");
    }
    std::string last_snapshot;
    HouseAiReviewRound record;
    record.round = round;
    const sketchcad::AgentProgress step_progress =
        [this](const sketchcad::AgentStep& step) {
          if (!progress_) return;
          std::string line = "Шаг " + std::to_string(step.step) + ": " + step.tool;
          if (!step.ok && !step.error.empty()) line += " — " + step.error;
          progress_(line);
        };
    std::vector<std::string> agent_images = images_;
    if (have_best && !best_snapshot.empty())
      agent_images.push_back(best_snapshot);
    HouseAiAgent agent(provider_, current_goal, agent_images, step_progress,
                       token_);
    agent.set_apply_provider(
        [this, &last_snapshot](const HouseAiState& state) {
          HouseAiApplyResult applied = apply_(state);
          if (applied.ok && applied.snapshot) last_snapshot = *applied.snapshot;
          return applied;
        });
    if (have_best) agent.set_initial_state(best_state);
    const HouseAiAgentResult agent_result = agent.run(60);
    record.declaration = agent_result.declaration;
    record.arguments_json = agent_result.arguments_json;
    record.text = agent_result.text;
    record.errors = agent_result.errors;
    record.snapshot = last_snapshot;
    HouseAiState candidate{agent_result.arguments_json, agent_result.declaration};

    if (images_.empty()) {
      if (!last_snapshot.empty()) {
        have_best = true;
        best_round = round;
        best_state = candidate;
        best_text = agent_result.text;
        best_snapshot = last_snapshot;
        record.score = -1.0;
      } else if (!record.errors.empty()) {
        result.error = record.errors.front();
      }
      result.rounds.push_back(record);
      break;
    }
    if (last_snapshot.empty()) {
      if (!record.errors.empty()) result.error = record.errors.front();
      result.rounds.push_back(record);
      if (have_best) break;
      break;
    }
    if (token_) token_("\n[Судья]\n", "");
    const HouseAiJudgeResult judged = judge_house_render(
        provider_, images_.front(), last_snapshot, agent_result.declaration,
        judge_samples_, progress_, token_);
    record.judge = judged.parsed;
    const double primary_score = judged.structure_score >= 0.0
                                     ? judged.structure_score
                                     : judged.score;
    record.score = primary_score;
    if (!judged.ok) {
      if (result.error.empty()) result.error = judged.error;
      result.rounds.push_back(record);
      if (have_best) break;
      break;
    }
    const bool reached =
        primary_score >= target_score_ && judge_statuses_ok(judged.parsed);
    record.reached_target = reached;
    if (progress_) {
      progress_("AI: оценка рендера " +
                std::to_string(static_cast<int>(primary_score)) + "/100, раунд " +
                std::to_string(round) + ", geometry=" +
                judged.parsed.value(QStringLiteral("geometry")).toString().toStdString() +
                " roof=" +
                judged.parsed.value(QStringLiteral("roof")).toString().toStdString() +
                " openings=" +
                judged.parsed.value(QStringLiteral("openings")).toString().toStdString());
    }
    if (!have_best || primary_score > best_score) {
      have_best = true;
      best_score = primary_score;
      best_round = round;
      best_state = candidate;
      best_text = agent_result.text;
      best_judge = judged.parsed;
      best_snapshot = last_snapshot;
    }
    result.rounds.push_back(record);
    if (reached) {
      result.reached_target = true;
      if (progress_) progress_("AI: цель достигнута");
      break;
    }
    if (round == max_rounds_) break;
    current_goal = next_goal(best_score, best_judge);
  }

  if (!have_best) {
    result.ok = false;
    if (result.error.empty()) result.error = "house agent produced no reviewed render";
    return result;
  }
  result.ok = true;
  result.best_round = best_round;
  result.best_score = best_score;
  result.best_state = best_state;
  result.best_text = best_text;
  if (best_score >= 0.0) {
    result.summary =
        "AI-оценка: " + std::to_string(static_cast<int>(best_score)) +
        "/100, лучший раунд " + std::to_string(best_round) + ", раундов " +
        std::to_string(result.rounds.size());
  } else {
    result.summary =
        "AI-оценка недоступна (нет референса), раундов " +
        std::to_string(result.rounds.size());
  }
  if (!best_snapshot.empty() && progress_)
    progress_("AI: возвращаю лучший дом");
  apply_(best_state);
  return result;
}

}  // namespace sketchcad::house_ai
