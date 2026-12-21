#include "house/house_plugin.h"

#include <QJsonArray>
#include <QJsonObject>

#include "plugins/plugin_registry.h"

void register_house_plugin(PluginRegistry& registry) {
  QJsonObject workspace;
  workspace.insert(QStringLiteral("id"), QStringLiteral("house"));
  workspace.insert(QStringLiteral("title"), QStringLiteral("Дом"));
  workspace.insert(QStringLiteral("description"),
                   QStringLiteral("Проектирование дома и навесного фасада"));
  workspace.insert(QStringLiteral("requires"), QStringLiteral("modeling"));
  workspace.insert(QStringLiteral("page"), QStringLiteral("qrc:/HousePane.qml"));
  workspace.insert(QStringLiteral("order"), 40);

  QJsonObject tool;
  tool.insert(QStringLiteral("id"), QStringLiteral("facade"));
  tool.insert(QStringLiteral("label"), QStringLiteral("Фасад"));
  tool.insert(QStringLiteral("icon"), QStringLiteral("rectangle"));
  tool.insert(QStringLiteral("workspace"), QStringLiteral("house"));
  tool.insert(QStringLiteral("kind"), QStringLiteral("command"));
  tool.insert(QStringLiteral("order"), 0);

  QJsonObject manifest;
  manifest.insert(QStringLiteral("id"), QStringLiteral("house"));
  manifest.insert(QStringLiteral("title"), QStringLiteral("Дом"));
  manifest.insert(QStringLiteral("version"), QStringLiteral("0.1.0"));
  manifest.insert(QStringLiteral("description"),
                  QStringLiteral("Дом и навесной фасад ЯФАСАД"));
  manifest.insert(QStringLiteral("runtime"), QStringLiteral("builtin"));
  manifest.insert(QStringLiteral("order"), 40);
  QJsonArray workspaces{workspace};
#ifdef SKETCHCAD_WITH_FILAMENT
  QJsonObject render;
  render.insert(QStringLiteral("id"), QStringLiteral("render"));
  render.insert(QStringLiteral("title"), QStringLiteral("Рендер"));
  render.insert(QStringLiteral("description"),
                QStringLiteral("Filament-рендер фасада и дома"));
  render.insert(QStringLiteral("requires"), QStringLiteral("modeling"));
  render.insert(QStringLiteral("page"), QStringLiteral("qrc:/RenderPane.qml"));
  render.insert(QStringLiteral("order"), 41);
  workspaces.append(render);
#endif
  manifest.insert(QStringLiteral("workspaces"), workspaces);
  manifest.insert(QStringLiteral("tools"), QJsonArray{tool});
  registry.register_manifest(manifest);
}
