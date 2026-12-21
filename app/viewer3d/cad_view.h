#pragma once

#include <QPointF>
#include <QString>
#include <QQuickFramebufferObject>
#include <QUrl>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <optional>
#include <vector>

#include "cad_colored_shape.h"
#include "sketchcad/extrusion.h"
#include "sketchcad/part_definition.h"

// World-space geometric reference reported by the assembly picker. `kind` is
// 0 (point), 1 (axis) or 2 (plane); `direction` is zero for a point.
struct CadReferencePick {
  int kind = 0;
  std::array<double, 3> point{0, 0, 0};
  std::array<double, 3> direction{0, 0, 0};
};

class CadRenderer;

// Camera snapshot of the OCCT view. Coordinates are the viewport's Z-up world;
// the house renderer converts them to its Y-up scene.
struct CadCameraState {
  bool valid = false;
  std::array<double, 3> eye{0, 0, 0};
  std::array<double, 3> center{0, 0, 0};
  std::array<double, 3> up{0, 0, 1};
  bool orthographic = true;
  double fov_y = 45.0;
  double ortho_height = 1000.0;
  double aspect = 1.0;
  double near_plane = 0.1;
  double far_plane = 100000.0;
  std::array<double, 3> background{0.875, 0.906, 0.933};
};

class CadView : public QQuickFramebufferObject {
  Q_OBJECT
  Q_PROPERTY(double heightMm READ height_mm NOTIFY changed)
  Q_PROPERTY(double volume READ volume NOTIFY changed)
  Q_PROPERTY(QString sourceTitle READ source_title NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(int renderedFrames READ rendered_frames NOTIFY frame_rendered)
  Q_PROPERTY(QString standardView READ standard_view NOTIFY changed)
  Q_PROPERTY(bool perspective READ perspective NOTIFY changed)
  Q_PROPERTY(QVariantMap cameraState READ camera_state_map NOTIFY changed)
  Q_PROPERTY(bool darkTheme READ dark_theme WRITE set_dark_theme NOTIFY changed)
  Q_PROPERTY(double gridStep READ grid_step WRITE set_grid_step NOTIFY changed)
 public:
  explicit CadView(QQuickItem* parent = nullptr);
  Renderer* createRenderer() const override;
  double height_mm() const { return part_.height(); }
  double volume() const { return part_.result() ? part_.result()->volume : 0; }
  QString source_title() const { return source_title_; }
  // Called on the GUI thread by the renderer after a frame.
  void report_camera_state(const CadCameraState& state);
  QString error() const { return error_.isEmpty() ? render_error_ : error_; }
  int rendered_frames() const { return rendered_frames_; }
  // Last standard camera requested via set_standard_view; empty when the
  // user has started a free orbit/since the last reset.
  QString standard_view() const { return standard_view_; }
  bool perspective() const { return perspective_; }
  CadCameraState camera_state() const { return camera_state_; }
  QVariantMap camera_state_map() const { return camera_state_map_; }
  bool dark_theme() const { return dark_; }
  void set_dark_theme(bool dark);
  double grid_step() const { return grid_step_; }
  void set_grid_step(double step);
  // Set by the renderer once the ground grid has been applied to the view.
  bool grid_drawn() const { return grid_drawn_; }
  Q_INVOKABLE bool extrude_height(double height);
  // Camera-only standard orientation: top/front/left/right/iso plus
  // backzup/bottom for Z-up models and Y-up inspection views
  // frontz/backz/back/lefty/righty/isoy. Returns false for unknown names;
  // never touches the document or the operation.
  Q_INVOKABLE bool set_standard_view(const QString& name);
  // Switches the render camera projection and refits. Only the lens changes;
  // the current orientation and target are kept.
  Q_INVOKABLE void set_perspective(bool enabled);
  Q_INVOKABLE bool load_sketch(const QUrl& url);
  Q_INVOKABLE void fit_all();
  Q_INVOKABLE void start_orbit(double x, double y);
  Q_INVOKABLE void orbit(double x, double y);
  Q_INVOKABLE void pan(double dx, double dy);
  Q_INVOKABLE void zoom(double factor);
  // Tap at a logical-pixel point; the render thread resolves the nearest
  // visible straight axis-aligned edge and reports it through edge_picked.
  Q_INVOKABLE bool pick_edge(double x, double y);
  // Tap at a logical-pixel point; resolves a planar face and reports its world
  // plane (origin, outward normal, x axis) through face_picked. The picked
  // face stays highlighted until confirm/cancel through clear_face_highlight.
  Q_INVOKABLE bool pick_face(double x, double y);
  Q_INVOKABLE void clear_face_highlight();
  // Assembly reference pick modes: 0 = vertex point, 1 = axis (cylindrical
  // face or straight edge), 2 = planar face, 3 = plane or vertex point.
  Q_INVOKABLE bool pick_assembly_reference(double x, double y, int mode);
  // Scripted harness: tap at the projected midpoint of a known edge. The
  // resulting point goes through the same pick path as a real tap.
  Q_INVOKABLE bool pick_edge_at_reference(const QVariantList& reference);
  void show_shape(const TopoDS_Shape& shape);
  void show_colored_shape(const TopoDS_Shape& shape,
                          std::vector<CadColoredShape> components);
  void set_selected_edges(const std::vector<sketchcad::EdgeReference>& edges);
  void report_edge_pick(bool detected,
                        std::optional<sketchcad::EdgeReference> reference);
  void report_face_pick(
      bool detected,
      const std::optional<std::array<double, 9>>& plane);
  void report_assembly_reference_pick(
      bool detected, std::optional<CadReferencePick> reference);
 signals:
  void changed();
  void frame_rendered();
  void edge_picked(QVariantList reference);
  void edge_pick_unsupported();
  void edge_pick_missed();
  void face_picked(QVariantList plane);
  void face_pick_unsupported();
  void face_pick_missed();
  void assembly_reference_picked(QVariantList reference);
  void assembly_reference_pick_unsupported();
  void assembly_reference_pick_missed();
 private:
  friend class CadRenderer;
  enum class CommandKind { kFit, kStartOrbit, kOrbit, kPan, kZoom,
                           kViewTop, kViewFront, kViewLeft, kViewRight, kViewIso,
                           kViewIsoLeft,
                           kViewFrontZ, kViewBackZ, kViewBackY,
                           kViewLeftYUp, kViewRightYUp, kViewIsoYUp,
                           kPick, kPickReference, kPickFace, kClearFaceHighlight,
                           kPickAssemblyReference, kPerspective, kViewBackZUp,
                           kViewBottom };
  struct Command {
    CommandKind kind;
    double x = 0;
    double y = 0;
    sketchcad::EdgeReference reference{};
    int reference_mode = 0;
    bool perspective = false;
  };
  void command(CommandKind kind, double x = 0, double y = 0);
  void report_render(const QString& error);
  sketchcad::ExtrudedPart part_;
  std::vector<Command> commands_;
  QString source_title_;
  QString error_;
  QString render_error_;
  int revision_ = 0;
  int rendered_frames_ = 0;
  QString standard_view_;
  bool perspective_ = false;
  CadCameraState camera_state_;
  QVariantMap camera_state_map_;
  bool dark_ = true;
  bool background_dirty_ = true;
  double grid_step_ = 2;
  bool grid_dirty_ = true;
  bool grid_drawn_ = false;
  std::optional<TopoDS_Shape> external_shape_;
  std::vector<CadColoredShape> external_components_;
  std::vector<sketchcad::EdgeReference> selected_edges_;
  int selection_revision_ = 0;
};
