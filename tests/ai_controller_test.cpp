#include "ai_controller.h"
#include "part_controller.h"
#include "sketch_controller.h"

#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

#include "ai_settings.h"
#include "keychain_secret_store.h"
#include "stream_text.h"
#include "sketchcad/model_builder.h"

namespace {

sketchcad::ModelSession plate() {
  sketchcad::ModelSession session;
  session.apply(sketchcad::CreateSketchTool{
      "S1", sketchcad::SketchSupportRef::plane(sketchcad::SketchPlane::kXy)});
  session.apply(sketchcad::AddRectangleTool{"S1", 0, 0, 60, 40});
  session.apply(sketchcad::ExtrudeTool{"S1", "B1", 16});
  session.apply(sketchcad::CreateSketchTool{
      "S2", sketchcad::SketchSupportRef::body_face("B1",
                                                   sketchcad::BodyFace::kTop)});
  session.apply(sketchcad::AddCircleTool{"S2", 0, 0, 6});
  session.apply(sketchcad::CutThroughTool{"S2", "C1"});
  return session;
}

}  // namespace

class AiControllerTest : public QObject {
  Q_OBJECT
 private slots:
  void streaming_delta_keeps_reasoning() {
    QString text;
    append_ai_stream_delta(&text, QStringLiteral("answer"),
                           QStringLiteral("thinking"));
    QCOMPARE(text, QStringLiteral("[reasoning]\nthinkinganswer"));
    QString plain;
    append_ai_stream_delta(&plain, QStringLiteral("content"), QString());
    QCOMPARE(plain, QStringLiteral("content"));
  }

  void ai_preview_applies_one_undo_and_cancels() {
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    const auto definition = plate().definition();
    QCOMPARE(definition.features.size(), 4u);
    QVERIFY(!ai.running());
    QVERIFY(!ai.previewing());
    QVERIFY(part.begin_ai_preview(definition));
    QCOMPARE(part.preview_kind(), QStringLiteral("ai"));
    QVERIFY(part.previewing());
    QVERIFY(part.volume() > 30000);
    QVERIFY(!sketch.document().part_definition());
    QVERIFY(ai.previewing());
    part.cancel();
    QVERIFY(!part.previewing());
    QVERIFY(!sketch.document().part_definition());

    QVERIFY(part.begin_ai_preview(definition));
    QVERIFY(part.can_confirm());
    QVERIFY(part.confirm());
    QVERIFY(sketch.document().part_definition());
    QVERIFY(!part.previewing());
    QVERIFY(sketch.undo());
    QVERIFY(!sketch.document().part_definition());
    QVERIFY(sketch.redo());
    QVERIFY(sketch.document().part_definition());
  }

  void repeated_ai_preview_updates_without_commit() {
    SketchController sketch;
    PartController part(sketch);
    auto definition = plate().definition();
    QVERIFY(part.begin_ai_preview(definition));
    const double first = part.volume();
    QVERIFY(first > 30000);
    for (auto& feature : definition.features) {
      if (auto* extrusion =
              std::get_if<sketchcad::PartExtrusion>(&feature.operation))
        extrusion->height = 24;
    }
    const auto revision = sketch.document().revision();
    QVERIFY(part.begin_ai_preview(definition));
    QVERIFY(part.volume() > first);
    QCOMPARE(sketch.document().revision(), revision);
    QVERIFY(!sketch.document().part_definition());
    QVERIFY(part.previewing());
    QCOMPARE(part.preview_kind(), QStringLiteral("ai"));
  }

  void invalid_image_fails_before_network() {
    qputenv("AI_API_KEY", "dummy");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ai.run(QStringLiteral("Build a plate"), QStringLiteral("/missing/image.png"));
    QTRY_VERIFY(!ai.running());
    QVERIFY(ai.error().contains(QStringLiteral("image"), Qt::CaseInsensitive));
    QVERIFY(!part.previewing());
    qunsetenv("AI_API_KEY");
  }

  void saved_connection_settings_are_used_for_the_request() {
    QTcpServer server;
    QVERIFY(server.listen(QHostAddress::LocalHost));
    QByteArray request;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
      auto* socket = server.nextPendingConnection();
      QObject::connect(socket, &QTcpSocket::readyRead, &server, [&, socket] {
        request += socket->readAll();
        const int header_end = request.indexOf("\r\n\r\n");
        if (header_end < 0) return;
        int content_length = 0;
        const int length_at =
            request.indexOf("Content-Length:");
        if (length_at >= 0) {
          const int line_end = request.indexOf("\r\n", length_at);
          content_length = request.mid(length_at + 15,
                                       line_end - length_at - 15)
                               .trimmed()
                               .toInt();
        }
        if (request.size() < header_end + 4 + content_length) return;
        const QByteArray body =
            R"({"choices":[{"message":{"content":"done"},"finish_reason":"stop"}]})";
        socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\n"
                      "Content-Length: " +
                      QByteArray::number(body.size()) +
                      "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
      });
    });
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto secrets = make_memory_secret_store();
    AiSettings settings(secrets, dir.filePath("ai-settings.ini"));
    QVERIFY(settings.save(
        QStringLiteral("http://127.0.0.1:%1").arg(server.serverPort()),
        QStringLiteral("stored-model"), QStringLiteral("stored-key")));
    QVERIFY(settings.has_key());
    qputenv("AI_API_KEY", "wrong-fallback-key");
    qputenv("AI_STREAM", "0");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part, &settings);
    ai.run(QStringLiteral("Build a plate"));
    QTRY_VERIFY_WITH_TIMEOUT(!ai.running(), 15000);
    QVERIFY2(request.contains("Bearer stored-key"), request.constData());
    QVERIFY2(!request.contains("wrong-fallback-key"), request.constData());
    QVERIFY2(request.contains("\"model\":\"stored-model\""),
             request.constData());
    qunsetenv("AI_API_KEY");
    qunsetenv("AI_STREAM");
  }

  void set_conversation_replaces_history() {
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    QVariantList history;
    history.append(QVariantMap{
        {QStringLiteral("role"), QStringLiteral("user")},
        {QStringLiteral("text"), QStringLiteral("Build a plate")}});
    history.append(QVariantMap{
        {QStringLiteral("role"), QStringLiteral("assistant")},
        {QStringLiteral("text"), QStringLiteral("Готово")}});
    ai.set_conversation(history);
    QCOMPARE(ai.conversation().size(), 2);
    QCOMPARE(ai.conversation().at(0).toMap().value(QStringLiteral("text")).toString(),
             QStringLiteral("Build a plate"));
  }

  void empty_ai_run_is_a_noop() {
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ai.run(QString{});
    QVERIFY(!ai.running());
    QVERIFY(ai.error().isEmpty());
    ai.cancel();
    QVERIFY(!ai.running());
  }
};

QTEST_GUILESS_MAIN(AiControllerTest)
#include "ai_controller_test.moc"
