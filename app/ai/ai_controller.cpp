#include "ai_controller.h"

#include <QClipboard>
#include <QDebug>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QImage>
#include <QImageReader>
#include <QTemporaryFile>
#include <QUrl>

#include <algorithm>
#include <optional>
#include <utility>

#include "ai_key.h"
#include "ai_settings.h"
#include "drawing_image.h"
#include "part_snapshot.h"
#include "reference_trace.h"
#include "part_controller.h"
#include "qt_http_transport.h"
#include "sketchcad/ai_provider.h"
#include "sketchcad/openai_provider.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/script_model.h"
#include "sketchcad/script_rebuild.h"

namespace {

sketchcad::ScriptBodyCount count_script_bodies(const std::string& script) {
  const auto parsed = sketchcad::parse_script(script);
  if (const auto* failure = std::get_if<sketchcad::ScriptFailure>(&parsed))
    return {0, failure->message};
  const auto built = sketchcad::build_script_model(
      std::get<sketchcad::ScriptProgram>(parsed));
  if (const auto* failure = std::get_if<sketchcad::ScriptFailure>(&built))
    return {0, "script build failed: " + failure->message};
  return {static_cast<int>(std::get<sketchcad::ScriptBuild>(built).solids.size()),
          {}};
}

sketchcad::GeometryCheck check_geometry(
    const sketchcad::PartDefinition& definition) {
  const bool has_solid = std::any_of(
      definition.features.begin(), definition.features.end(),
      [](const sketchcad::PartFeature& feature) {
        return !std::holds_alternative<sketchcad::PartSketch>(feature.operation);
      });
  if (!has_solid) return {true, {}, std::nullopt};
  const auto built = sketchcad::rebuild_part(definition);
  if (const auto* build = std::get_if<sketchcad::PartBuild>(&built))
    return {true, {},
            sketchcad::GeometryObservation{
                build->body.volume, build->body.bounds,
                static_cast<int>(build->bodies.size())}};
  const auto& failure = std::get<sketchcad::PartFailure>(built);
  std::string message =
      "geometry rebuild failed at feature " + std::to_string(failure.feature) +
      " (reason " + std::to_string(static_cast<int>(failure.reason)) + ")";
  if (failure.script_error)
    message += ": " + failure.script_error->message;
  if (failure.reason == sketchcad::PartError::kIneffectiveCut)
    message +=
        ": the cut profile removed no material because it does not intersect "
        "the body. Body-face sketch coordinates start at the face centre, not "
        "the world origin; move the profile toward x=0,y=0 (subtract the "
        "centre of the observed body bounds). Build the closed outer contour "
        "first, then add holes.";
  return {false, std::move(message), std::nullopt};
}

}  // namespace

void AiWorker::run(const QString& goal, const QString& image_path,
                   quint64 generation,
                   const sketchcad::PartDefinition& context,
                   const QString& conversation, const QString& base_url,
                   const QString& model, const QString& api_key) {
  AiBuildResult result;
  const auto key = api_key;
  if (key.isEmpty()) {
    result.errors << "AI key is not configured";
    emit finished(generation, std::move(result));
    return;
  }
  std::vector<std::string> images;
  QString trace_path;
  if (!image_path.trimmed().isEmpty()) {
    QString local_path = image_path;
    if (local_path.startsWith(QStringLiteral("file:"), Qt::CaseInsensitive))
      local_path = QUrl(local_path).toLocalFile();
    QFile file(local_path);
    if (!file.open(QIODevice::ReadOnly)) {
      result.errors << "Cannot read the attached image";
      emit finished(generation, std::move(result));
      return;
    }
    if (file.size() > 8 * 1024 * 1024) {
      result.errors << "Attached image is larger than 8 MiB";
      emit finished(generation, std::move(result));
      return;
    }
    const QFileInfo info(local_path);
    const auto suffix = info.suffix().toLower();
    QString mime;
    if (suffix == "png") mime = "image/png";
    else if (suffix == "jpg" || suffix == "jpeg") mime = "image/jpeg";
    else if (suffix == "webp") mime = "image/webp";
    else if (suffix == "bmp") mime = "image/bmp";
    if (mime.isEmpty()) {
      result.errors << "Unsupported image format (use PNG, JPEG, WebP or BMP)";
      emit finished(generation, std::move(result));
      return;
    }
    QImageReader reader(local_path);
    if (!reader.canRead()) {
      result.errors << "The attached file is not a readable image";
      emit finished(generation, std::move(result));
      return;
    }
    const QByteArray bytes = file.readAll();
    images.push_back(("data:" + mime.toStdString() + ";base64," +
                      bytes.toBase64().toStdString()));
    trace_path = local_path;
  }
  QtHttpTransport transport;
  const sketchcad::OpenAiCompatibleConfig config{
      key.toStdString(), model.toStdString(), base_url.toStdString(),
      qEnvironmentVariable("AI_REASONING_EFFORT", "high").toStdString(),
      qEnvironmentVariable("AI_STREAM", "1") != QStringLiteral("0")};
  sketchcad::OpenAiCompatibleProvider provider(config, transport);
  sketchcad::ModelSession session;
  if (!context.features.empty()) session.seed(context);
  if (!trace_path.isEmpty()) {
    session.set_trace_provider([trace_path](double width) {
      return trace_reference_image(trace_path, width);
    });
  }
  QElapsedTimer preview_timer;
  preview_timer.start();
  const auto on_step = [this, generation, &session, &preview_timer](
                           const sketchcad::AgentStep& step) {
    QString line = QString::number(step.step) + QStringLiteral(". ") +
                   QString::fromStdString(step.tool);
    QString arguments = QString::fromStdString(step.arguments);
    if (arguments.size() > 140) arguments = arguments.left(137) + QStringLiteral("...");
    if (!arguments.isEmpty()) line += QStringLiteral(" ") + arguments;
    if (step.ok) {
      line += QStringLiteral("  ✓");
      if (!step.name.empty())
        line += QStringLiteral(" ") + QString::fromStdString(step.name);
    } else {
      line += QStringLiteral("  ✗ ") + QString::fromStdString(step.error);
    }
    emit progress(generation, line);
    if (step.ok && preview_timer.elapsed() >= 250) {
      preview_timer.restart();
      AiBuildResult partial;
      partial.ok = true;
      partial.definition = session.definition();
      emit preview(generation, std::move(partial));
    }
  };
  constexpr int kMaxAgentSteps = 60;
  sketchcad::AiModelAgent agent(provider, session, check_geometry, on_step);
  agent.set_script_body_counter(count_script_bodies);
  if (!session.definition().features.empty()) {
    const auto initial = check_geometry(session.definition());
    if (initial.ok) agent.set_initial_geometry(initial.observation);
  }
  std::optional<sketchcad::PartDefinition> drawing_definition;
  std::optional<std::string> drawing_url;
  agent.set_drawing_provider([&]() -> std::optional<std::string> {
    const auto& definition = session.definition();
    if (!drawing_definition || !(*drawing_definition == definition)) {
      drawing_definition = definition;
      drawing_url = render_part_drawing_data_url(definition, 1200, 850);
    }
    return drawing_url;
  });
  agent.set_snapshot_provider([&session]() {
    return render_part_snapshot(session.definition());
  });
  agent.set_visual_validation(true);
  QString pending_content;
  QString pending_reasoning;
  QElapsedTimer token_timer;
  token_timer.start();
  const auto flush_tokens = [&] {
    if (pending_content.isEmpty() && pending_reasoning.isEmpty()) return;
    emit token(generation, pending_content, pending_reasoning);
    pending_content.clear();
    pending_reasoning.clear();
    token_timer.restart();
  };
  agent.set_token_callback(
      [&](std::string content, std::string reasoning) {
        if (content.empty() && reasoning.empty()) return;
        pending_content += QString::fromStdString(content);
        pending_reasoning += QString::fromStdString(reasoning);
        if (token_timer.elapsed() >= 80 ||
            pending_content.size() + pending_reasoning.size() >= 4096)
          flush_tokens();
      });
  std::string prompt;
  for (const auto& feature : context.features) {
    if (const auto* script = std::get_if<sketchcad::PartScriptBody>(
            &feature.operation)) {
      prompt += "Current part script (revise this, do not lose unrelated "
                "details):\n" + script->script + "\n\n";
      break;
    }
  }
  prompt += conversation.toStdString();
  if (!prompt.empty() && prompt.back() != '\n') prompt += "\n\n";
  prompt += "Current request:\n" + goal.toStdString();
  const auto outcome = agent.run(std::move(prompt), kMaxAgentSteps,
                                 std::move(images));
  flush_tokens();
  result.ok = outcome.ok;
  result.done = outcome.done;
  result.text = QString::fromStdString(outcome.text);
  result.notes = QString::fromStdString(outcome.notes);
  for (const auto& error : outcome.errors)
    result.errors << QString::fromStdString(error);
  if (outcome.step_limit_reached)
    result.errors << QStringLiteral(
                         "Достигнут лимит шагов AI (%1). Модель неполная; "
                         "упростите запрос или повторите сборку.")
                         .arg(kMaxAgentSteps);
  result.definition = session.definition();
  result.observation = outcome.observation;
  emit finished(generation, std::move(result));
}

AiController::AiController(PartController& part, AiSettings* settings,
                           QObject* parent)
    : QObject(parent), part_(part) {
  if (settings) {
    settings_ = settings;
  } else {
    owned_settings_ =
        std::make_unique<AiSettings>(make_memory_secret_store());
    settings_ = owned_settings_.get();
  }
  qRegisterMetaType<AiBuildResult>("AiBuildResult");
  qRegisterMetaType<sketchcad::PartDefinition>("sketchcad::PartDefinition");
  worker_ = new AiWorker();
  worker_->moveToThread(&thread_);
  connect(&thread_, &QThread::finished, worker_, &QObject::deleteLater);
  connect(worker_, &AiWorker::finished, this, &AiController::finished,
          Qt::QueuedConnection);
  connect(worker_, &AiWorker::progress, this, &AiController::progress,
          Qt::QueuedConnection);
  connect(worker_, &AiWorker::token, this, &AiController::token,
          Qt::QueuedConnection);
  stream_timer_.setSingleShot(true);
  stream_timer_.setInterval(80);
  connect(&stream_timer_, &QTimer::timeout, this, &AiController::flush_stream);
  connect(worker_, &AiWorker::preview, this, &AiController::preview,
          Qt::QueuedConnection);
  thread_.start();
}

AiController::~AiController() {
  thread_.quit();
  thread_.wait();
}

bool AiController::previewing() const {
  return part_.previewing() && part_.preview_kind() == QStringLiteral("ai");
}

bool AiController::can_apply() const {
  return !running_ && previewing() && part_.can_confirm();
}

QVariantList AiController::features() const {
  QVariantList rows;
  if (!has_result_) return rows;
  for (const auto& feature : result_.observation.features) {
    rows.push_back(QVariantMap{{"name", QString::fromStdString(feature.name)},
                               {"kind", QString::fromStdString(feature.kind)}});
  }
  return rows;
}

void AiController::run(const QString& goal, const QString& image_path) {
  if (running_ || goal.trimmed().isEmpty()) return;
  if (previewing()) part_.cancel();
  QString key = settings_ ? settings_->api_key() : QString();
  if (key.isEmpty()) key = load_ai_key();
  if (key.isEmpty()) {
    error_ = QStringLiteral(
        "AI key is not configured. Open settings to enter the key.");
    status_ = QStringLiteral("Ключ не настроен");
    emit changed();
    return;
  }
  const QString base_url = settings_ ? settings_->base_url()
                                     : default_ai_base_url();
  const QString model = settings_ ? settings_->model() : default_ai_model();
  running_ = true;
  has_result_ = false;
  live_preview_ = false;
  result_ = {};
  streaming_text_.clear();
  pending_stream_.clear();
  stream_timer_.stop();
  steps_.clear();
  error_.clear();
  status_ = QStringLiteral("Строю модель…");
  QString transcript;
  for (const auto& message : conversation_) {
    const auto row = message.toMap();
    transcript += QStringLiteral("%1: %2\n")
                      .arg(row.value("role").toString(),
                           row.value("text").toString());
  }
  conversation_.append(
      QVariantMap{{"role", QStringLiteral("user")}, {"text", goal}});
  const auto context = part_.has_extrusion()
                           ? part_.current_definition()
                           : sketchcad::PartDefinition{};
  const auto generation = ++generation_;
  emit changed();
  QMetaObject::invokeMethod(worker_, "run", Qt::QueuedConnection,
                            Q_ARG(QString, goal),
                            Q_ARG(QString, image_path),
                            Q_ARG(quint64, generation),
                            Q_ARG(sketchcad::PartDefinition, context),
                            Q_ARG(QString, transcript),
                            Q_ARG(QString, base_url),
                            Q_ARG(QString, model),
                            Q_ARG(QString, key));
}

void AiController::progress(quint64 generation, const QString& line) {
  if (generation != generation_) return;
  qWarning().noquote() << "AI step:" << line;
  steps_ << line;
  if (!status_.isEmpty())
    status_ = line;
  emit changed();
}

void AiController::token(quint64 generation, const QString& content,
                         const QString& reasoning) {
  if (generation != generation_) return;
  if (!reasoning.isEmpty()) pending_stream_ += reasoning;
  pending_stream_ += content;
  if (!stream_timer_.isActive()) stream_timer_.start();
}

void AiController::flush_stream() {
  if (pending_stream_.isEmpty()) return;
  if (streaming_text_.isEmpty()) streaming_text_ = QStringLiteral("[reasoning]\n");
  streaming_text_ += pending_stream_;
  pending_stream_.clear();
  emit changed();
}

void AiController::preview(quint64 generation, AiBuildResult result) {
  if (generation != generation_ || !running_) return;
  if (part_.begin_ai_preview(result.definition)) {
    live_preview_ = true;
    emit changed();
  }
}

void AiController::finished(quint64 generation, AiBuildResult result) {
  if (generation != generation_) return;
  running_ = false;
  stream_timer_.stop();
  pending_stream_.clear();
  result_ = std::move(result);
  has_result_ = true;
  if (!result_.ok) {
    if (live_preview_ && part_.previewing()) part_.cancel();
    live_preview_ = false;
    error_ = result_.errors.join(QStringLiteral("\n"));
    if (error_.isEmpty()) error_ = QStringLiteral("AI build failed");
    qWarning().noquote() << "AI build failed:" << error_;
    status_ = QStringLiteral("Сборка не удалась");
    QString detail = QStringLiteral("Ошибка: ") + error_;
    if (steps_.size() > 0) {
      detail += QStringLiteral("\n\nПоследние шаги:\n");
      detail += steps_.mid(qMax(0, steps_.size() - 3)).join(QStringLiteral("\n"));
    }
    conversation_.append(
        QVariantMap{{"role", QStringLiteral("assistant")}, {"text", detail}});
    emit changed();
    return;
  }
  if (part_.begin_ai_preview(result_.definition)) {
    status_ = QStringLiteral("Предпросмотр готов");
    error_.clear();
  } else {
    error_ = part_.error();
    status_ = QStringLiteral("Не удалось показать предпросмотр");
  }
  QString reply = result_.notes.trimmed();
  if (reply.isEmpty()) reply = result_.text.trimmed();
  if (reply.isEmpty()) reply = status_;
  conversation_.append(
      QVariantMap{{"role", QStringLiteral("assistant")}, {"text", reply}});
  live_preview_ = false;
  streaming_text_.clear();
  emit changed();
}

bool AiController::has_clipboard_image() const {
  const auto* clipboard = QGuiApplication::clipboard();
  return clipboard && !clipboard->image().isNull();
}

QString AiController::clipboard_image_path() const {
  const auto* clipboard = QGuiApplication::clipboard();
  if (!clipboard || clipboard->image().isNull()) return {};
  QTemporaryFile file(QDir(QDir::tempPath()).filePath(
      QStringLiteral("sketchcad-ai-clipboard-XXXXXX.png")));
  file.setAutoRemove(false);
  if (!file.open()) return {};
  const auto path = file.fileName();
  file.close();
  return clipboard->image().save(path, "PNG") ? path : QString{};
}

void AiController::apply() {
  if (!previewing()) return;
  if (part_.confirm()) {
    status_ = QStringLiteral("Модель применена");
    error_.clear();
  } else {
    error_ = part_.error();
  }
  emit changed();
}

void AiController::clear_conversation() {
  if (running_) return;
  conversation_.clear();
  steps_.clear();
  emit changed();
}

void AiController::set_conversation(const QVariantList& conversation) {
  if (running_) return;
  conversation_ = conversation;
  emit changed();
}


void AiController::cancel() {
  if (previewing()) part_.cancel();
  if (running_) {
    ++generation_;
    running_ = false;
  }
  live_preview_ = false;
  stream_timer_.stop();
  pending_stream_.clear();
  streaming_text_.clear();
  status_ = QStringLiteral("Отменено");
  error_.clear();
  emit changed();
}
