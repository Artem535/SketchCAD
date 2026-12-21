#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QString>
#include <QStringList>

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#include "ai_key.h"
#include "house/house_ai_agent.h"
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

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  const QStringList arguments = app.arguments();
  const QString image_path = argument(arguments, "--image");
  const int steps = argument(arguments, "--steps").toInt();
  const QString goal = argument(arguments, "--goal");
  const QString key = load_ai_key(argument(arguments, "--key-file"));
  if (key.isEmpty()) {
    std::fprintf(stderr, "AI key is not configured\n");
    return 2;
  }
  if (image_path.trimmed().isEmpty()) {
    std::fprintf(stderr, "usage: house_ai_live --image <png> --steps N --goal <text>\n");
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
  const std::string data_url =
      ("data:" + mime + ";base64," + image.readAll().toBase64()).toStdString();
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
  sketchcad::house_ai::HouseAiAgent agent(
      logging,
      goal.isEmpty() ? std::string("Build the house from the attached reference. "
                                   "Use set_house_model with structured JSON; "
                                   "do not emit a raw house declaration. "
                                   "Return DONE after the house is applied.")
                     : goal.toStdString(),
      {data_url});
  int applied = 0;
  agent.set_apply_provider(
      [&applied](const sketchcad::house_ai::HouseAiState& state) {
        sketchcad::house_ai::HouseAiApplyResult result;
        if (state.declaration.empty()) {
          result.error = "no structured model applied";
          return result;
        }
        const auto compiled = sketchcad::compile_house_declaration(state.declaration);
        if (!compiled.ok) {
          result.error = compiled.error;
          return result;
        }
        ++applied;
        result.ok = true;
        return result;
      });
  const auto result = agent.run(steps <= 0 ? 8 : steps);
  std::fprintf(stderr, "result ok=%d done=%d steps=%d applied=%d errors=%zu\n",
               result.ok ? 1 : 0, result.done ? 1 : 0, result.steps, applied,
               result.errors.size());
  if (!result.declaration.empty()) {
    QFile out(QStringLiteral("build/house_ai_live.house"));
    if (out.open(QIODevice::WriteOnly | QIODevice::Text))
      out.write(QString::fromStdString(result.declaration).toUtf8());
    std::fprintf(stderr, "declaration bytes=%zu\n", result.declaration.size());
  }
  for (const std::string& error : result.errors)
    std::fprintf(stderr, "error: %s\n", error.c_str());
  if (!result.text.empty())
    std::fprintf(stderr, "final text: %.1000s\n", result.text.c_str());
  return result.ok ? 0 : 1;
}
