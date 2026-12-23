#include "house/house_ai_judge.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QString>
#include <QStringList>

#include <algorithm>
#include <string>
#include <vector>

#include "sketchcad/house_geometry_audit.h"

namespace sketchcad::house_ai {
namespace {

QJsonObject parse_json_object(const std::string& text) {
  const auto first = text.find('{');
  const auto last = text.rfind('}');
  if (first == std::string::npos || last == std::string::npos || last <= first)
    return {};
  const QJsonDocument document = QJsonDocument::fromJson(
      QByteArray::fromStdString(text.substr(first, last - first + 1)));
  return document.isObject() ? document.object() : QJsonObject{};
}

}  // namespace

HouseAiJudgeResult judge_house_render(
    sketchcad::AiProvider& provider, const std::string& reference_data_url,
    const std::string& render_data_url, const std::string& declaration,
    int samples, HouseAiJudgeProgress progress, HouseAiJudgeToken token) {
  HouseAiJudgeResult result;
  if (samples <= 0) samples = 3;
  if (reference_data_url.empty() || render_data_url.empty()) {
    result.error = "reference or render image is missing";
    return result;
  }
  QJsonObject observation;
  observation.insert(QStringLiteral("declaration"),
                     QString::fromStdString(declaration));
  const std::string context =
      QJsonDocument(observation).toJson(QJsonDocument::Compact).toStdString();
  sketchcad::ProviderRequest request(
      "Compare the reference house photo with the current render. Return one "
      "JSON object only: {\"score\":0-100,\"structure_score\":0-100,"
      "\"geometry\":\"ok|off\","
      "\"roof\":\"ok|off\",\"openings\":\"ok|off\","
      "\"materials\":\"ok|off\",\"scene\":\"ok|off\","
      "\"issues\":[\"concrete defect\"],\"next_changes\":["
      "\"concrete change\"],\"structure_issues\":[\"structural defect\"],"
      "\"structure_next_changes\":[\"structural change\"]}.",
      context, "{\"tools\":[]}", {}, {},
      {reference_data_url, render_data_url});
  request.system_prompt =
      "You are a strict architectural evaluator for SketchCAD. Compare the "
      "rendered house with the reference photo. observation_json contains the "
      "final generated house-declaration; use it to verify whether a feature "
      "(porch, quoins, plinth, chimney, openings, roof) exists before reporting "
      "it as missing, but judge visual similarity from the images. Reward "
      "matching plan shape, roof form, openings, proportions, materials and "
      "landscaping. structure_score rates ONLY structure: footprint/massing, "
      "storeys/attic, roof type and proportions, opening count/position/type, "
      "porch/terrace/balcony and chimney. Carport roof form: if the reference's "
      "main gable slope continues over an attached open carport (the typical "
      "gable-carport reference), that continuation is correct and a separate "
      "lower lean-to is off; if the reference clearly shows a separate lean-to, "
      "that is correct. Determine the carport roof form from the reference "
      "image and keep this judgment consistent across rounds. Ignore materials, "
      "colour, texture, "
      "finish, landscaping and lighting in structure_score. score remains the "
      "overall visual similarity. structure_issues/structure_next_changes must "
      "contain only structural defects and fixes; material/colour notes belong "
      "in issues/next_changes. Do not invent details; return valid JSON only.";

  if (token) {
    request.stream_callback = [&token](const sketchcad::ProviderStreamEvent& event) {
      token(event.content, event.reasoning);
    };
  }
  QJsonArray sample_results;
  std::vector<QJsonObject> parsed_samples;
  std::vector<double> scores;
  std::vector<double> structure_scores;
  for (int sample = 0; sample < samples; ++sample) {
    if (progress) {
      progress("Судья: сэмпл " + std::to_string(sample + 1) + "/" +
               std::to_string(samples));
    }
    const sketchcad::ProviderResponse response = provider.complete(request);
    QJsonObject item;
    if (!response.error.empty()) {
      item.insert(QStringLiteral("error"), QString::fromStdString(response.error));
    } else {
      item.insert(QStringLiteral("raw"), QString::fromStdString(response.text));
      QJsonObject parsed = parse_json_object(response.text);
      if (!parsed.isEmpty()) {
        item.insert(QStringLiteral("parsed"), parsed);
        parsed_samples.push_back(parsed);
        if (parsed.value(QStringLiteral("score")).isDouble())
          scores.push_back(parsed.value(QStringLiteral("score")).toDouble());
        if (parsed.value(QStringLiteral("structure_score")).isDouble())
          structure_scores.push_back(
              parsed.value(QStringLiteral("structure_score")).toDouble());
      }
    }
    sample_results.append(item);
    if (progress) {
      const QJsonObject parsed =
          item.value(QStringLiteral("parsed")).toObject();
      std::string detail = "Судья: сэмпл " + std::to_string(sample + 1) + " —";
      if (parsed.value(QStringLiteral("structure_score")).isDouble())
        detail += " structure " +
                  std::to_string(static_cast<int>(
                      parsed.value(QStringLiteral("structure_score")).toDouble()));
      if (parsed.value(QStringLiteral("score")).isDouble())
        detail += " score " +
                  std::to_string(static_cast<int>(
                      parsed.value(QStringLiteral("score")).toDouble()));
      progress(detail);
    }
  }
  result.samples.insert(QStringLiteral("samples"), sample_results);
  if (parsed_samples.empty()) {
    result.error = "judge returned no JSON";
    return result;
  }
  QJsonObject combined;
  if (!scores.empty()) {
    std::sort(scores.begin(), scores.end());
    result.score = scores[scores.size() / 2];
    combined.insert(QStringLiteral("score"), result.score);
  }
  if (!structure_scores.empty()) {
    std::sort(structure_scores.begin(), structure_scores.end());
    result.structure_score = structure_scores[structure_scores.size() / 2];
    combined.insert(QStringLiteral("structure_score"), result.structure_score);
  }
  const QStringList status_fields{QStringLiteral("geometry"), QStringLiteral("roof"),
                                  QStringLiteral("openings"), QStringLiteral("materials"),
                                  QStringLiteral("scene")};
  for (const QString& field : status_fields) {
    int ok = 0, off = 0;
    for (const QJsonObject& sample : parsed_samples) {
      const QString value = sample.value(field).toString();
      if (value == QStringLiteral("ok")) ++ok;
      else if (value == QStringLiteral("off")) ++off;
    }
    const QString status = off >= ok ? QStringLiteral("off") : QStringLiteral("ok");
    combined.insert(field, status);
    if (field == QStringLiteral("geometry")) result.geometry = status.toStdString();
    if (field == QStringLiteral("materials")) result.materials = status.toStdString();
  }
  // Feedback must come from one coherent sample, not the union of
  // contradictory samples. Use the sample whose score is nearest the median.
  std::size_t representative = 0;
  double best_distance = -1.0;
  for (std::size_t index = 0; index < parsed_samples.size(); ++index) {
    const QJsonValue score = parsed_samples[index].value(QStringLiteral("score"));
    if (!score.isDouble()) continue;
    const double distance = std::abs(score.toDouble() - result.score);
    if (best_distance < 0.0 || distance < best_distance) {
      best_distance = distance;
      representative = index;
    }
  }
  const QJsonObject& feedback = parsed_samples[representative];
  combined.insert(QStringLiteral("issues"),
                  feedback.value(QStringLiteral("issues")).toArray());
  combined.insert(QStringLiteral("next_changes"),
                  feedback.value(QStringLiteral("next_changes")).toArray());
  if (result.structure_score >= 0.0) {
    std::size_t structure_representative = representative;
    double structure_distance = -1.0;
    for (std::size_t index = 0; index < parsed_samples.size(); ++index) {
      const QJsonValue value =
          parsed_samples[index].value(QStringLiteral("structure_score"));
      if (!value.isDouble()) continue;
      const double distance =
          std::abs(value.toDouble() - result.structure_score);
      if (structure_distance < 0.0 || distance < structure_distance) {
        structure_distance = distance;
        structure_representative = index;
      }
    }
    const QJsonObject& structural = parsed_samples[structure_representative];
    combined.insert(
        QStringLiteral("structure_issues"),
        structural.value(QStringLiteral("structure_issues")).toArray());
    combined.insert(
        QStringLiteral("structure_next_changes"),
        structural.value(QStringLiteral("structure_next_changes")).toArray());
  }
  const HouseGeometryAudit audit = audit_house_declaration(declaration);
  if (audit.compiled && !audit.issues.empty()) {
    QJsonArray geometry_issues;
    for (const std::string& issue : audit.issues)
      geometry_issues.append(QString::fromStdString(issue));
    QJsonArray structure_issues =
        combined.value(QStringLiteral("structure_issues")).toArray();
    for (const QJsonValue& issue : geometry_issues)
      structure_issues.append(issue);
    combined.insert(QStringLiteral("geometry"), QStringLiteral("off"));
    combined.insert(QStringLiteral("geometry_issues"), geometry_issues);
    combined.insert(QStringLiteral("structure_issues"), structure_issues);
    result.geometry = "off";
    result.geometry_issues = audit.issues;
  }
  result.parsed = combined;
  result.ok = true;
  result.raw = parsed_samples.front().isEmpty() ? std::string()
                                                : std::string();
  return result;
}

}  // namespace sketchcad::house_ai
