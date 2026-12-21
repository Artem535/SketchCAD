#include "materials/materials_plugin.h"

#include <QJsonArray>
#include <QJsonObject>

#include "plugins/plugin_registry.h"

void register_materials_plugin(PluginRegistry& registry) {
  QJsonObject workspace;
  workspace.insert(QStringLiteral("id"), QStringLiteral("materials"));
  workspace.insert(QStringLiteral("title"), QStringLiteral("Материалы"));
  workspace.insert(QStringLiteral("description"),
                   QStringLiteral("PBR-библиотека материалов дома"));
  workspace.insert(QStringLiteral("requires"), QStringLiteral("modeling"));
  workspace.insert(QStringLiteral("page"),
                   QStringLiteral("qrc:/MaterialsPane.qml"));
  workspace.insert(QStringLiteral("order"), 42);

  QJsonObject manifest;
  manifest.insert(QStringLiteral("id"), QStringLiteral("materials"));
  manifest.insert(QStringLiteral("title"), QStringLiteral("Материалы"));
  manifest.insert(QStringLiteral("version"), QStringLiteral("0.1.0"));
  manifest.insert(QStringLiteral("description"),
                  QStringLiteral("Библиотека PBR-материалов дома"));
  manifest.insert(QStringLiteral("runtime"), QStringLiteral("builtin"));
  manifest.insert(QStringLiteral("order"), 42);
  manifest.insert(QStringLiteral("workspaces"), QJsonArray{workspace});
  manifest.insert(QStringLiteral("tools"), QJsonArray{});
  registry.register_manifest(manifest);
}
