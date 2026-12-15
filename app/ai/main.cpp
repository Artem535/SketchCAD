#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>
#include <utility>

#include "qt_http_transport.h"
#include "sketchcad/ai_provider.h"
#include "sketchcad/model_builder.h"
#include "sketchcad/openai_provider.h"
#ifdef SKETCHCAD_AI_MODELING
#include "sketchcad/part_rebuild.h"
#include "sketchcad/script_model.h"
#include "sketchcad/script_rebuild.h"
#endif

namespace {

std::string first_non_empty(const std::initializer_list<QString>& values) {
  for (const auto& value : values)
    if (!value.trimmed().isEmpty()) return value.trimmed().toStdString();
  return {};
}

std::string read_key_file(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
  QString line = QString::fromUtf8(file.readLine()).trimmed();
  for (const auto* prefix : {"AI_API_KEY=", "OPENAI_API_KEY=",
                             "DEEPSEEK_API_KEY="}) {
    const QString value = QString::fromUtf8(prefix);
    if (line.startsWith(value)) line = line.mid(value.size()).trimmed();
  }
  return line.toStdString();
}

std::string load_key(const QString& explicit_file) {
  const auto environment = first_non_empty(
      {qEnvironmentVariable("AI_API_KEY"), qEnvironmentVariable("OPENAI_API_KEY"),
       qEnvironmentVariable("DEEPSEEK_API_KEY")});
  if (!environment.empty()) return environment;
  const auto environment_file = qEnvironmentVariable("AI_KEY_FILE").trimmed();
  for (const auto& path :
       {explicit_file, environment_file,
        QDir::currentPath() + "/.deepseek_key.dt",
        QDir::homePath() + "/.deepseek_key.dt",
        QDir::homePath() + "/.config/sketchcad/ai.key",
        QDir::homePath() + "/.config/sketchcad/openai.key",
        QDir::homePath() + "/.config/sketchcad/deepseek.key"}) {
    if (path.trimmed().isEmpty()) continue;
    const auto line = read_key_file(path);
    if (!line.empty()) return line;
  }
  return {};
}

class LoggingProvider final : public sketchcad::AiProvider {
 public:
  explicit LoggingProvider(sketchcad::AiProvider& inner) : inner_(inner) {}
  sketchcad::ProviderResponse complete(
      const sketchcad::ProviderRequest& request) override {
    auto response = inner_.complete(request);
    std::fprintf(stderr, "provider: calls=%zu done=%d error=%s\n",
                 response.calls.size(), response.done ? 1 : 0,
                 response.error.c_str());
    for (const auto& call : response.calls)
      std::fprintf(stderr, "  %s %s\n", call.name.c_str(),
                   call.arguments_json.c_str());
    if (!response.text.empty())
      std::fprintf(stderr, "  text: %s\n", response.text.c_str());
    return response;
  }

 private:
  sketchcad::AiProvider& inner_;
};

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  const auto arguments = app.arguments();
  const auto argument = [&](const char* name) -> QString {
    const int at = arguments.indexOf(QString::fromUtf8(name));
    return at >= 0 && at + 1 < arguments.size() ? arguments[at + 1] : QString{};
  };
  const auto key = load_key(argument("--key-file"));
  if (key.empty()) {
    std::fprintf(stderr,
                 "AI key is not configured. Set AI_API_KEY (or "
                 "OPENAI_API_KEY/DEEPSEEK_API_KEY), or put it on the first "
                 "line of ~/.config/sketchcad/ai.key\n");
    return 2;
  }

  const auto goal = first_non_empty(
      {argument("--goal"),
       arguments.size() > 1 && !arguments[1].startsWith('-') ? arguments[1]
                                                             : QString{}});
  const auto base_url = first_non_empty(
      {argument("--base-url"), qEnvironmentVariable("AI_BASE_URL"),
       qEnvironmentVariable("OPENAI_BASE_URL")});
  const auto model = first_non_empty(
      {argument("--model"), qEnvironmentVariable("AI_MODEL"),
       qEnvironmentVariable("OPENAI_MODEL"),
       qEnvironmentVariable("DEEPSEEK_MODEL")});
  const auto image_path = argument("--image");
  std::vector<std::string> images;
  if (!image_path.trimmed().isEmpty()) {
    QFile image(image_path);
    if (!image.open(QIODevice::ReadOnly) ||
        image.size() > 8 * 1024 * 1024) {
      std::fprintf(stderr, "cannot read image or image is larger than 8 MiB\n");
      return 3;
    }
    const auto suffix = QFileInfo(image_path).suffix().toLower();
    QString mime;
    if (suffix == "png") mime = "image/png";
    else if (suffix == "jpg" || suffix == "jpeg") mime = "image/jpeg";
    else if (suffix == "webp") mime = "image/webp";
    else if (suffix == "bmp") mime = "image/bmp";
    else {
      std::fprintf(stderr, "unsupported image format\n");
      return 3;
    }
    images.push_back(("data:" + mime.toStdString() + ";base64," +
                      image.readAll().toBase64().toStdString()));
  }

  sketchcad::OpenAiCompatibleConfig config{
      key,
      model.empty() ? "deepseek-chat" : model,
      base_url.empty() ? "https://api.deepseek.com" : base_url,
      qEnvironmentVariable("AI_REASONING_EFFORT", "high").toStdString(),
      qEnvironmentVariable("AI_STREAM", "1") != QStringLiteral("0")};
  QtHttpTransport transport;
  sketchcad::OpenAiCompatibleProvider provider(config, transport);
  LoggingProvider logging(provider);
  sketchcad::AiProvider* selected =
      arguments.contains(QStringLiteral("--verbose"))
          ? static_cast<sketchcad::AiProvider*>(&logging)
          : static_cast<sketchcad::AiProvider*>(&provider);
  sketchcad::ModelSession session;
  sketchcad::GeometryValidator geometry_validator;
#ifdef SKETCHCAD_AI_MODELING
  geometry_validator = [](const sketchcad::PartDefinition& definition) {
    const bool has_solid = std::any_of(
        definition.features.begin(), definition.features.end(),
        [](const sketchcad::PartFeature& feature) {
          return !std::holds_alternative<sketchcad::PartSketch>(
              feature.operation);
        });
    if (!has_solid) return sketchcad::GeometryCheck{true, {}, std::nullopt};
    const auto built = sketchcad::rebuild_part(definition);
    if (const auto* build = std::get_if<sketchcad::PartBuild>(&built)) {
      return sketchcad::GeometryCheck{
          true, {},
          sketchcad::GeometryObservation{
              build->body.volume, build->body.bounds,
              static_cast<int>(build->bodies.size())}};
    }
    const auto& failure = std::get<sketchcad::PartFailure>(built);
    std::string message =
        "geometry rebuild failed at feature " +
        std::to_string(failure.feature) + " (reason " +
        std::to_string(static_cast<int>(failure.reason)) + ")";
    if (failure.reason == sketchcad::PartError::kIneffectiveCut)
      message +=
          ": the cut profile removed no material because it does not "
          "intersect the body. Body-face sketch coordinates start at the "
          "face centre, not the world origin; move the profile toward "
          "x=0,y=0 (subtract the centre of the observed body bounds). Build "
          "the closed outer contour first, then add holes.";
    return sketchcad::GeometryCheck{false, std::move(message), std::nullopt};
  };
#endif
  sketchcad::AiModelAgent agent(*selected, session, geometry_validator);
#ifdef SKETCHCAD_AI_MODELING
  agent.set_script_body_counter([](const std::string& script) {
    const auto parsed = sketchcad::parse_script(script);
    if (const auto* failure =
            std::get_if<sketchcad::ScriptFailure>(&parsed))
      return sketchcad::ScriptBodyCount{0, failure->message};
    const auto built = sketchcad::build_script_model(
        std::get<sketchcad::ScriptProgram>(parsed));
    if (const auto* failure =
            std::get_if<sketchcad::ScriptFailure>(&built))
      return sketchcad::ScriptBodyCount{
          0, "script build failed: " + failure->message};
    return sketchcad::ScriptBodyCount{
        static_cast<int>(
            std::get<sketchcad::ScriptBuild>(built).solids.size()),
        {}};
  });
#endif
  const auto result = agent.run(
      goal.empty()
          ? "Build a 60x40x16 plate with a centered diameter 12 through hole."
          : goal,
      60, std::move(images));

  std::printf("ai_smoke: ok=%d done=%d steps=%d features=%zu errors=%zu\n",
              result.ok ? 1 : 0, result.done ? 1 : 0, result.steps,
              result.observation.features.size(), result.errors.size());
  for (const auto& feature : result.observation.features)
    std::printf("  %s: %s\n", feature.name.c_str(), feature.kind.c_str());
  if (!result.text.empty()) std::printf("text: %s\n", result.text.c_str());
  for (const auto& error : result.errors)
    std::fprintf(stderr, "error: %s\n", error.c_str());

  bool geometry_ok = true;
#ifdef SKETCHCAD_AI_MODELING
  const auto built = sketchcad::rebuild_part(session.definition());
  if (const auto* build = std::get_if<sketchcad::PartBuild>(&built)) {
    std::printf("geometry: volume=%.3f solids=1 bounds=[%.3f,%.3f,%.3f,%.3f,"
                "%.3f,%.3f]\n",
                build->body.volume, build->body.bounds[0], build->body.bounds[1],
                build->body.bounds[2], build->body.bounds[3],
                build->body.bounds[4], build->body.bounds[5]);
  } else {
    geometry_ok = false;
    const auto& failure = std::get<sketchcad::PartFailure>(built);
    std::fprintf(stderr,
                 "geometry: rebuild failed feature=%llu reason=%d\n",
                 static_cast<unsigned long long>(failure.feature),
                 static_cast<int>(failure.reason));
  }
#else
  std::printf("geometry: rebuild unavailable in this build\n");
#endif
  return result.ok && geometry_ok ? 0 : 1;
}
