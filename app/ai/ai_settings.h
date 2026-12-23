#pragma once

#include <QObject>
#include <QString>

#include <memory>

#include "keychain_secret_store.h"

class QSettings;

// AI connection settings: non-secret base URL/model live in QSettings, the API
// key only lives in a SecretStore. The key is intentionally not a Q_PROPERTY,
// so QML can submit a new key but never read the stored one back.
class AiSettings : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString baseUrl READ base_url NOTIFY changed)
  Q_PROPERTY(QString model READ model NOTIFY changed)
  Q_PROPERTY(QString reasoningEffort READ reasoning_effort NOTIFY changed)
  Q_PROPERTY(int houseRounds READ house_rounds NOTIFY changed)
  Q_PROPERTY(int judgeSamples READ judge_samples NOTIFY changed)
  Q_PROPERTY(bool hasKey READ has_key NOTIFY changed)
  Q_PROPERTY(bool keychainAvailable READ keychain_available NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
 public:
  explicit AiSettings(QObject* parent = nullptr);
  // Test/helper seam: inject the secret store. An empty settings path uses
  // the normal application QSettings scope.
  AiSettings(std::shared_ptr<SecretStore> store, const QString& settings_file,
             QObject* parent = nullptr);
  AiSettings(std::shared_ptr<SecretStore> store, QObject* parent = nullptr);
  ~AiSettings() override;

  QString base_url() const { return base_url_; }
  QString model() const { return model_; }
  QString reasoning_effort() const { return reasoning_effort_; }
  int house_rounds() const { return house_rounds_; }
  int judge_samples() const { return judge_samples_; }
  bool has_key() const { return has_key_; }
  bool keychain_available() const { return keychain_available_; }
  QString error() const { return error_; }
  QString status() const { return status_; }
  // Never exposed to QML. Empty means "no key in the secret store"; callers
  // may still fall back to the environment/file key.
  QString api_key() const { return api_key_; }

  Q_INVOKABLE bool save(const QString& base_url, const QString& model,
                        const QString& key);
  Q_INVOKABLE bool save_reasoning_effort(const QString& effort);
  Q_INVOKABLE bool save_house_loop(int rounds, int samples);
  Q_INVOKABLE bool remove_key();
  Q_INVOKABLE void reload();

 signals:
  void changed();

 private:
  void load();
  bool persist_non_secret();

  std::shared_ptr<SecretStore> store_;
  std::unique_ptr<QSettings> settings_;
  QString base_url_;
  QString model_;
  QString reasoning_effort_ = QStringLiteral("high");
  int house_rounds_ = 3;
  int judge_samples_ = 1;
  QString api_key_;
  QString error_;
  QString status_;
  bool has_key_ = false;
  bool keychain_available_ = false;
};
