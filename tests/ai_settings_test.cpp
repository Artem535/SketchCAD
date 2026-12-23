#include "ai_settings.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <memory>

namespace {
class FailingSecretStore final : public SecretStore {
 public:
  bool available(QString* error = nullptr) const override {
    if (error)
      *error = QStringLiteral("No secure backend for test");
    return false;
  }
  bool load(const QString&, QString*, QString* error = nullptr) override {
    if (error) *error = QStringLiteral("No secure backend for test");
    return false;
  }
  bool store(const QString&, const QString&, QString* error = nullptr) override {
    if (error) *error = QStringLiteral("No secure backend for test");
    return false;
  }
  bool remove(const QString&, QString* error = nullptr) override {
    if (error) *error = QStringLiteral("No secure backend for test");
    return false;
  }
};

QString read_file(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return {};
  return QString::fromUtf8(file.readAll());
}
}  // namespace

class AiSettingsTest : public QObject {
  Q_OBJECT
 private slots:
  void persists_non_secret_settings_and_keychain_secret_separately() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dir.filePath("settings.ini");
    const auto store = make_memory_secret_store();
    {
      AiSettings settings(store, file);
      QVERIFY(settings.save(QStringLiteral("https://gateway.example/v1"),
                            QStringLiteral("model-x"),
                            QStringLiteral("sk-secret-value")));
      QVERIFY(settings.error().isEmpty());
      QCOMPARE(settings.base_url(),
               QStringLiteral("https://gateway.example/v1"));
      QCOMPARE(settings.model(), QStringLiteral("model-x"));
      QVERIFY(settings.has_key());
      QCOMPARE(settings.api_key(), QStringLiteral("sk-secret-value"));
    }
    const QString ini = read_file(file);
    QVERIFY(!ini.isEmpty());
    QVERIFY2(!ini.contains(QStringLiteral("sk-secret-value")),
             qPrintable(ini));
    AiSettings restarted(store, file);
    QCOMPARE(restarted.base_url(),
             QStringLiteral("https://gateway.example/v1"));
    QCOMPARE(restarted.model(), QStringLiteral("model-x"));
    QVERIFY(restarted.has_key());
    QCOMPARE(restarted.api_key(), QStringLiteral("sk-secret-value"));
    QVERIFY(restarted.remove_key());
    QVERIFY(!restarted.has_key());
    QVERIFY(restarted.api_key().isEmpty());
    AiSettings after_remove(store, file);
    QVERIFY(!after_remove.has_key());
    QVERIFY(!read_file(file).contains(QStringLiteral("sk-secret-value")));
  }

  void speed_settings_default_persist_and_validate() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dir.filePath("settings.ini");
    const auto store = make_memory_secret_store();
    {
      AiSettings settings(store, file);
      QCOMPARE(settings.house_rounds(), 3);
      QCOMPARE(settings.judge_samples(), 1);
      QCOMPARE(settings.reasoning_effort(), QStringLiteral("high"));
      QVERIFY(settings.save_house_loop(5, 2));
      QCOMPARE(settings.house_rounds(), 5);
      QCOMPARE(settings.judge_samples(), 2);
      QVERIFY(settings.save_reasoning_effort(QStringLiteral("off")));
      QCOMPARE(settings.reasoning_effort(), QStringLiteral("off"));
      QVERIFY(!settings.save_house_loop(0, 1));
      QVERIFY(!settings.save_house_loop(1, 0));
      QVERIFY(!settings.save_house_loop(11, 1));
      QVERIFY(!settings.save_house_loop(1, 6));
      QVERIFY(!settings.save_reasoning_effort(QStringLiteral("invalid")));
    }
    AiSettings restarted(store, file);
    QCOMPARE(restarted.house_rounds(), 5);
    QCOMPARE(restarted.judge_samples(), 2);
    QCOMPARE(restarted.reasoning_effort(), QStringLiteral("off"));
  }

  void reasoning_defaults_high_and_persists() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dir.filePath("settings.ini");
    const auto store = make_memory_secret_store();
    {
      AiSettings settings(store, file);
      QCOMPARE(settings.reasoning_effort(), QStringLiteral("high"));
      QVERIFY(settings.save_reasoning_effort(QStringLiteral("max")));
      QCOMPARE(settings.reasoning_effort(), QStringLiteral("max"));
      QVERIFY(!settings.save_reasoning_effort(QStringLiteral("invalid")));
    }
    AiSettings restarted(store, file);
    QCOMPARE(restarted.reasoning_effort(), QStringLiteral("max"));
  }

  void rejects_invalid_base_url_and_model() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto store = make_memory_secret_store();
    AiSettings settings(store, dir.filePath("settings.ini"));
    QVERIFY(!settings.save(QStringLiteral("ftp://example.com"),
                           QStringLiteral("model"), QString()));
    QVERIFY(!settings.error().isEmpty());
    QVERIFY(!settings.save(QStringLiteral("https://example.com"),
                           QString(), QString()));
    QVERIFY(!settings.save(QStringLiteral("not a url"),
                           QStringLiteral("model"), QString()));
    QVERIFY(!settings.has_key());
  }

  void keychain_store_reports_missing_backend_explicitly() {
    const auto store = make_keychain_secret_store(
        QStringLiteral("SketchCADTest"));
    QString error;
    if (store->available(&error)) QSKIP("A secure keyring is available; not probing it.");
    QVERIFY(!error.isEmpty());
    QString secret;
    QVERIFY(!store->load(QStringLiteral("probe"), &secret, &error));
    QVERIFY(!error.isEmpty());
    QVERIFY(!store->store(QStringLiteral("probe"), QStringLiteral("secret"),
                          &error));
    QVERIFY(!error.isEmpty());
  }

  void unavailable_keychain_does_not_fall_back_to_plaintext() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString file = dir.filePath("settings.ini");
    auto store = std::make_shared<FailingSecretStore>();
    AiSettings settings(store, file);
    QVERIFY(!settings.keychain_available());
    QVERIFY(!settings.save(QStringLiteral("https://example.com"),
                           QStringLiteral("model"), QStringLiteral("secret")));
    QVERIFY(!settings.has_key());
    QVERIFY(settings.api_key().isEmpty());
    QVERIFY(!settings.error().isEmpty());
    // The non-secret values may still be persisted, but the secret must not.
    QVERIFY(!read_file(file).contains(QStringLiteral("secret")));
  }
};

QTEST_GUILESS_MAIN(AiSettingsTest)
#include "ai_settings_test.moc"
