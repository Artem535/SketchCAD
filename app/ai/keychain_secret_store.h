#pragma once

#include <QString>

#include <memory>

// Small seam around the platform secret store. Production uses Qt Keychain;
// tests use an in-memory implementation. A secret is never persisted by this
// interface anywhere except the store itself.
class SecretStore {
 public:
  virtual ~SecretStore() = default;
  virtual bool available(QString* error = nullptr) const = 0;
  // Returns false with an empty error when the entry does not exist.
  virtual bool load(const QString& key, QString* secret,
                    QString* error = nullptr) = 0;
  virtual bool store(const QString& key, const QString& secret,
                     QString* error = nullptr) = 0;
  // Removing a missing entry is a success.
  virtual bool remove(const QString& key, QString* error = nullptr) = 0;
};

inline constexpr auto kSecretService = "SketchCAD";
inline constexpr auto kAiApiKeyName = "ai-api-key";

std::shared_ptr<SecretStore> make_keychain_secret_store(
    const QString& service = QString::fromLatin1(kSecretService));
std::shared_ptr<SecretStore> make_memory_secret_store();
