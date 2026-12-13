#include "qt_http_transport.h"

#include <QEventLoop>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QUrl>

#include <utility>

QtHttpTransport::QtHttpTransport(int timeout_ms) : timeout_ms_(timeout_ms) {}

sketchcad::HttpResponse QtHttpTransport::post(
    const std::string& url,
    const std::map<std::string, std::string>& headers,
    const std::string& body) {
  return post_with_stream(url, headers, body, {});
}

sketchcad::HttpResponse QtHttpTransport::post_with_stream(
    const std::string& url,
    const std::map<std::string, std::string>& headers,
    const std::string& body,
    const std::function<void(const std::string&)>& on_data) {
  QNetworkRequest request(QUrl(QString::fromStdString(url)));
  for (const auto& [name, value] : headers)
    request.setRawHeader(QByteArray::fromStdString(name),
                         QByteArray::fromStdString(value));

  auto* reply = manager_.post(request, QByteArray::fromStdString(body));
  QEventLoop loop;
  QTimer timer;
  timer.setSingleShot(true);
  QByteArray collected;
  const auto consume = [&] {
    const QByteArray chunk = reply->readAll();
    if (chunk.isEmpty()) return;
    collected += chunk;
    if (on_data)
      on_data(std::string(chunk.constData(), static_cast<std::size_t>(chunk.size())));
  };
  QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
  QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
  // Streaming keeps the connection alive; any chunk restarts the idle timer.
  QObject::connect(reply, &QNetworkReply::readyRead, &timer, [&] {
    timer.start(timeout_ms_);
    consume();
  });
  timer.start(timeout_ms_);
  loop.exec();
  consume();

  sketchcad::HttpResponse response;
  if (!reply->isFinished()) {
    reply->abort();
    response.error = "AI provider request timed out";
  }
  response.status =
      reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
  response.body = collected.toStdString();
  if (reply->error() != QNetworkReply::NoError && response.status == 0 &&
      response.error.empty())
    response.error = reply->errorString().toStdString();
  reply->deleteLater();
  return response;
}
