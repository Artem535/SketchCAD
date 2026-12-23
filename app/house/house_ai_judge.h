#pragma once

#include <QJsonObject>

#include <functional>
#include <string>
#include <vector>

#include "sketchcad/ai_provider.h"

namespace sketchcad::house_ai {

// Result of comparing a rendered house with the supplied reference image.
struct HouseAiJudgeResult {
  bool ok = false;
  std::string error;
  double score = -1.0;
  // Structural similarity only (massing, storeys/attic, roof, openings,
  // porch/terrace); materials, colour and landscaping are deliberately ignored.
  double structure_score = -1.0;
  std::string geometry;
  std::string materials;
  QJsonObject parsed;
  QJsonObject samples;
  std::string raw;
  // Programmatic invariants that the vision judge did not see. A non-empty
  // list forces geometry=off in parsed, see house-geometry-audit.adoc.
  std::vector<std::string> geometry_issues;
};

// Runs the vision judge `samples` times, keeps the median score and conservative
// ok/off statuses (off wins a tie), and takes issues/next_changes from the
// sample nearest the median score (no cross-sample union).
using HouseAiJudgeProgress = std::function<void(const std::string&)>;
using HouseAiJudgeToken = std::function<void(std::string, std::string)>;

HouseAiJudgeResult judge_house_render(
    sketchcad::AiProvider& provider, const std::string& reference_data_url,
    const std::string& render_data_url, const std::string& declaration,
    int samples = 3, HouseAiJudgeProgress progress = {},
    HouseAiJudgeToken token = {});

}  // namespace sketchcad::house_ai
