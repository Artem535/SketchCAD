#include "ai_key.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

namespace {

QString first_environment(const std::initializer_list<const char*>& names) {
  for (const auto* name : names) {
    const auto value = qEnvironmentVariable(name).trimmed();
    if (!value.isEmpty()) return value;
  }
  return {};
}

QString read_key_file(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) return {};
  QString line = QString::fromUtf8(file.readLine()).trimmed();
  for (const auto* prefix :
       {"AI_API_KEY=", "OPENAI_API_KEY=", "DEEPSEEK_API_KEY="}) {
    const QString value = QString::fromUtf8(prefix);
    if (line.startsWith(value)) line = line.mid(value.size()).trimmed();
  }
  return line;
}

}  // namespace

QString load_ai_key(const QString& explicit_file) {
  const auto environment =
      first_environment({"AI_API_KEY", "OPENAI_API_KEY", "DEEPSEEK_API_KEY"});
  if (!environment.isEmpty()) return environment;
  const auto environment_file = qEnvironmentVariable("AI_KEY_FILE").trimmed();
  QString directory = QCoreApplication::applicationDirPath();
  for (int level = 0; level < 5; ++level) {
    if (directory.isEmpty()) break;
    const auto key = read_key_file(directory + "/.deepseek_key.dt");
    if (!key.isEmpty()) return key;
    directory = QFileInfo(directory).dir().absolutePath();
  }
  for (const auto& path :
       {explicit_file, environment_file,
        QDir::currentPath() + "/.deepseek_key.dt",
        QDir::homePath() + "/.deepseek_key.dt",
        QDir::homePath() + "/.config/sketchcad/ai.key",
        QDir::homePath() + "/.config/sketchcad/openai.key",
        QDir::homePath() + "/.config/sketchcad/deepseek.key"}) {
    if (path.trimmed().isEmpty()) continue;
    const auto key = read_key_file(path);
    if (!key.isEmpty()) return key;
  }
  return {};
}

QString default_ai_base_url() {
  const auto value = first_environment({"AI_BASE_URL", "OPENAI_BASE_URL"});
  return value.isEmpty() ? QStringLiteral("https://api.deepseek.com") : value;
}

QString default_ai_model() {
  const auto value =
      first_environment({"AI_MODEL", "OPENAI_MODEL", "DEEPSEEK_MODEL"});
  return value.isEmpty() ? QStringLiteral("deepseek-chat") : value;
}
