#include <QtTest>

#include <QJsonArray>
#include <QJsonObject>
#include <QSignalSpy>

#include "plugins/plugin_registry.h"

namespace {

QJsonObject valid_manifest(const QString& id = QStringLiteral("test"),
                           const QString& runtime = QStringLiteral("builtin")) {
  QJsonObject manifest;
  manifest.insert(QStringLiteral("id"), id);
  manifest.insert(QStringLiteral("title"), QStringLiteral("Тест"));
  manifest.insert(QStringLiteral("version"), QStringLiteral("1.0.0"));
  manifest.insert(QStringLiteral("runtime"), runtime);
  manifest.insert(QStringLiteral("order"), 90);
  QJsonObject workspace;
  workspace.insert(QStringLiteral("id"), id + QStringLiteral("-ws"));
  workspace.insert(QStringLiteral("title"), QStringLiteral("Тест WS"));
  workspace.insert(QStringLiteral("requires"), QStringLiteral("none"));
  workspace.insert(QStringLiteral("page"), QStringLiteral("qrc:/Test.qml"));
  workspace.insert(QStringLiteral("order"), 90);
  manifest.insert(QStringLiteral("workspaces"), QJsonArray{workspace});
  QJsonObject tool;
  tool.insert(QStringLiteral("id"), QStringLiteral("op"));
  tool.insert(QStringLiteral("label"), QStringLiteral("Операция"));
  tool.insert(QStringLiteral("icon"), QStringLiteral("rectangle"));
  tool.insert(QStringLiteral("workspace"), id + QStringLiteral("-ws"));
  tool.insert(QStringLiteral("kind"), QStringLiteral("command"));
  tool.insert(QStringLiteral("order"), 1);
  manifest.insert(QStringLiteral("tools"), QJsonArray{tool});
  return manifest;
}

QStringList ids(const QVariantList& rows) {
  QStringList result;
  for (const QVariant& row : rows) result << row.toMap().value(QStringLiteral("id")).toString();
  return result;
}

}  // namespace

class PluginRegistryTest : public QObject {
  Q_OBJECT
 private slots:
  void builtin_plugins_provide_workspaces_and_sketch_tools() {
    PluginRegistry registry;
    register_builtin_plugins(registry);
    const QStringList workspace_ids = ids(registry.workspaces());
    QCOMPARE(workspace_ids, QStringList({"sketch", "part", "assembly", "drawing"}));
    QCOMPARE(registry.workspaces().at(0).toMap().value("title").toString(),
             QStringLiteral("Эскиз"));
    QCOMPARE(registry.workspaces().at(1).toMap().value("requires").toString(),
             QStringLiteral("modeling"));
    QCOMPARE(registry.workspaces().at(2).toMap().value("requires").toString(),
             QStringLiteral("assembly"));
    QCOMPARE(registry.workspaces().at(1).toMap().value("available").toBool(), true);

    const QStringList tool_ids = ids(registry.tools(QStringLiteral("sketch")));
    QCOMPARE(tool_ids, QStringList({"select", "line", "polyline", "spline",
                                    "rectangle", "circle", "arc", "dimension",
                                    "trim", "extend", "chamfer", "fillet",
                                    "sketchText", "sketchFont", "sketchPattern",
                                    "sketchCircularPattern", "sketchMirror",
                                    "sketchFill", "sketchHoneycomb"}));
    // The display name stays under `name` for the QML delegate.
    QCOMPARE(registry.tools(QStringLiteral("sketch")).at(1).toMap().value("name").toString(),
             QStringLiteral("line"));
    QCOMPARE(registry.tools(QStringLiteral("sketch")).at(1).toMap().value("label").toString(),
             QStringLiteral("Линия"));
    const QVariantMap text_tool =
        registry.tools(QStringLiteral("sketch")).at(12).toMap();
    QCOMPARE(text_tool.value("kind").toString(), QStringLiteral("action"));
    QCOMPARE(text_tool.value("label").toString(), QStringLiteral("Текст"));
    QCOMPARE(text_tool.value("icon").toString(), QStringLiteral("script"));
    const QVariantMap fill_tool =
        registry.tools(QStringLiteral("sketch")).at(17).toMap();
    QCOMPARE(fill_tool.value("requires").toString(),
             QStringLiteral("sketch_support"));
    QVERIFY(fill_tool.value("tooltip").toString().length() > 0);
    QCOMPARE(registry.tools(QStringLiteral("sketch")).at(1).toMap()
                 .value("requires").toString(), QStringLiteral("none"));
    QVERIFY(registry.tools(QStringLiteral("part")).isEmpty());
    QVERIFY(registry.tools(QStringLiteral("missing")).isEmpty());
    QVERIFY(registry.workspace(QStringLiteral("part")).value("page").toString().isEmpty());
  }

  void manifest_registers_workspace_tool_and_page() {
    PluginRegistry registry;
    QString error;
    QVERIFY2(registry.register_manifest(valid_manifest(), &error), qPrintable(error));
    QCOMPARE(ids(registry.workspaces()), QStringList({"test-ws"}));
    const QVariantMap workspace = registry.workspace(QStringLiteral("test-ws"));
    QCOMPARE(workspace.value("page").toString(), QStringLiteral("qrc:/Test.qml"));
    QCOMPARE(workspace.value("title").toString(), QStringLiteral("Тест WS"));
    QCOMPARE(workspace.value("available").toBool(), true);
    QCOMPARE(ids(registry.tools(QStringLiteral("test-ws"))), QStringList({"op"}));
    QCOMPARE(registry.tools(QStringLiteral("test-ws")).at(0).toMap()
                 .value("label").toString(),
             QStringLiteral("Операция"));
  }

  void invalid_manifests_are_rejected_without_partial_registration() {
    {
      PluginRegistry registry;
      register_builtin_plugins(registry);
      const int before = registry.workspaces().size();
      QJsonObject manifest = valid_manifest();
      manifest.remove(QStringLiteral("id"));
      QString error;
      QVERIFY(!registry.register_manifest(manifest, &error));
      QVERIFY(!error.isEmpty());
      QCOMPARE(registry.workspaces().size(), before);
    }
    {
      PluginRegistry registry;
      register_builtin_plugins(registry);
      const int before = registry.workspaces().size();
      QVERIFY(registry.register_manifest(valid_manifest("test")));
      QString error;
      QVERIFY(!registry.register_manifest(valid_manifest("test"), &error));
      QCOMPARE(error, QStringLiteral("duplicate_plugin"));
      QCOMPARE(registry.workspaces().size(), before + 1);
    }
    {
      PluginRegistry registry;
      QJsonObject manifest = valid_manifest("runtime-test", "wasm2");
      QString error;
      QVERIFY(!registry.register_manifest(manifest, &error));
      QVERIFY(!error.isEmpty());
      QVERIFY(registry.workspaces().isEmpty());
    }
    {
      PluginRegistry registry;
      register_builtin_plugins(registry);
      QJsonObject manifest = valid_manifest();
      QJsonArray workspaces = manifest.value("workspaces").toArray();
      QJsonObject duplicate = workspaces.at(0).toObject();
      duplicate.insert("id", QStringLiteral("sketch"));
      workspaces.append(duplicate);
      manifest.insert("workspaces", workspaces);
      QString error;
      const int before = registry.workspaces().size();
      QVERIFY(!registry.register_manifest(manifest, &error));
      QCOMPARE(error, QStringLiteral("duplicate_workspace"));
      QCOMPARE(registry.workspaces().size(), before);
    }
    {
      PluginRegistry registry;
      QJsonObject manifest = valid_manifest();
      QJsonArray tools = manifest.value("tools").toArray();
      QJsonObject tool = tools.at(0).toObject();
      tool.insert("workspace", QStringLiteral("missing"));
      tools.append(tool);
      manifest.insert("tools", tools);
      QString error;
      QVERIFY(!registry.register_manifest(manifest, &error));
      QCOMPARE(error, QStringLiteral("unknown_tool_workspace"));
      QVERIFY(registry.workspaces().isEmpty());
    }
    {
      PluginRegistry registry;
      QJsonObject manifest = valid_manifest();
      QJsonArray tools = manifest.value("tools").toArray();
      QJsonObject tool = tools.at(0).toObject();
      tool.remove("label");
      manifest.insert("tools", QJsonArray{tool});
      QString error;
      QVERIFY(!registry.register_manifest(manifest, &error));
      QVERIFY(!error.isEmpty());
      QVERIFY(registry.workspaces().isEmpty());
    }
    {
      PluginRegistry registry;
      QJsonObject manifest = valid_manifest();
      QJsonArray workspaces = manifest.value("workspaces").toArray();
      QJsonObject workspace = workspaces.at(0).toObject();
      workspace.insert("requires", QStringLiteral("magic"));
      manifest.insert("workspaces", QJsonArray{workspace});
      QString error;
      QVERIFY(!registry.register_manifest(manifest, &error));
      QVERIFY(!error.isEmpty());
    }
  }

  void wasm_manifest_is_listed_but_unavailable() {
    PluginRegistry registry;
    QString error;
    QVERIFY2(registry.register_manifest(valid_manifest("wasm-plugin", "wasm")),
             qPrintable(error));
    const QVariantMap workspace = registry.workspace(QStringLiteral("wasm-plugin-ws"));
    QCOMPARE(workspace.value("runtime").toString(), QStringLiteral("wasm"));
    QCOMPARE(workspace.value("available").toBool(), false);
    QCOMPARE(workspace.value("unavailable_reason").toString(),
             QStringLiteral("runtime_unavailable"));
    QCOMPARE(registry.tools(QStringLiteral("wasm-plugin-ws")).at(0).toMap()
                 .value("available").toBool(),
             false);
  }

  void tools_are_sorted_by_order_across_plugins() {
    PluginRegistry registry;
    QString error;
    QVERIFY2(registry.register_manifest(valid_manifest("alpha")), qPrintable(error));

    QJsonObject beta = valid_manifest("beta");
    beta.insert(QStringLiteral("order"), 10);
    QJsonArray beta_workspaces = beta.value("workspaces").toArray();
    QJsonObject beta_ws = beta_workspaces.at(0).toObject();
    beta_ws.insert("id", QStringLiteral("beta-ws"));
    beta_ws.insert("page", QString());
    beta_ws.insert("order", 1);
    beta_workspaces.replace(0, beta_ws);
    beta.insert("workspaces", beta_workspaces);
    // The beta plugin contributes a tool to the alpha workspace, ordered
    // before the alpha tool; tools from several plugins share one rail.
    QJsonObject shared_tool;
    shared_tool.insert("id", QStringLiteral("op2"));
    shared_tool.insert("label", QStringLiteral("Вторая операция"));
    shared_tool.insert("icon", QStringLiteral("circle"));
    shared_tool.insert("workspace", QStringLiteral("alpha-ws"));
    shared_tool.insert("kind", QStringLiteral("command"));
    shared_tool.insert("order", 0);
    beta.insert("tools", QJsonArray{shared_tool});

    QVERIFY2(registry.register_manifest(beta), qPrintable(error));
    QCOMPARE(ids(registry.workspaces()),
             QStringList({"beta-ws", "alpha-ws"}));
    QCOMPARE(ids(registry.tools(QStringLiteral("alpha-ws"))),
             QStringList({"op2", "op"}));
    QCOMPARE(ids(registry.tools(QStringLiteral("beta-ws"))), QStringList());
  }

  void action_tools_accept_kind_requires_and_tooltip_only_where_valid() {
    PluginRegistry registry;
    QJsonObject manifest = valid_manifest();
    QJsonArray tools = manifest.value("tools").toArray();
    QJsonObject tool = tools.at(0).toObject();
    tool.insert("kind", QStringLiteral("action"));
    tool.insert("requires", QStringLiteral("sketch_support"));
    tool.insert("tooltip", QStringLiteral("Подсказка"));
    manifest.insert("tools", QJsonArray{tool});
    QString error;
    QVERIFY2(registry.register_manifest(manifest, &error), qPrintable(error));
    const QVariantMap registered =
        registry.tools(QStringLiteral("test-ws")).at(0).toMap();
    QCOMPARE(registered.value("kind").toString(), QStringLiteral("action"));
    QCOMPARE(registered.value("requires").toString(),
             QStringLiteral("sketch_support"));
    QCOMPARE(registered.value("tooltip").toString(),
             QStringLiteral("Подсказка"));

    PluginRegistry bad_requires;
    tool.insert("requires", QStringLiteral("magic"));
    manifest.insert("tools", QJsonArray{tool});
    QVERIFY(!bad_requires.register_manifest(manifest, &error));
    QVERIFY(!error.isEmpty());

    PluginRegistry bad_kind;
    tool.insert("requires", QStringLiteral("none"));
    tool.insert("kind", QStringLiteral("magic"));
    manifest.insert("tools", QJsonArray{tool});
    QVERIFY(!bad_kind.register_manifest(manifest, &error));
    QVERIFY(!error.isEmpty());
  }

  void active_workspace_rejects_unknown_and_notifies() {
    PluginRegistry registry;
    QSignalSpy changed(&registry, &PluginRegistry::active_changed);
    register_builtin_plugins(registry);
    registry.set_active_workspace(QStringLiteral("part"));
    QCOMPARE(registry.active_workspace(), QStringLiteral("part"));
    QCOMPARE(changed.count(), 1);
    registry.set_active_workspace(QStringLiteral("missing"));
    QCOMPARE(registry.active_workspace(), QStringLiteral("part"));
    QCOMPARE(changed.count(), 1);
    registry.set_active_workspace(QStringLiteral("part"));
    QCOMPARE(changed.count(), 1);
  }
};

QTEST_GUILESS_MAIN(PluginRegistryTest)
#include "plugin_registry_test.moc"
