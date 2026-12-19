#include "plugins/plugin_registry.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QJsonValue>
#include <QQmlEngine>
#include <algorithm>
#include <set>
#include <vector>

#include "qqml.h"

namespace {

constexpr const char* kPluginKeys[] = {"id",     "title",      "version",
                                       "description", "runtime", "order",
                                       "workspaces", "tools"};
constexpr const char* kWorkspaceKeys[] = {"id",     "title",      "description",
                                          "requires", "page",     "order"};
constexpr const char* kToolKeys[] = {"id",      "label",     "icon",
                                     "workspace", "kind",    "order",
                                     "requires", "tooltip"};

bool contains(const char* const* keys, std::size_t count, const QString& key) {
  for (std::size_t i = 0; i < count; ++i)
    if (key == QLatin1String(keys[i])) return true;
  return false;
}

bool check_keys(const QJsonObject& object, const char* const* allowed,
                std::size_t count, QString* error) {
  for (const QString& key : object.keys()) {
    if (!contains(allowed, count, key)) {
      if (error) *error = QStringLiteral("unknown_field");
      return false;
    }
  }
  return true;
}

bool require_string(const QJsonObject& object, const QString& key,
                    QString* value, QString* error) {
  const QJsonValue field = object.value(key);
  if (!field.isString() || field.toString().isEmpty()) {
    if (error) *error = QStringLiteral("missing_") + key;
    return false;
  }
  *value = field.toString();
  return true;
}

bool optional_int(const QJsonObject& object, const QString& key, int* value,
                  QString* error) {
  const QJsonValue field = object.value(key);
  if (field.isUndefined()) {
    *value = 1000;
    return true;
  }
  if (!field.isDouble()) {
    if (error) *error = QStringLiteral("invalid_") + key;
    return false;
  }
  *value = field.toInt();
  return true;
}

struct PendingWorkspace {
  QVariantMap map;
};

struct PendingTool {
  QVariantMap map;
};

}  // namespace

struct PluginRegistry::Impl {
  struct Plugin {
    QString id;
    QVariantMap map;
  };
  std::vector<Plugin> plugins;
  std::vector<QVariantMap> workspaces;
  std::vector<QVariantMap> tools;
  QString active = QStringLiteral("sketch");

  bool has_plugin(const QString& id) const {
    return std::any_of(plugins.begin(), plugins.end(),
                       [&](const Plugin& p) { return p.id == id; });
  }
  bool has_workspace(const QString& id) const {
    return std::any_of(workspaces.begin(), workspaces.end(),
                       [&](const QVariantMap& w) {
                         return w.value(QStringLiteral("id")).toString() == id;
                       });
  }
  bool has_tool(const QString& workspace, const QString& id) const {
    return std::any_of(tools.begin(), tools.end(),
                       [&](const QVariantMap& t) {
                         return t.value(QStringLiteral("workspace")).toString() ==
                                    workspace &&
                                t.value(QStringLiteral("id")).toString() == id;
                       });
  }
};

PluginRegistry::PluginRegistry(QObject* parent)
    : QObject(parent), impl_(std::make_unique<Impl>()) {}

PluginRegistry::~PluginRegistry() = default;

PluginRegistry* PluginRegistry::instance() {
  static PluginRegistry* registry = [] {
    auto* instance = new PluginRegistry();
    register_builtin_plugins(*instance);
    return instance;
  }();
  return registry;
}

bool PluginRegistry::register_manifest(const QJsonObject& manifest,
                                       QString* error) {
  if (error) error->clear();
  if (!check_keys(manifest, kPluginKeys,
                  sizeof(kPluginKeys) / sizeof(kPluginKeys[0]), error))
    return false;

  QString plugin_id;
  QString title;
  QString description;
  if (!require_string(manifest, QStringLiteral("id"), &plugin_id, error))
    return false;
  if (!require_string(manifest, QStringLiteral("title"), &title, error))
    return false;
  if (manifest.contains(QStringLiteral("description"))) {
    const QJsonValue value = manifest.value(QStringLiteral("description"));
    if (!value.isString()) {
      if (error) *error = QStringLiteral("invalid_description");
      return false;
    }
    description = value.toString();
  }
  QString version = QStringLiteral("0.0.0");
  if (manifest.contains(QStringLiteral("version"))) {
    if (!manifest.value(QStringLiteral("version")).isString()) {
      if (error) *error = QStringLiteral("invalid_version");
      return false;
    }
    version = manifest.value(QStringLiteral("version")).toString();
  }
  QString runtime;
  if (!require_string(manifest, QStringLiteral("runtime"), &runtime, error))
    return false;
  if (runtime != QStringLiteral("builtin") && runtime != QStringLiteral("wasm")) {
    if (error) *error = QStringLiteral("invalid_runtime");
    return false;
  }
  int plugin_order = 1000;
  if (!optional_int(manifest, QStringLiteral("order"), &plugin_order, error))
    return false;

  if (impl_->has_plugin(plugin_id)) {
    if (error) *error = QStringLiteral("duplicate_plugin");
    return false;
  }
  const bool available = runtime == QStringLiteral("builtin");

  // Validate workspaces and tools into temporary lists; commit only at the end.
  std::vector<PendingWorkspace> pending_workspaces;
  std::vector<PendingTool> pending_tools;
  std::vector<QVariantMap> existing_workspaces = impl_->workspaces;
  std::set<QString> new_workspace_ids;

  if (manifest.contains(QStringLiteral("workspaces"))) {
    if (!manifest.value(QStringLiteral("workspaces")).isArray()) {
      if (error) *error = QStringLiteral("invalid_workspaces");
      return false;
    }
    for (const QJsonValue& value :
         manifest.value(QStringLiteral("workspaces")).toArray()) {
      if (!value.isObject()) {
        if (error) *error = QStringLiteral("invalid_workspace");
        return false;
      }
      const QJsonObject object = value.toObject();
      if (!check_keys(object, kWorkspaceKeys,
                      sizeof(kWorkspaceKeys) / sizeof(kWorkspaceKeys[0]),
                      error))
        return false;
      QString id;
      QString workspace_title;
      if (!require_string(object, QStringLiteral("id"), &id, error))
        return false;
      if (!require_string(object, QStringLiteral("title"), &workspace_title,
                          error))
        return false;
      if (impl_->has_workspace(id) || new_workspace_ids.count(id)) {
        if (error) *error = QStringLiteral("duplicate_workspace");
        return false;
      }
      QString requirement = QStringLiteral("none");
      if (object.contains(QStringLiteral("requires"))) {
        const QJsonValue requires_value = object.value(QStringLiteral("requires"));
        if (!requires_value.isString()) {
          if (error) *error = QStringLiteral("invalid_requires");
          return false;
        }
        requirement = requires_value.toString();
      }
      if (requirement != QStringLiteral("none") &&
          requirement != QStringLiteral("modeling") &&
          requirement != QStringLiteral("assembly")) {
        if (error) *error = QStringLiteral("invalid_requires");
        return false;
      }
      QString page;
      if (object.contains(QStringLiteral("page"))) {
        if (!object.value(QStringLiteral("page")).isString()) {
          if (error) *error = QStringLiteral("invalid_page");
          return false;
        }
        page = object.value(QStringLiteral("page")).toString();
      }
      QString workspace_description;
      if (object.contains(QStringLiteral("description"))) {
        if (!object.value(QStringLiteral("description")).isString()) {
          if (error) *error = QStringLiteral("invalid_description");
          return false;
        }
        workspace_description =
            object.value(QStringLiteral("description")).toString();
      }
      int order = 1000;
      if (!optional_int(object, QStringLiteral("order"), &order, error))
        return false;
      QVariantMap map;
      map.insert(QStringLiteral("id"), id);
      map.insert(QStringLiteral("title"), workspace_title);
      map.insert(QStringLiteral("description"), workspace_description);
      map.insert(QStringLiteral("requires"), requirement);
      map.insert(QStringLiteral("page"), page);
      map.insert(QStringLiteral("order"), order);
      map.insert(QStringLiteral("plugin"), plugin_id);
      map.insert(QStringLiteral("plugin_title"), title);
      map.insert(QStringLiteral("runtime"), runtime);
      map.insert(QStringLiteral("available"), available);
      if (!available)
        map.insert(QStringLiteral("unavailable_reason"),
                   QStringLiteral("runtime_unavailable"));
      pending_workspaces.push_back(PendingWorkspace{map});
      new_workspace_ids.insert(id);
      existing_workspaces.push_back(map);
    }
  }

  auto workspace_exists = [&](const QString& id) {
    return impl_->has_workspace(id) || new_workspace_ids.count(id) > 0;
  };

  if (manifest.contains(QStringLiteral("tools"))) {
    if (!manifest.value(QStringLiteral("tools")).isArray()) {
      if (error) *error = QStringLiteral("invalid_tools");
      return false;
    }
    for (const QJsonValue& value : manifest.value(QStringLiteral("tools")).toArray()) {
      if (!value.isObject()) {
        if (error) *error = QStringLiteral("invalid_tool");
        return false;
      }
      const QJsonObject object = value.toObject();
      if (!check_keys(object, kToolKeys,
                      sizeof(kToolKeys) / sizeof(kToolKeys[0]), error))
        return false;
      QString id;
      QString label;
      QString workspace;
      if (!require_string(object, QStringLiteral("id"), &id, error))
        return false;
      if (!require_string(object, QStringLiteral("label"), &label, error))
        return false;
      if (!require_string(object, QStringLiteral("workspace"), &workspace,
                          error))
        return false;
      if (!workspace_exists(workspace)) {
        if (error) *error = QStringLiteral("unknown_tool_workspace");
        return false;
      }
      const bool duplicate = std::any_of(
          pending_tools.begin(), pending_tools.end(),
          [&](const PendingTool& pending) {
            return pending.map.value(QStringLiteral("workspace")).toString() ==
                       workspace &&
                   pending.map.value(QStringLiteral("id")).toString() == id;
          });
      if (duplicate || impl_->has_tool(workspace, id)) {
        if (error) *error = QStringLiteral("duplicate_tool");
        return false;
      }
      QString icon;
      if (object.contains(QStringLiteral("icon"))) {
        if (!object.value(QStringLiteral("icon")).isString()) {
          if (error) *error = QStringLiteral("invalid_icon");
          return false;
        }
        icon = object.value(QStringLiteral("icon")).toString();
      }
      QString kind = QStringLiteral("command");
      if (object.contains(QStringLiteral("kind"))) {
        if (!object.value(QStringLiteral("kind")).isString()) {
          if (error) *error = QStringLiteral("invalid_kind");
          return false;
        }
        kind = object.value(QStringLiteral("kind")).toString();
        if (kind != QStringLiteral("command") && kind != QStringLiteral("tool") &&
            kind != QStringLiteral("action")) {
          if (error) *error = QStringLiteral("invalid_kind");
          return false;
        }
      }
      QString requirement = QStringLiteral("none");
      if (object.contains(QStringLiteral("requires"))) {
        const QJsonValue requires_value = object.value(QStringLiteral("requires"));
        if (!requires_value.isString()) {
          if (error) *error = QStringLiteral("invalid_requires");
          return false;
        }
        requirement = requires_value.toString();
      }
      if (requirement != QStringLiteral("none") &&
          requirement != QStringLiteral("sketch_support")) {
        if (error) *error = QStringLiteral("invalid_requires");
        return false;
      }
      QString tooltip;
      if (object.contains(QStringLiteral("tooltip"))) {
        if (!object.value(QStringLiteral("tooltip")).isString()) {
          if (error) *error = QStringLiteral("invalid_tooltip");
          return false;
        }
        tooltip = object.value(QStringLiteral("tooltip")).toString();
      }
      int order = 1000;
      if (!optional_int(object, QStringLiteral("order"), &order, error))
        return false;
      QVariantMap map;
      map.insert(QStringLiteral("id"), id);
      map.insert(QStringLiteral("name"), id);  // QML rail delegate key
      map.insert(QStringLiteral("label"), label);
      map.insert(QStringLiteral("icon"), icon.isEmpty() ? id : icon);
      map.insert(QStringLiteral("workspace"), workspace);
      map.insert(QStringLiteral("kind"), kind);
      map.insert(QStringLiteral("requires"), requirement);
      map.insert(QStringLiteral("tooltip"), tooltip);
      map.insert(QStringLiteral("order"), order);
      map.insert(QStringLiteral("plugin"), plugin_id);
      map.insert(QStringLiteral("runtime"), runtime);
      map.insert(QStringLiteral("available"), available);
      if (!available)
        map.insert(QStringLiteral("unavailable_reason"),
                   QStringLiteral("runtime_unavailable"));
      pending_tools.push_back(PendingTool{map});
    }
  }

  QVariantMap plugin_map;
  plugin_map.insert(QStringLiteral("id"), plugin_id);
  plugin_map.insert(QStringLiteral("title"), title);
  plugin_map.insert(QStringLiteral("version"), version);
  plugin_map.insert(QStringLiteral("description"), description);
  plugin_map.insert(QStringLiteral("runtime"), runtime);
  plugin_map.insert(QStringLiteral("order"), plugin_order);
  plugin_map.insert(QStringLiteral("available"), available);
  impl_->plugins.push_back(Impl::Plugin{plugin_id, plugin_map});
  for (const PendingWorkspace& workspace : pending_workspaces)
    impl_->workspaces.push_back(workspace.map);
  for (const PendingTool& tool : pending_tools)
    impl_->tools.push_back(tool.map);
  emit changed();
  return true;
}

QVariantList PluginRegistry::plugins() const {
  std::vector<QVariantMap> sorted;
  for (const auto& plugin : impl_->plugins) sorted.push_back(plugin.map);
  std::stable_sort(sorted.begin(), sorted.end(),
                   [](const QVariantMap& a, const QVariantMap& b) {
                     return a.value(QStringLiteral("order")).toInt() <
                            b.value(QStringLiteral("order")).toInt();
                   });
  return QVariantList(sorted.begin(), sorted.end());
}

QVariantList PluginRegistry::workspaces() const {
  std::vector<QVariantMap> sorted = impl_->workspaces;
  std::stable_sort(sorted.begin(), sorted.end(),
                   [](const QVariantMap& a, const QVariantMap& b) {
                     return a.value(QStringLiteral("order")).toInt() <
                            b.value(QStringLiteral("order")).toInt();
                   });
  return QVariantList(sorted.begin(), sorted.end());
}

QVariantList PluginRegistry::tools(const QString& workspace) const {
  std::vector<QVariantMap> sorted;
  for (const auto& tool : impl_->tools)
    if (tool.value(QStringLiteral("workspace")).toString() == workspace)
      sorted.push_back(tool);
  std::stable_sort(sorted.begin(), sorted.end(),
                   [](const QVariantMap& a, const QVariantMap& b) {
                     return a.value(QStringLiteral("order")).toInt() <
                            b.value(QStringLiteral("order")).toInt();
                   });
  return QVariantList(sorted.begin(), sorted.end());
}

QVariantMap PluginRegistry::workspace(const QString& id) const {
  for (const auto& workspace : impl_->workspaces)
    if (workspace.value(QStringLiteral("id")).toString() == id)
      return workspace;
  return {};
}

QString PluginRegistry::active_workspace() const { return impl_->active; }

void PluginRegistry::set_active_workspace(const QString& id) {
  if (id == impl_->active) return;
  if (!impl_->has_workspace(id)) return;
  impl_->active = id;
  emit active_changed();
}

void register_builtin_plugins(PluginRegistry& registry) {
  auto workspace = [](const QString& id, const QString& title,
                      const QString& requirement, int order) {
    QJsonObject object;
    object.insert(QStringLiteral("id"), id);
    object.insert(QStringLiteral("title"), title);
    object.insert(QStringLiteral("requires"), requirement);
    object.insert(QStringLiteral("page"), QString());
    object.insert(QStringLiteral("order"), order);
    return object;
  };
  auto tool = [](const QString& id, const QString& label, int order) {
    QJsonObject object;
    object.insert(QStringLiteral("id"), id);
    object.insert(QStringLiteral("label"), label);
    object.insert(QStringLiteral("icon"), id);
    object.insert(QStringLiteral("workspace"), QStringLiteral("sketch"));
    object.insert(QStringLiteral("kind"), QStringLiteral("command"));
    object.insert(QStringLiteral("order"), order);
    return object;
  };
  auto action = [](const QString& id, const QString& label,
                   const QString& icon, const QString& requirement,
                   const QString& tooltip, int order) {
    QJsonObject object;
    object.insert(QStringLiteral("id"), id);
    object.insert(QStringLiteral("label"), label);
    object.insert(QStringLiteral("icon"), icon);
    object.insert(QStringLiteral("workspace"), QStringLiteral("sketch"));
    object.insert(QStringLiteral("kind"), QStringLiteral("action"));
    object.insert(QStringLiteral("requires"), requirement);
    object.insert(QStringLiteral("tooltip"), tooltip);
    object.insert(QStringLiteral("order"), order);
    return object;
  };
  auto plugin = [](const QString& id, const QString& title, int order,
                   const QJsonArray& workspaces, const QJsonArray& tools) {
    QJsonObject object;
    object.insert(QStringLiteral("id"), id);
    object.insert(QStringLiteral("title"), title);
    object.insert(QStringLiteral("version"), QStringLiteral("0.1.0"));
    object.insert(QStringLiteral("runtime"), QStringLiteral("builtin"));
    object.insert(QStringLiteral("order"), order);
    object.insert(QStringLiteral("workspaces"), workspaces);
    object.insert(QStringLiteral("tools"), tools);
    return object;
  };

  registry.register_manifest(plugin(
      QStringLiteral("sketch"), QStringLiteral("Эскиз"), 0,
      QJsonArray{workspace(QStringLiteral("sketch"), QStringLiteral("Эскиз"),
                           QStringLiteral("none"), 0)},
      QJsonArray{}));
  registry.register_manifest(plugin(
      QStringLiteral("sketch-draw"), QStringLiteral("Инструменты рисования"), 1,
      QJsonArray{},
      QJsonArray{tool(QStringLiteral("select"), QStringLiteral("Выбор"), 0),
                 tool(QStringLiteral("line"), QStringLiteral("Линия"), 1),
                 tool(QStringLiteral("polyline"), QStringLiteral("Ломаная"), 2),
                 tool(QStringLiteral("spline"), QStringLiteral("Сплайн"), 3),
                 tool(QStringLiteral("rectangle"), QStringLiteral("Прямоуг."), 4),
                 tool(QStringLiteral("circle"), QStringLiteral("Окружн."), 5),
                 tool(QStringLiteral("arc"), QStringLiteral("Дуга"), 6)}));
  registry.register_manifest(plugin(
      QStringLiteral("sketch-dimension"), QStringLiteral("Размеры"), 2,
      QJsonArray{},
      QJsonArray{tool(QStringLiteral("dimension"), QStringLiteral("Размер"), 7)}));
  registry.register_manifest(plugin(
      QStringLiteral("sketch-edit"), QStringLiteral("Редактирование эскиза"), 3,
      QJsonArray{},
      QJsonArray{tool(QStringLiteral("trim"), QStringLiteral("Обрезать"), 8),
                 tool(QStringLiteral("extend"), QStringLiteral("Удлинить"), 9),
                 tool(QStringLiteral("chamfer"), QStringLiteral("Фаска"), 10),
                 tool(QStringLiteral("fillet"), QStringLiteral("Скруглить"), 11)}));
  registry.register_manifest(plugin(
      QStringLiteral("sketch-features"), QStringLiteral("Возможности эскиза"), 4,
      QJsonArray{},
      QJsonArray{
          action(QStringLiteral("sketchText"), QStringLiteral("Текст"),
                 QStringLiteral("script"), QStringLiteral("none"), QString(), 12),
          action(QStringLiteral("sketchFont"), QStringLiteral("Шрифт"),
                 QStringLiteral("script"), QStringLiteral("sketch_support"),
                 QStringLiteral("Импортировать TTF/OTF-текст в новый эскиз на опоре"), 13),
          action(QStringLiteral("sketchPattern"), QStringLiteral("Массив"),
                 QStringLiteral("select"), QStringLiteral("none"), QString(), 14),
          action(QStringLiteral("sketchCircularPattern"), QStringLiteral("Круг"),
                 QStringLiteral("arc"), QStringLiteral("none"), QString(), 15),
          action(QStringLiteral("sketchMirror"), QStringLiteral("Симметр."),
                 QStringLiteral("mirror"), QStringLiteral("none"), QString(), 16),
          action(QStringLiteral("sketchFill"), QStringLiteral("Заполнить"),
                 QStringLiteral("fill"), QStringLiteral("sketch_support"),
                 QStringLiteral("Заполнить замкнутую область ромбами (нужен эскиз на грани тела)"), 17),
          action(QStringLiteral("sketchHoneycomb"), QStringLiteral("Соты"),
                 QStringLiteral("fill"), QStringLiteral("sketch_support"),
                 QStringLiteral("Заполнить замкнутую область шестиугольниками (нужен эскиз на грани тела)"), 18)}));
  registry.register_manifest(plugin(
      QStringLiteral("part"), QStringLiteral("Деталь"), 10,
      QJsonArray{workspace(QStringLiteral("part"), QStringLiteral("Деталь"),
                           QStringLiteral("modeling"), 10)},
      QJsonArray{}));
  registry.register_manifest(plugin(
      QStringLiteral("assembly"), QStringLiteral("Сборка"), 20,
      QJsonArray{workspace(QStringLiteral("assembly"), QStringLiteral("Сборка"),
                           QStringLiteral("assembly"), 20)},
      QJsonArray{}));
  registry.register_manifest(plugin(
      QStringLiteral("drawing"), QStringLiteral("Чертёж"), 30,
      QJsonArray{workspace(QStringLiteral("drawing"), QStringLiteral("Чертёж"),
                           QStringLiteral("modeling"), 30)},
      QJsonArray{}));
}

namespace {
QObject* plugin_registry_singleton(QQmlEngine*, QJSEngine*) {
  PluginRegistry* registry = PluginRegistry::instance();
  QQmlEngine::setObjectOwnership(registry, QQmlEngine::CppOwnership);
  return registry;
}
}  // namespace

void register_plugin_qml_types() {
  qmlRegisterSingletonType<PluginRegistry>(
      "SketchCAD.Plugins", 1, 0, "PluginRegistry", plugin_registry_singleton);
}
