#include <QGuiApplication>
#include <QObject>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickItem>
#include <QQuickWindow>
#include <QTemporaryDir>
#include <QtTest>

#include <functional>
#include <memory>

#include "ai_controller.h"
#include "cad_view.h"
#include "part_controller.h"
#include "plugins/plugin_registry.h"
#include "project_session.h"
#include "recovery_coordinator.h"
#include "sketch_controller.h"

class FakeCoordinator : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool running READ running NOTIFY changed)
  Q_PROPERTY(QString status READ status NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString text READ text NOTIFY changed)
  Q_PROPERTY(bool previewing READ previewing NOTIFY changed)
  Q_PROPERTY(bool can_apply READ can_apply NOTIFY changed)
  Q_PROPERTY(QString photo_url READ photo_url NOTIFY changed)
  Q_PROPERTY(QString streaming_text READ streaming_text NOTIFY changed)

 public:
  bool running() const { return running_; }
  QString status() const { return status_; }
  QString error() const { return error_; }
  QString text() const { return text_; }
  bool previewing() const { return previewing_; }
  bool can_apply() const { return can_apply_; }
  QString photo_url() const { return photo_url_; }
  QString streaming_text() const { return streaming_text_; }
  bool run_called = false;
  bool apply_called = false;
  QString last_goal;
  QString last_image;
  QString workspace;
  QVariantList conversation;

 public slots:
  void run(const QString& goal, const QString& image) {
    run_called = true;
    last_goal = goal;
    last_image = image;
    running_ = true;
    status_ = QStringLiteral("Координатор работает");
    emit changed();
  }
  void cancel() {
    running_ = false;
    status_ = QStringLiteral("Отменено");
    emit changed();
  }
  void apply_part() {
    apply_called = true;
    status_ = QStringLiteral("Деталь применена");
    emit changed();
  }
  void set_workspace(const QString& value) { workspace = value; }
  void set_conversation(const QVariantList& value) { conversation = value; }
  void clear() {
    status_.clear();
    error_.clear();
    text_.clear();
    emit changed();
  }
  void finish(const QString& value) {
    running_ = false;
    streaming_text_.clear();
    text_ = value;
    status_ = QStringLiteral("Готово");
    emit changed();
    emit finished(1, true, QString(), value);
  }
  void setPreviewing(bool previewing, bool can_apply) {
    previewing_ = previewing;
    can_apply_ = can_apply;
    emit changed();
  }
  void setStreaming(const QString& text) {
    streaming_text_ = text;
    emit changed();
  }
  void setPhoto(const QString& url) {
    photo_url_ = url;
    emit changed();
  }
  void requestWorkspace(const QString& value) {
    workspace = value;
    emit workspaceRequested(value);
  }

 signals:
  void changed();
  void finished(quint64 generation, bool ok, const QString& error,
                const QString& text);
  void workspaceRequested(const QString& workspace);

 private:
  bool running_ = false;
  bool previewing_ = false;
  bool can_apply_ = false;
  QString status_;
  QString error_;
  QString text_;
  QString photo_url_;
  QString streaming_text_;
};

class CoordinatorQmlTest : public QObject {
  Q_OBJECT
 private slots:
  void common_panel_uses_coordinator() {
    qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
    SketchController sketch;
    PartController part(sketch);
    AiController ai(part);
    ProjectSession project(sketch);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    auto store = std::make_unique<recovery::Store>(dir.path());
    QVERIFY(store->start());
    RecoveryCoordinator recovery(sketch, project, std::move(store));
    project.set_recovery(&recovery);

    FakeCoordinator coordinator;
    QQmlApplicationEngine engine;
    engine.rootContext()->setContextProperty("sketch", &sketch);
    engine.rootContext()->setContextProperty("project", &project);
    engine.rootContext()->setContextProperty("recovery", &recovery);
    engine.rootContext()->setContextProperty("part", &part);
    engine.rootContext()->setContextProperty("ai", &ai);
    engine.rootContext()->setContextProperty("coordinator", &coordinator);
    engine.load(QUrl("qrc:/Main.qml"));
    QVERIFY(!engine.rootObjects().isEmpty());
    auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
    QVERIFY(window);
    window->resize(1280, 800);
    QTest::qWait(100);

    std::function<QQuickItem*(QQuickItem*, const char*)> find =
        [&](QQuickItem* parent, const char* name) -> QQuickItem* {
      if (parent->objectName() == name) return parent;
      for (auto* child : parent->childItems())
        if (auto* found = find(child, name)) return found;
      return nullptr;
    };
    auto item = [&](const char* name) -> QQuickItem* {
      if (auto* found = window->findChild<QQuickItem*>(name)) return found;
      return find(window->contentItem(), name);
    };
    auto click = [&](const char* name) {
      auto* target = item(name);
      QVERIFY2(target, name);
      QTest::mouseClick(window, Qt::LeftButton, Qt::NoModifier,
                        target->mapToScene(QPointF(target->width() / 2,
                                                  target->height() / 2))
                            .toPoint());
      QTest::qWait(80);
    };

    QVERIFY(item("openAi"));
    click("openAi");
    QTRY_VERIFY(item("aiPanel") && item("aiPanel")->isVisible());
    QVERIFY(item("aiContext"));
    QVERIFY(item("aiContext")->property("text").toString().contains(
        QStringLiteral("Агент")));
    QVERIFY(!item("coordinatorPhotoBackend"));

    PluginRegistry::instance()->setProperty("active_workspace",
                                            QStringLiteral("part"));
    auto* goal = item("aiGoal");
    QVERIFY(goal);
    goal->setProperty("text", QStringLiteral("построй дом"));
    click("aiRun");
    QTRY_VERIFY(coordinator.run_called);
    QCOMPARE(coordinator.last_goal, QStringLiteral("построй дом"));
    QCOMPARE(coordinator.workspace, QStringLiteral("part"));
    QTRY_VERIFY(item("aiRun") && !item("aiRun")->isEnabled());

    coordinator.requestWorkspace(QStringLiteral("sketch"));
    QTRY_COMPARE(PluginRegistry::instance()->property("active_workspace").toString(),
                 QStringLiteral("sketch"));

    coordinator.setStreaming(QStringLiteral("строю дом"));
    QTRY_VERIFY(item("aiStreaming") && item("aiStreaming")->isVisible());
    coordinator.finish(QStringLiteral("Дом готов"));
    QTRY_VERIFY(item("aiConversation") &&
                item("aiConversation")->property("count").toInt() >= 2);

    coordinator.setPreviewing(true, true);
    QTRY_VERIFY(item("aiApply") && item("aiApply")->isVisible());
    click("aiApply");
    QTRY_VERIFY(coordinator.apply_called);

    coordinator.setPhoto(QStringLiteral("data:image/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAIAAACQd1PeAAAADElEQVR4nGP4z8AAAAMBAQDJ/pLvAAAAAElFTkSuQmCC"));
    QTRY_VERIFY(item("coordinatorPhoto") &&
                item("coordinatorPhoto")->isVisible());
    coordinator.setPreviewing(false, false);
    goal->setProperty("text", QStringLiteral("измени крышу"));
    click("aiRun");
    QTRY_VERIFY(coordinator.run_called);
    QTRY_COMPARE(coordinator.conversation.size(), 2);
  }
};

QTEST_MAIN(CoordinatorQmlTest)
#include "coordinator_qml_test.moc"
