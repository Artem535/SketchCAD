#include "cad_view.h"

#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>

#include "sketchcad/project_io.h"

class Viewer3dTest : public QObject {
  Q_OBJECT
 private slots:
  void failed_height_retains_model() {
    CadView view;
    QVERIFY(view.volume() > 0);
    const double volume = view.volume();
    QVERIFY(!view.extrude_height(-1));
    QCOMPARE(view.height_mm(), 10.);
    QCOMPARE(view.volume(), volume);
    QVERIFY(!view.error().isEmpty());
    QVERIFY(view.extrude_height(20));
    QCOMPARE(view.height_mm(), 20.);
    QVERIFY(std::abs(view.volume() - 2 * volume) < 1e-4);
    QVERIFY(view.error().isEmpty());
  }

  void file_failure_preserves_source_and_success_loads_profile() {
    CadView view;
    const auto original = view.source_title();
    const auto volume = view.volume();
    QVERIFY(!view.load_sketch(QUrl("https://example.invalid/model.sketchcad")));
    QCOMPARE(view.source_title(), original);
    QCOMPARE(view.volume(), volume);
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath("plate.sketchcad");
    sketchcad::ProjectData data;
    QVERIFY(data.sketch.create_rectangle({0, 0}, 50, 20));
    const auto encoded = sketchcad::encode_project(data);
    QVERIFY(encoded);
    QFile file(path);
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(encoded->data(), encoded->size()), qint64(encoded->size()));
    file.close();
    QVERIFY(view.load_sketch(QUrl::fromLocalFile(path)));
    QCOMPARE(view.source_title(), QString("plate.sketchcad"));
    QVERIFY(std::abs(view.volume() - 10000) < 1e-4);
    QVERIFY(!view.load_sketch(QUrl::fromLocalFile(dir.filePath("missing"))));
    QCOMPARE(view.source_title(), QString("plate.sketchcad"));
    QVERIFY(std::abs(view.volume() - 10000) < 1e-4);
  }

  void face_pick_validates_points() {
    CadView view;
    QVERIFY(view.pick_face(10, 10));
    QVERIFY(!view.pick_face(std::nan(""), 0));
  }

  void z_up_back_and_bottom_views() {
    CadView view;
    QVERIFY(view.set_standard_view(QStringLiteral("iso_left")));
    QCOMPARE(view.standard_view(), QStringLiteral("iso_left"));
    QVERIFY(view.set_standard_view(QStringLiteral("backzup")));
    QVERIFY(view.set_standard_view(QStringLiteral("bottom")));
  }

  void camera_state_is_reported() {
    CadView view;
    CadCameraState state;
    state.valid = true;
    state.eye = {100, 200, 300};
    state.center = {0, 0, 0};
    state.up = {0, 0, 1};
    state.orthographic = true;
    state.fov_y = 45;
    state.ortho_height = 3000;
    state.near_plane = 1;
    state.far_plane = 50000;
    state.background = {0.1, 0.2, 0.3};
    view.report_camera_state(state);
    QCOMPARE(view.camera_state().valid, true);
    QCOMPARE(view.camera_state().ortho_height, 3000.0);
    const QVariantMap map = view.property("cameraState").toMap();
    QCOMPARE(map.value(QStringLiteral("orthographic")).toBool(), true);
    QCOMPARE(map.value(QStringLiteral("eye")).toList().size(), 3);
  }

  void perspective_is_reported() {
    CadView view;
    QVERIFY(!view.perspective());
    view.set_perspective(true);
    QVERIFY(view.perspective());
    view.set_perspective(false);
    QVERIFY(!view.perspective());
  }

  void standard_view_reports_and_resets() {
    CadView view;
    QVERIFY(view.set_standard_view("isoy"));
    QCOMPARE(view.standard_view(), QStringLiteral("isoy"));
    QVERIFY(view.set_standard_view("frontz"));
    QCOMPARE(view.standard_view(), QStringLiteral("frontz"));
    QVERIFY(!view.set_standard_view("sideways"));
    QCOMPARE(view.standard_view(), QStringLiteral("frontz"));
    view.start_orbit(10, 10);
    QVERIFY(view.standard_view().isEmpty());
  }

  void assembly_reference_pick_validates_input() {
    CadView view;
    QVERIFY(view.set_standard_view("left"));
    QVERIFY(view.set_standard_view("frontz"));
    QVERIFY(view.set_standard_view("lefty"));
    QVERIFY(view.set_standard_view("righty"));
    QVERIFY(view.set_standard_view("isoy"));
    QVERIFY(view.pick_assembly_reference(10, 10, 3));
    QVERIFY(!view.pick_assembly_reference(std::nan(""), 0, 3));
    QVERIFY(!view.pick_assembly_reference(10, 10, -1));
  }
};

QTEST_MAIN(Viewer3dTest)
#include "viewer3d_test.moc"
