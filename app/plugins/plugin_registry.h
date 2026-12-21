#pragma once

#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QString>

#include <memory>

class QJsonObject;

// Registry of built-in and future external plugin manifests. A plugin
// contributes workspaces (shell modes) and tools (rail entries). The registry
// is exposed to QML as the SketchCAD.Plugins singleton `PluginRegistry`.
class PluginRegistry : public QObject {
  Q_OBJECT
  Q_PROPERTY(QVariantList plugins READ plugins NOTIFY changed)
  Q_PROPERTY(QVariantList workspaces READ workspaces NOTIFY changed)
  Q_PROPERTY(QString active_workspace READ active_workspace WRITE set_active_workspace
                 NOTIFY active_changed)
 public:
  explicit PluginRegistry(QObject* parent = nullptr);
  ~PluginRegistry() override;

  // Process-wide registry with the built-in plugins registered.
  static PluginRegistry* instance();

  // Parses and registers one JSON manifest (plugin-system.adoc). Validation is
  // atomic: a rejected manifest leaves the registry unchanged. `runtime: wasm`
  // is accepted as data but every contribution stays unavailable.
  bool register_manifest(const QJsonObject& manifest, QString* error = nullptr);

  QVariantList plugins() const;
  QVariantList workspaces() const;
  Q_INVOKABLE QVariantList tools(const QString& workspace) const;
  Q_INVOKABLE QVariantMap workspace(const QString& id) const;

  QString active_workspace() const;
  void set_active_workspace(const QString& id);

 signals:
  void changed();
  void active_changed();

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;
};

// Registers the built-in workspaces and the sketch tool providers into
// `registry` (the manifests are built in code, not read from disk).
void register_builtin_plugins(PluginRegistry& registry);

// QML singleton registration, called as a pre-routine by the controller
// library so every executable that loads Main.qml gets SketchCAD.Plugins.
void register_plugin_qml_types();
