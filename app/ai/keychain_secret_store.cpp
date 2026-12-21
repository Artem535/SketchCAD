#include "keychain_secret_store.h"

#include <QEventLoop>
#include <QHash>
#include <QObject>

#include <qtkeychain/keychain.h>

#include <utility>

namespace {

QString job_error(const QKeychain::Job& job) {
  if (!job.errorString().isEmpty()) return job.errorString();
  switch (job.error()) {
    case QKeychain::NoBackendAvailable:
      return QStringLiteral("Системное хранилище ключей недоступно: нет безопасного бэкенда.");
    case QKeychain::AccessDeniedByUser:
      return QStringLiteral("Доступ к системному хранилищу ключей отклонён пользователем.");
    case QKeychain::AccessDenied:
      return QStringLiteral("Доступ к системному хранилищу ключей запрещён.");
    case QKeychain::EntryNotFound:
      return QStringLiteral("Ключ не найден в системном хранилище.");
    case QKeychain::CouldNotDeleteEntry:
      return QStringLiteral("Не удалось удалить ключ из системного хранилища.");
    case QKeychain::NotImplemented:
      return QStringLiteral("Системное хранилище ключей не поддерживается на этой платформе.");
    case QKeychain::OtherError:
      return QStringLiteral("Ошибка системного хранилища ключей.");
    case QKeychain::NoError:
      return {};
  }
  return {};
}

// QtKeychain jobs are asynchronous. The settings UI is modal and expects a
// result (including a possible system keyring prompt), so wait for the job
// while the nested event loop lets the prompt run.
void wait_for_job(QKeychain::Job& job) {
  QEventLoop loop;
  bool finished = false;
  QObject::connect(&job, &QKeychain::Job::finished, &loop,
                   [&finished, &loop](QKeychain::Job*) {
                     finished = true;
                     loop.quit();
                   });
  job.start();
  if (!finished) loop.exec();
}

class KeychainSecretStore final : public SecretStore {
 public:
  explicit KeychainSecretStore(QString service) : service_(std::move(service)) {}

  bool available(QString* error) const override {
    if (QKeychain::isAvailable()) return true;
    if (error)
      *error = QStringLiteral(
          "Системное хранилище ключей недоступно: нет безопасного бэкенда.");
    return false;
  }

  bool store(const QString& key, const QString& secret,
             QString* error) override {
    if (!available(error)) return false;
    QKeychain::WritePasswordJob job(service_);
    job.setAutoDelete(false);
    job.setInsecureFallback(false);
    job.setKey(key);
    job.setTextData(secret);
    wait_for_job(job);
    if (job.error() != QKeychain::NoError) {
      if (error) *error = job_error(job);
      return false;
    }
    return true;
  }

  bool load(const QString& key, QString* secret, QString* error) override {
    if (secret) secret->clear();
    if (!available(error)) return false;
    QKeychain::ReadPasswordJob job(service_);
    job.setAutoDelete(false);
    job.setInsecureFallback(false);
    job.setKey(key);
    wait_for_job(job);
    if (job.error() == QKeychain::EntryNotFound) return false;
    if (job.error() != QKeychain::NoError) {
      if (error) *error = job_error(job);
      return false;
    }
    if (secret) *secret = job.textData();
    return true;
  }

  bool remove(const QString& key, QString* error) override {
    if (!available(error)) return false;
    QKeychain::DeletePasswordJob job(service_);
    job.setAutoDelete(false);
    job.setInsecureFallback(false);
    job.setKey(key);
    wait_for_job(job);
    if (job.error() == QKeychain::NoError ||
        job.error() == QKeychain::EntryNotFound)
      return true;
    if (error) *error = job_error(job);
    return false;
  }

 private:
  QString service_;
};

class MemorySecretStore final : public SecretStore {
 public:
  bool available(QString*) const override { return true; }

  bool load(const QString& key, QString* secret, QString* error) override {
    if (secret) secret->clear();
    if (error) error->clear();
    const auto found = secrets_.find(key);
    if (found == secrets_.end()) return false;
    if (secret) *secret = found.value();
    return true;
  }

  bool store(const QString& key, const QString& secret,
             QString* error) override {
    if (error) error->clear();
    secrets_.insert(key, secret);
    return true;
  }

  bool remove(const QString& key, QString* error) override {
    if (error) error->clear();
    secrets_.remove(key);
    return true;
  }

 private:
  QHash<QString, QString> secrets_;
};

}  // namespace

std::shared_ptr<SecretStore> make_keychain_secret_store(const QString& service) {
  return std::make_shared<KeychainSecretStore>(service);
}

std::shared_ptr<SecretStore> make_memory_secret_store() {
  return std::make_shared<MemorySecretStore>();
}
