#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QTextStream>
#include <QUrl>

#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include "ai_key.h"
#include "house/house_ai_agent.h"
#include "house/house_ai_review.h"
#include "house/house_controller.h"
#include "qt_http_transport.h"
#include "sketchcad/house_declarative.h"
#include "sketchcad/openai_provider.h"

namespace {

class LoggingProvider final : public sketchcad::AiProvider {
 public:
  explicit LoggingProvider(sketchcad::AiProvider& inner) : inner_(inner) {}
  sketchcad::ProviderResponse complete(
      const sketchcad::ProviderRequest& request) override {
    auto response = inner_.complete(request);
    std::fprintf(stderr, "provider calls=%zu done=%d error=%s text=%zu\n",
                 response.calls.size(), response.done ? 1 : 0,
                 response.error.c_str(), response.text.size());
    for (const auto& call : response.calls)
      std::fprintf(stderr, "  tool=%s args=%zu bytes\n", call.name.c_str(),
                   call.arguments_json.size());
    if (!response.text.empty())
      std::fprintf(stderr, "  text: %.160s\n", response.text.c_str());
    return response;
  }

 private:
  sketchcad::AiProvider& inner_;
};

QString argument(const QStringList& arguments, const char* name) {
  const int at = arguments.indexOf(QString::fromUtf8(name));
  return at >= 0 && at + 1 < arguments.size() ? arguments.at(at + 1) : QString{};
}

bool save_filament_preview(HouseController& house, const QString& path,
                           QString* error) {
  if (!house.set_render_size(960, 540)) {
    *error = house.error();
    return false;
  }
  if (!house.set_render_quality(0)) {
    *error = house.error();
    return false;
  }
  if (!house.render_preview(QStringLiteral("filament"))) {
    *error = house.preview_error().isEmpty()
                 ? QStringLiteral("filament render failed")
                 : house.preview_error();
    return false;
  }
  QFile source(QUrl(house.preview_url()).toLocalFile());
  if (!source.open(QIODevice::ReadOnly)) {
    *error = QStringLiteral("cannot read filament preview");
    return false;
  }
  QFile target(path);
  if (!target.open(QIODevice::WriteOnly)) {
    *error = QStringLiteral("cannot write filament render: ") + path;
    return false;
  }
  target.write(source.readAll());
  return true;
}

}  // namespace

int main(int argc, char** argv) {
  QGuiApplication app(argc, argv);
  const QStringList arguments = app.arguments();
  const QString image_path = argument(arguments, "--image");
  const int steps = argument(arguments, "--steps").toInt();
  const QString goal = argument(arguments, "--goal");
  const QString resume = argument(arguments, "--resume");
  const QString previous_render = argument(arguments, "--previous-render");
  int judge_samples = argument(arguments, "--judge-samples").toInt();
  if (judge_samples <= 0) judge_samples = 3;
  int review_rounds = argument(arguments, "--review-rounds").toInt();
  if (review_rounds <= 0) review_rounds = 1;
  double target_score = argument(arguments, "--target-score").toDouble();
  if (!(target_score > 0.0)) target_score = 70.0;
  const QString view_preset = argument(arguments, "--view").isEmpty()
                                  ? QStringLiteral("photo_left")
                                  : argument(arguments, "--view");
  QString outdir = argument(arguments, "--outdir");
  if (outdir.isEmpty()) outdir = QStringLiteral("build/house-eval");
  QDir().mkpath(outdir);
  const QString render_only = argument(arguments, "--render-only");
  if (!render_only.isEmpty()) {
    QFile declaration_file(render_only);
    if (!declaration_file.open(QIODevice::ReadOnly)) {
      std::fprintf(stderr, "cannot read house declaration: %s\n",
                   render_only.toUtf8().constData());
      return 5;
    }
    const std::string declaration = declaration_file.readAll().toStdString();
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    if (!compiled.ok) {
      std::fprintf(stderr, "house declaration failed: %s\n",
                   compiled.error.c_str());
      return 6;
    }
    HouseController house;
    house.set_house_project(compiled.house);
    if (!house.error().isEmpty()) {
      std::fprintf(stderr, "house project failed: %s\n",
                   house.error().toUtf8().constData());
      return 7;
    }
    house.set_view_preset(view_preset);
    const QString render_path = outdir + QStringLiteral("/render.png");
    QString render_error;
    if (!save_filament_preview(house, render_path, &render_error)) {
      std::fprintf(stderr, "filament render failed: %s\n",
                   render_error.toUtf8().constData());
      return 8;
    }
    std::fprintf(stderr, "render-only ok: %s\n",
                 render_path.toUtf8().constData());
    return 0;
  }
  const QString key = load_ai_key(argument(arguments, "--key-file"));
  if (key.isEmpty()) {
    std::fprintf(stderr, "AI key is not configured\n");
    return 2;
  }
  if (image_path.trimmed().isEmpty()) {
    std::fprintf(stderr, "usage: house_ai_live --image <png> --steps N --goal <text> [--outdir <dir>] [--judge-samples N] [--review-rounds N] [--target-score T] [--view photo_left] | --render-only <house-decl> --outdir <dir>\n");
    return 3;
  }
  QFile image(image_path);
  if (!image.open(QIODevice::ReadOnly) || image.size() > 8 * 1024 * 1024) {
    std::fprintf(stderr, "cannot read image\n");
    return 4;
  }
  const QString suffix = QFileInfo(image_path).suffix().toLower();
  const QString mime = suffix == QStringLiteral("jpg") || suffix == QStringLiteral("jpeg")
                           ? QStringLiteral("image/jpeg")
                           : suffix == QStringLiteral("webp") ? QStringLiteral("image/webp")
                           : QStringLiteral("image/png");
  const QByteArray image_bytes = image.readAll();
  const std::string data_url =
      ("data:" + mime + ";base64," + image_bytes.toBase64()).toStdString();
  QFile reference_copy(outdir + QStringLiteral("/reference.png"));
  if (reference_copy.open(QIODevice::WriteOnly)) reference_copy.write(image_bytes);
  QString model = argument(arguments, "--model");
  if (model.isEmpty())
    model = qEnvironmentVariable("AI_MODEL", "deepseek-flash");
  QString base_url = argument(arguments, "--base-url");
  if (base_url.isEmpty()) base_url = default_ai_base_url();
  sketchcad::OpenAiCompatibleConfig config{
      key.toStdString(), model.toStdString(), base_url.toStdString(),
      qEnvironmentVariable("AI_REASONING_EFFORT", "high").toStdString(),
      false};
  QtHttpTransport transport(300000);
  sketchcad::OpenAiCompatibleProvider provider(config, transport);
  LoggingProvider logging(provider);
  std::vector<std::string> request_images{data_url};
  if (!previous_render.trimmed().isEmpty()) {
    QFile previous(previous_render);
    if (previous.open(QIODevice::ReadOnly) &&
        previous.size() <= 8 * 1024 * 1024) {
      request_images.push_back(
          "data:image/png;base64," +
          previous.readAll().toBase64().toStdString());
    }
  }
  const std::string goal_text =
      goal.isEmpty() ? std::string("Build the house from the attached reference. "
                                   "Use set_house_declaration with a complete "
                                   "house-decl. Return DONE after the house is "
                                   "applied.")
                     : goal.toStdString();
  sketchcad::house_ai::HouseAiAgent agent(logging, goal_text, request_images);
  int applied = 0;
  std::string last_declaration;
  if (!resume.trimmed().isEmpty()) {
    QFile resume_file(resume);
    if (resume_file.open(QIODevice::ReadOnly | QIODevice::Text)) {
      sketchcad::house_ai::HouseAiState initial;
      initial.declaration = resume_file.readAll().toStdString();
      agent.set_initial_state(std::move(initial));
    }
  }
  HouseController render_house;
  const auto apply_provider =
      [&applied, &last_declaration, &render_house, &outdir, &view_preset](
          const sketchcad::house_ai::HouseAiState& state) {
        sketchcad::house_ai::HouseAiApplyResult result;
        if (state.declaration.empty()) {
          result.error = "no house-decl applied";
          return result;
        }
        const auto compiled = sketchcad::compile_house_declaration(state.declaration);
        if (!compiled.ok) {
          result.error = compiled.error;
          return result;
        }
        render_house.set_house_project(compiled.house);
        if (!render_house.error().isEmpty()) {
          result.error = render_house.error().toStdString();
          return result;
        }
        render_house.set_view_preset(view_preset);
        const QString snapshot_path =
            outdir + QStringLiteral("/snapshot-") +
            QString::number(applied + 1) + QStringLiteral(".png");
        QString render_error;
        if (!save_filament_preview(render_house, snapshot_path,
                                   &render_error)) {
          result.error = "filament snapshot failed: " +
                         render_error.toStdString();
          return result;
        }
        ++applied;
        last_declaration = state.declaration;
        result.ok = true;
        QFile snapshot(snapshot_path);
        if (!snapshot.open(QIODevice::ReadOnly)) {
          result.error = "cannot read filament snapshot";
          return result;
        }
        result.snapshot =
            (QStringLiteral("data:image/png;base64,") +
             QString::fromLatin1(snapshot.readAll().toBase64()))
                .toStdString();
        return result;
      };
  agent.set_apply_provider(apply_provider);
  sketchcad::house_ai::HouseAiAgentResult result;
  sketchcad::house_ai::HouseAiReviewResult review_result;
  const bool review_used = review_rounds > 1;
  if (review_used) {
    sketchcad::house_ai::HouseAiReviewer reviewer(
        logging, goal_text, request_images, apply_provider, target_score,
        review_rounds, judge_samples);
    review_result = reviewer.run();
    result.ok = review_result.ok;
    result.done = review_result.reached_target;
    result.declaration = review_result.best_state.declaration;
    result.text = review_result.best_text;
    result.steps = static_cast<int>(review_result.rounds.size());
    if (!review_result.error.empty())
      result.errors.push_back(review_result.error);
    for (const auto& round : review_result.rounds)
      for (const std::string& error : round.errors)
        result.errors.push_back(error);
  } else {
    result = agent.run(steps <= 0 ? 12 : steps);
  }
  std::fprintf(stderr, "result ok=%d done=%d steps=%d applied=%d errors=%zu\n",
               result.ok ? 1 : 0, result.done ? 1 : 0, result.steps, applied,
               result.errors.size());
  const std::string& final_declaration =
      result.declaration.empty() ? last_declaration : result.declaration;
  if (!final_declaration.empty()) {
    QFile out(outdir + QStringLiteral("/house.house"));
    if (out.open(QIODevice::WriteOnly | QIODevice::Text))
      out.write(QString::fromStdString(final_declaration).toUtf8());
    std::fprintf(stderr, "declaration bytes=%zu\n", final_declaration.size());
    const auto compiled =
        sketchcad::compile_house_declaration(final_declaration);
    if (compiled.ok) {
      render_house.set_house_project(compiled.house);
      render_house.set_view_preset(view_preset);
      QString render_error;
      if (!save_filament_preview(
              render_house, outdir + QStringLiteral("/render.png"),
              &render_error)) {
        std::fprintf(stderr, "final filament render failed: %s\n",
                     render_error.toUtf8().constData());
      }
    }
  }
  QJsonObject judge;
  const QString render_path = outdir + QStringLiteral("/render.png");
  QFile render_file(render_path);
  if (render_file.open(QIODevice::ReadOnly)) {
    const QString render_mime = QStringLiteral("image/png");
    const std::string render_data_url =
        (QStringLiteral("data:") + render_mime + QStringLiteral(";base64,") +
         QString::fromLatin1(render_file.readAll().toBase64()))
            .toStdString();
    QJsonObject judge_observation;
    judge_observation.insert(QStringLiteral("declaration"),
                             QString::fromStdString(final_declaration));
    const std::string judge_context =
        QJsonDocument(judge_observation).toJson(QJsonDocument::Compact).toStdString();
    sketchcad::ProviderRequest judge_request(
        "Compare the reference house photo with the current render. Return one "
        "JSON object only: {\"score\":0-100,\"geometry\":\"ok|off\","
        "\"roof\":\"ok|off\",\"openings\":\"ok|off\","
        "\"materials\":\"ok|off\",\"scene\":\"ok|off\","
        "\"issues\":[\"concrete defect\"],\"next_changes\":["
        "\"concrete change\"]}.",
        judge_context, "{\"tools\":[]}", {}, {}, {data_url, render_data_url});
    judge_request.system_prompt =
        "You are a strict architectural evaluator for SketchCAD. Compare the "
        "rendered house with the reference photo. observation_json contains the "
        "final generated house-declaration; use it to verify whether a feature "
        "(porch, quoins, plinth, chimney, openings, roof) exists before reporting "
        "it as missing, but judge visual similarity from the images. Reward "
        "matching plan shape, roof form, openings, proportions, materials and "
        "landscaping. Do not invent details; return valid JSON only.";
    QJsonArray sample_results;
    std::vector<QJsonObject> parsed_samples;
    std::vector<double> scores;
    for (int sample = 0; sample < judge_samples; ++sample) {
      const sketchcad::ProviderResponse judged = provider.complete(judge_request);
      QJsonObject item;
      if (!judged.error.empty()) {
        item.insert(QStringLiteral("error"), QString::fromStdString(judged.error));
      } else {
        item.insert(QStringLiteral("raw"), QString::fromStdString(judged.text));
        const std::string& text = judged.text;
        const auto first = text.find('{');
        const auto last = text.rfind('}');
        if (first != std::string::npos && last != std::string::npos && last > first) {
          const QJsonDocument parsed = QJsonDocument::fromJson(
              QByteArray::fromStdString(text.substr(first, last - first + 1)));
          if (parsed.isObject()) {
            item.insert(QStringLiteral("parsed"), parsed.object());
            parsed_samples.push_back(parsed.object());
            if (parsed.object().value(QStringLiteral("score")).isDouble())
              scores.push_back(parsed.object().value(QStringLiteral("score")).toDouble());
          }
        }
      }
      sample_results.append(item);
    }
    judge.insert(QStringLiteral("samples"), sample_results);
    if (parsed_samples.empty()) {
      if (!sample_results.isEmpty())
        judge.insert(QStringLiteral("error"), QStringLiteral("judge returned no JSON"));
    } else {
      QJsonObject combined;
      if (!scores.empty()) {
        std::sort(scores.begin(), scores.end());
        combined.insert(QStringLiteral("score"), scores[scores.size() / 2]);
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
        combined.insert(field, off >= ok ? QStringLiteral("off") : QStringLiteral("ok"));
      }
      QJsonArray issues, next_changes;
      QStringList seen_issues, seen_next;
      for (const QJsonObject& sample : parsed_samples) {
        for (const QJsonValue& issue : sample.value(QStringLiteral("issues")).toArray()) {
          const QString text = issue.toString();
          if (!text.isEmpty() && !seen_issues.contains(text)) {
            seen_issues.append(text);
            issues.append(text);
          }
        }
        for (const QJsonValue& next : sample.value(QStringLiteral("next_changes")).toArray()) {
          const QString text = next.toString();
          if (!text.isEmpty() && !seen_next.contains(text)) {
            seen_next.append(text);
            next_changes.append(text);
          }
        }
      }
      combined.insert(QStringLiteral("issues"), issues);
      combined.insert(QStringLiteral("next_changes"), next_changes);
      judge.insert(QStringLiteral("parsed"), combined);
    }
    QFile judge_file(outdir + QStringLiteral("/judge.json"));
    if (judge_file.open(QIODevice::WriteOnly | QIODevice::Text))
      judge_file.write(QJsonDocument(judge).toJson(QJsonDocument::Indented));
  }
  QJsonObject report;
  report.insert(QStringLiteral("ok"), result.ok);
  report.insert(QStringLiteral("done"), result.done);
  report.insert(QStringLiteral("steps"), result.steps);
  report.insert(QStringLiteral("applied"), applied);
  QJsonArray errors;
  for (const std::string& error : result.errors)
    errors.append(QString::fromStdString(error));
  report.insert(QStringLiteral("errors"), errors);
  report.insert(QStringLiteral("text"), QString::fromStdString(result.text));
  report.insert(QStringLiteral("judge"), judge);
  report.insert(QStringLiteral("render"), render_path);
  if (review_used) {
    QJsonObject review;
    review.insert(QStringLiteral("best_round"), review_result.best_round);
    review.insert(QStringLiteral("best_score"), review_result.best_score);
    review.insert(QStringLiteral("reached_target"), review_result.reached_target);
    QJsonArray rounds;
    for (const auto& round : review_result.rounds) {
      QJsonObject item;
      item.insert(QStringLiteral("round"), round.round);
      item.insert(QStringLiteral("score"), round.score);
      item.insert(QStringLiteral("reached_target"), round.reached_target);
      QJsonArray round_errors;
      for (const std::string& error : round.errors)
        round_errors.append(QString::fromStdString(error));
      item.insert(QStringLiteral("errors"), round_errors);
      item.insert(QStringLiteral("judge"), round.judge);
      rounds.append(item);
    }
    review.insert(QStringLiteral("rounds"), rounds);
    report.insert(QStringLiteral("review"), review);
  }
  QFile report_file(outdir + QStringLiteral("/report.json"));
  if (report_file.open(QIODevice::WriteOnly | QIODevice::Text))
    report_file.write(QJsonDocument(report).toJson(QJsonDocument::Indented));
  for (const std::string& error : result.errors)
    std::fprintf(stderr, "error: %s\n", error.c_str());
  if (!result.text.empty())
    std::fprintf(stderr, "final text: %.1000s\n", result.text.c_str());
  return result.ok ? 0 : 1;
}
