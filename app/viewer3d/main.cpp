#include <QGuiApplication>
#include <QImage>
#include <QQmlApplicationEngine>
#include <QQuickStyle>
#include <QQuickWindow>
#include <QSurfaceFormat>
#include <QTimer>

#include "cad_view.h"

namespace {
bool has_shaded_surface(const QImage& image) {
  int sampled = 0, filled = 0;
  for (int y = 0; y < image.height(); y += 4)
    for (int x = 0; x < image.width(); x += 4) {
      const auto color = image.pixelColor(x, y);
      ++sampled;
      if (color.blue() > color.red() + 35 && color.green() > color.red() + 15)
        ++filled;
    }
  return sampled > 0 && filled > sampled / 100;
}
}  // namespace

int main(int argc, char** argv) {
  // This GLX-only spike is deliberately separate from the normal 2D executable.
  if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM")) qputenv("QT_QPA_PLATFORM", "xcb");
  QSurfaceFormat format;
  format.setVersion(3, 3);
  format.setProfile(QSurfaceFormat::CoreProfile);
  format.setDepthBufferSize(24);
  format.setStencilBufferSize(8);
  QSurfaceFormat::setDefaultFormat(format);
  QQuickWindow::setGraphicsApi(QSGRendererInterface::OpenGL);
  QGuiApplication app(argc, argv);
  app.setApplicationName("SketchCAD-3D-Spike");
  QQuickStyle::setStyle("Material");
  qmlRegisterType<CadView>("SketchCAD.Spike", 1, 0, "CadView");
  QQmlApplicationEngine engine(QUrl("qrc:/viewer3d/Viewer.qml"));
  if (engine.rootObjects().isEmpty()) return 1;
  auto* window = qobject_cast<QQuickWindow*>(engine.rootObjects().front());
  auto* view = window ? window->findChild<CadView*>("cadView") : nullptr;
  if (!view) return 2;
  QObject::connect(&app, &QCoreApplication::aboutToQuit, window, [window] {
    // Destroy the OCCT renderer while the native drawable still exists.
    window->setPersistentSceneGraph(false);
    window->setPersistentGraphics(false);
    window->hide();
    window->releaseResources();
  });
  const auto args = app.arguments();
  QTimer::singleShot(500, view, &CadView::fit_all);
  const int source = args.indexOf("--project");
  if (source >= 0 && source + 1 < args.size()) {
    if (!view->load_sketch(QUrl::fromLocalFile(args[source + 1]))) return 3;
  }
  const int screenshot = args.indexOf("--screenshot");
  if (screenshot >= 0 && screenshot + 1 < args.size()) {
    QTimer::singleShot(1800, &app, [&] {
      const auto rendered = window->grabWindow();
      if (!view->error().isEmpty() || view->rendered_frames() < 1 ||
          (args.contains("--smoke") && !has_shaded_surface(rendered)) ||
          !rendered.save(args[screenshot + 1])) {
        qWarning().noquote() << "3D frame validation failed:" << view->error()
                             << "shaded surface:" << has_shaded_surface(rendered);
        app.exit(4);
      } else if (args.contains("--smoke")) {
        const auto before_camera = window->grabWindow();
        view->start_orbit(500, 350);
        view->orbit(570, 390);
        view->pan(20, 10);
        view->zoom(1.2);
        QTimer::singleShot(600, &app, [&, before_camera] {
          const bool camera_changed = window->grabWindow() != before_camera;
          const auto volume = view->volume();
          const bool rejected = !view->extrude_height(-1) && view->volume() == volume;
          const bool rebuilt = view->extrude_height(20) && view->volume() > volume;
          window->resize(980, 680);
          view->fit_all();
          QTimer::singleShot(600, &app, [&, camera_changed, rejected, rebuilt] {
            const bool ok = camera_changed && rejected && rebuilt &&
                            view->rendered_frames() >= 3 && view->error().isEmpty() &&
                            window->grabWindow().save(args[screenshot + 1] + ".updated.png");
            qInfo() << "3D smoke: camera" << camera_changed << "rollback" << rejected
                    << "rebuild" << rebuilt << "frames" << view->rendered_frames()
                    << "error" << view->error();
            app.exit(ok ? 0 : 5);
          });
        });
      }
    });
  }
  return app.exec();
}
