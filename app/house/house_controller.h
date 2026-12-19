#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

#include <memory>

#include "sketchcad/facade_layout.h"

// House-design plugin controller. Owns the facade parameters, validates them
// against the Yafasad instruction rules, builds the OCCT compound shown by the
// normal 3D viewport and renders a flat elevation PNG without OpenGL.
class HouseController : public QObject {
  Q_OBJECT
  Q_PROPERTY(QVariantMap parameters READ parameters NOTIFY changed)
  Q_PROPERTY(QVariantList openings READ openings NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(bool valid READ valid NOTIFY changed)
  Q_PROPERTY(bool geometry_ready READ geometry_ready NOTIFY changed)
  Q_PROPERTY(int batten_count READ batten_count NOTIFY changed)
  Q_PROPERTY(int framing_count READ framing_count NOTIFY changed)
  Q_PROPERTY(int panel_count READ panel_count NOTIFY changed)
  Q_PROPERTY(int row_count READ row_count NOTIFY changed)
  Q_PROPERTY(double step READ step NOTIFY changed)
  Q_PROPERTY(int component_count READ component_count NOTIFY changed)
  Q_PROPERTY(QString summary READ summary NOTIFY changed)
 public:
  explicit HouseController(QObject* parent = nullptr);
  ~HouseController() override;

  QVariantMap parameters() const;
  QVariantList openings() const;
  QString error() const { return error_; }
  bool valid() const { return error_.isEmpty(); }
  bool geometry_ready() const;
  int batten_count() const { return layout_.batten_count; }
  int framing_count() const { return layout_.framing_count; }
  int panel_count() const { return layout_.panel_count; }
  int row_count() const { return layout_.row_count; }
  double step() const { return layout_.step; }
  int component_count() const;
  QString summary() const;

  // Applies all values atomically: on a rule violation the error key is shown
  // and the last valid parameters, layout and geometry stay untouched.
  Q_INVOKABLE bool set_parameters(const QVariantMap& values);
  Q_INVOKABLE bool set_parameter(const QString& name, double value);
  Q_INVOKABLE bool add_opening(double x, double y, double width, double height);
  Q_INVOKABLE bool remove_opening(int index);
  Q_INVOKABLE void clear_openings();
  Q_INVOKABLE void attach_view(QObject* view);
  Q_INVOKABLE bool render_elevation(const QString& path) const;

  // Deterministic front elevation without OpenGL (used by the PNG render and
  // by tests). Returns a null image when no valid layout exists.
  QImage render_elevation_image() const;

 signals:
  void changed();

 private:
  bool apply(const sketchcad::FacadeParams& next);
  void rebuild_geometry();
  void publish();

  sketchcad::FacadeParams params_;
  sketchcad::FacadeLayout layout_;
  QString error_;
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
