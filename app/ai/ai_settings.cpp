#include "ai_settings.h"

#include <QSettings>
#include <QUrl>

#include <utility>

#include "ai_key.h"

namespace {
constexpr int kMaxBaseUrlLength = 2048;
constexpr int kMaxModelLength = 256;

bool valid_base_url(const QString& value) {
  if (value.size() > kMaxBaseUrlLength) return false;
  const QUrl url(value);
  if (!url.isValid() || url.host().isEmpty()) return false;
  const QString scheme = url.scheme().toLower();
  return scheme == QStringLiteral("http") || scheme == QStringLiteral("https");
}
}  // namespace

AiSettings::AiSettings(QObject* parent) : QObject(parent) {
  store_ = make_keychain_secret_store();
  settings_ = std::make_unique<QSettings>();
  load();
}

AiSettings::AiSettings(std::shared_ptr<SecretStore> store,
                       const QString& settings_file, QObject* parent)
    : QObject(parent), store_(std::move(store)) {
  if (store_) {
    settings_ = std::make_unique<QSettings>(settings_file, QSettings::IniFormat);
  } else {
    store_ = make_memory_secret_store();
    settings_ = std::make_unique<QSettings>(settings_file, QSettings::IniFormat);
  }
  load();
}

AiSettings::AiSettings(std::shared_ptr<SecretStore> store, QObject* parent)
    : QObject(parent),
      store_(store ? std::move(store) : make_memory_secret_store()),
      settings_(std::make_unique<QSettings>()) {
  load();
}

AiSettings::~AiSettings() = default;

void AiSettings::reload() {
  load();
  emit changed();
}

void AiSettings::load() {
  error_.clear();
  status_.clear();
  api_key_.clear();
  has_key_ = false;
  if (!settings_) return;
  base_url_ = settings_->value(QStringLiteral("ai/baseUrl"),
                               default_ai_base_url())
                  .toString()
                  .trimmed();
  if (base_url_.isEmpty()) base_url_ = default_ai_base_url();
  model_ = settings_->value(QStringLiteral("ai/model"), default_ai_model())
               .toString()
               .trimmed();
  if (model_.isEmpty()) model_ = default_ai_model();
  reasoning_effort_ = settings_
                          ->value(QStringLiteral("ai/reasoningEffort"),
                                  qEnvironmentVariable("AI_REASONING_EFFORT",
                                                       "high"))
                          .toString()
                          .trimmed()
                          .toLower();
  if (reasoning_effort_ != QStringLiteral("off") &&
      reasoning_effort_ != QStringLiteral("low") &&
      reasoning_effort_ != QStringLiteral("high") &&
      reasoning_effort_ != QStringLiteral("max")) {
    reasoning_effort_ = QStringLiteral("high");
  }
  house_rounds_ = settings_->value(QStringLiteral("ai/houseRounds"), 3).toInt();
  if (house_rounds_ < 1 || house_rounds_ > 10) house_rounds_ = 3;
  judge_samples_ =
      settings_->value(QStringLiteral("ai/judgeSamples"), 1).toInt();
  if (judge_samples_ < 1 || judge_samples_ > 5) judge_samples_ = 1;
  QString availability_error;
  keychain_available_ = store_ && store_->available(&availability_error);
  if (!keychain_available_) {
    error_ = availability_error;
  } else {
    QString key;
    QString store_error;
    if (store_->load(QString::fromLatin1(kAiApiKeyName), &key, &store_error)) {
      api_key_ = key;
      has_key_ = !key.isEmpty();
    } else if (!store_error.isEmpty()) {
      error_ = store_error;
    }
  }
}

bool AiSettings::persist_non_secret() {
  if (!settings_) return false;
  settings_->setValue(QStringLiteral("ai/baseUrl"), base_url_);
  settings_->setValue(QStringLiteral("ai/model"), model_);
  settings_->setValue(QStringLiteral("ai/reasoningEffort"), reasoning_effort_);
  settings_->setValue(QStringLiteral("ai/houseRounds"), house_rounds_);
  settings_->setValue(QStringLiteral("ai/judgeSamples"), judge_samples_);
  settings_->sync();
  if (settings_->status() != QSettings::NoError) {
    error_ = tr("Не удалось сохранить настройки на диск.");
    return false;
  }
  return true;
}

bool AiSettings::save(const QString& base_url, const QString& model,
                      const QString& key) {
  error_.clear();
  const QString clean_url = base_url.trimmed();
  const QString clean_model = model.trimmed();
  const QString clean_key = key.trimmed();
  if (!valid_base_url(clean_url)) {
    error_ = tr("Укажите корректный base URL с http:// или https://.");
    emit changed();
    return false;
  }
  if (clean_model.isEmpty() || clean_model.size() > kMaxModelLength) {
    error_ = tr("Имя модели не может быть пустым.");
    emit changed();
    return false;
  }
  base_url_ = clean_url;
  model_ = clean_model;
  if (!persist_non_secret()) {
    emit changed();
    return false;
  }
  if (!clean_key.isEmpty()) {
    QString store_error;
    QString availability_error;
    if (!store_ || !store_->available(&availability_error)) {
      error_ = availability_error.isEmpty()
                   ? tr("Системное хранилище ключей недоступно.")
                   : availability_error;
      keychain_available_ = false;
      status_ = tr("Адрес и модель сохранены; ключ не сохранён.");
      emit changed();
      return false;
    }
    if (!store_->store(QString::fromLatin1(kAiApiKeyName), clean_key,
                       &store_error)) {
      error_ = store_error.isEmpty()
                   ? tr("Не удалось сохранить ключ в системном хранилище.")
                   : store_error;
      status_ = tr("Адрес и модель сохранены; ключ не сохранён.");
      emit changed();
      return false;
    }
    api_key_ = clean_key;
    has_key_ = true;
    keychain_available_ = true;
    status_ = tr("Адрес и модель сохранены.");
  } else {
    status_ = tr("Адрес и модель сохранены.");
  }
  emit changed();
  return true;
}

bool AiSettings::save_reasoning_effort(const QString& effort) {
  error_.clear();
  const QString clean = effort.trimmed().toLower();
  if (clean != QStringLiteral("off") && clean != QStringLiteral("low") &&
      clean != QStringLiteral("high") && clean != QStringLiteral("max")) {
    error_ = tr("Допустимые значения рассуждения: off, low, high, max.");
    emit changed();
    return false;
  }
  if (reasoning_effort_ == clean) return true;
  reasoning_effort_ = clean;
  if (!persist_non_secret()) {
    emit changed();
    return false;
  }
  emit changed();
  return true;
}

bool AiSettings::save_house_loop(int rounds, int samples) {
  error_.clear();
  if (rounds < 1 || rounds > 10 || samples < 1 || samples > 5) {
    error_ = tr("Раунды: 1..10, сэмплы судьи: 1..5.");
    emit changed();
    return false;
  }
  if (house_rounds_ == rounds && judge_samples_ == samples) return true;
  house_rounds_ = rounds;
  judge_samples_ = samples;
  if (!persist_non_secret()) {
    emit changed();
    return false;
  }
  emit changed();
  return true;
}

bool AiSettings::remove_key() {
  error_.clear();
  QString store_error;
  if (!store_ || !store_->available(&store_error)) {
    error_ = store_error.isEmpty()
                 ? tr("Системное хранилище ключей недоступно.")
                 : store_error;
    emit changed();
    return false;
  }
  if (!store_->remove(QString::fromLatin1(kAiApiKeyName), &store_error)) {
    error_ = store_error.isEmpty()
                 ? tr("Не удалось удалить ключ из системного хранилища.")
                 : store_error;
    emit changed();
    return false;
  }
  api_key_.clear();
  has_key_ = false;
  status_ = tr("Ключ удалён из системного хранилища.");
  emit changed();
  return true;
}
