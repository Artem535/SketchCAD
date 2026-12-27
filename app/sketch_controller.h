#pragma once
#include <QObject>

#include <limits>
#include <vector>
#include <QPointF>
#include <QRectF>
#include <QString>
#include <QStringList>
#include <QVariantList>

#include "sketchcad/diagnostics.h"
#include "sketchcad/document.h"
#include "sketchcad/sketch_profile.h"
#include "sketchcad/sketch_tool.h"
#include "sketchcad/sketch_view.h"
#include "sketchcad/solver.h"

// Bridges the Qt-free document, tool session and view transform to QML.
// Geometry is published as SVG path strings in viewport pixels, one per
// rendering layer (ADR-0002).
class SketchController : public QObject {
  friend class PartController;
  Q_OBJECT
  Q_PROPERTY(QString tool READ tool WRITE set_tool NOTIFY changed)
  Q_PROPERTY(QString geometry_path READ geometry_path NOTIFY changed)
  Q_PROPERTY(QString selected_path READ selected_path NOTIFY changed)
  Q_PROPERTY(QString preview_path READ preview_path NOTIFY changed)
  // Construction curves (U04), drawn dashed.
  Q_PROPERTY(QString construction_path READ construction_path NOTIFY changed)
  // Trim/extend hover preview (U04 part 2).
  Q_PROPERTY(QString edit_preview_path READ edit_preview_path NOTIFY changed)
  Q_PROPERTY(QString points_path READ points_path NOTIFY changed)
  Q_PROPERTY(QString grid_minor_path READ grid_minor_path NOTIFY changed)
  Q_PROPERTY(QString grid_major_path READ grid_major_path NOTIFY changed)
  Q_PROPERTY(QString axes_path READ axes_path NOTIFY changed)
  Q_PROPERTY(bool snap_visible READ snap_visible NOTIFY changed)
  Q_PROPERTY(double snap_x READ snap_x NOTIFY changed)
  Q_PROPERTY(double snap_y READ snap_y NOTIFY changed)
  Q_PROPERTY(QString snap_kind READ snap_kind NOTIFY changed)
  Q_PROPERTY(bool snap_enabled READ snap_enabled WRITE set_snap_enabled NOTIFY
                 changed)
  Q_PROPERTY(bool finger_draws READ finger_draws WRITE set_finger_draws NOTIFY
                 changed)
  // U04: curve snaps land on grid crossings.
  Q_PROPERTY(bool grid_on_curves READ grid_on_curves WRITE set_grid_on_curves
                 NOTIFY changed)
  Q_PROPERTY(bool can_undo READ can_undo NOTIFY changed)
  Q_PROPERTY(bool can_redo READ can_redo NOTIFY changed)
  Q_PROPERTY(int entity_count READ entity_count NOTIFY changed)
  Q_PROPERTY(bool has_selection READ has_selection NOTIFY changed)
  Q_PROPERTY(bool spline_selected READ spline_selected NOTIFY changed)
  Q_PROPERTY(bool inserting_spline_point READ inserting_spline_point NOTIFY
                 changed)
  Q_PROPERTY(bool in_progress READ in_progress NOTIFY changed)
  Q_PROPERTY(bool can_finish READ can_finish NOTIFY changed)
  Q_PROPERTY(QString chamfer_step READ chamfer_step NOTIFY changed)
  Q_PROPERTY(QString fillet_step READ fillet_step NOTIFY changed)
  Q_PROPERTY(QVariantMap chamfer_handle READ chamfer_handle NOTIFY changed)
  Q_PROPERTY(QString message READ message NOTIFY changed)
  // True in part mode, where sketch dimensions may reference part parameters.
  Q_PROPERTY(bool formula_available READ formula_available NOTIFY changed)
  Q_PROPERTY(double scale READ scale NOTIFY changed)
  // Reference image underlay (tracing aid, not part of the document).
  Q_PROPERTY(QString reference_image READ reference_image NOTIFY
                 reference_image_changed)
  Q_PROPERTY(bool has_reference READ has_reference NOTIFY
                 reference_image_changed)
  Q_PROPERTY(double reference_opacity READ reference_opacity WRITE
                 set_reference_opacity NOTIFY reference_changed)
  Q_PROPERTY(double reference_width READ reference_width WRITE
                 set_reference_width NOTIFY reference_changed)
  Q_PROPERTY(QPointF reference_center READ reference_center WRITE
                 set_reference_center NOTIFY reference_changed)
  Q_PROPERTY(QRectF reference_rect READ reference_rect NOTIFY changed)
  // Screen-only outline of the selected body face / fixed plane in sketch mm.
  Q_PROPERTY(bool has_support_reference READ has_support_reference NOTIFY
                 changed)
  Q_PROPERTY(QString support_reference_path READ support_reference_path NOTIFY
                 changed)
  Q_PROPERTY(QString support_reference_label READ support_reference_label
                 NOTIFY changed)
  // Current snap grid step in mm (depends on zoom).
  Q_PROPERTY(double grid_step READ grid_step NOTIFY changed)
  // {id, kind, value}; lengths in mm, angles in degrees.
  Q_PROPERTY(QVariantList dimensions READ dimensions NOTIFY changed)
  // Constraint and dimension keys valid for the current selection.
  Q_PROPERTY(QStringList applicable READ applicable NOTIFY changed)
  // {id, kind, value, entities, dependent, violated}.
  Q_PROPERTY(QVariantList constraints READ constraints NOTIFY changed)
  Q_PROPERTY(qulonglong selected_constraint READ selected_constraint WRITE
                 set_selected_constraint NOTIFY changed)
  Q_PROPERTY(QString constraint_path READ constraint_path NOTIFY changed)
  Q_PROPERTY(QString conflict_path READ conflict_path NOTIFY changed)
  // consistent, redundant, conflicting or unknown.
  Q_PROPERTY(QString diagnosis READ diagnosis NOTIFY changed)
  Q_PROPERTY(int dof READ dof NOTIFY changed)  // -1 when unknown.
  Q_PROPERTY(QString diagnosis_reason READ diagnosis_reason NOTIFY changed)
  // {id, x, y, text} in viewport pixels.
  Q_PROPERTY(QVariantList dimension_labels READ dimension_labels NOTIFY changed)
  // U14: geometric constraint badges and their visibility.
  Q_PROPERTY(QVariantList constraint_glyphs READ constraint_glyphs NOTIFY
                 changed)
  Q_PROPERTY(bool constraint_glyphs_enabled READ constraint_glyphs_enabled
                 WRITE set_constraint_glyphs_enabled NOTIFY changed)
  // ESKD dimension graphics (dimension-style.adoc): lines/arcs and arrows.
  Q_PROPERTY(QString dimension_path READ dimension_path NOTIFY changed)
  Q_PROPERTY(QString dimension_arrows_path READ dimension_arrows_path
                 NOTIFY changed)
  // U05 inspector: {label, value, unit} rows and title for the selection.
  Q_PROPERTY(QVariantList selection_properties READ selection_properties
                 NOTIFY changed)
  Q_PROPERTY(QString selection_title READ selection_title NOTIFY changed)
  // U08: automatic dimensions, dynamic input and live preview dimensions.
  Q_PROPERTY(bool auto_dimensions READ auto_dimensions WRITE
                 set_auto_dimensions NOTIFY changed)
  // U15: horizontal/vertical inference while drawing lines/polylines.
  Q_PROPERTY(bool auto_constraints READ auto_constraints WRITE
                 set_auto_constraints NOTIFY changed)
  Q_PROPERTY(QString input_field READ input_field NOTIFY changed)
  Q_PROPERTY(double input_value READ input_value NOTIFY changed)
  Q_PROPERTY(QString preview_dimension_path READ preview_dimension_path
                 NOTIFY changed)
  Q_PROPERTY(QString preview_dimension_arrows_path READ
                 preview_dimension_arrows_path NOTIFY changed)
  Q_PROPERTY(QVariantList preview_dimension_labels READ
                 preview_dimension_labels NOTIFY changed)
  // Points with a fix constraint, drawn as filled handles.
  Q_PROPERTY(QString fixed_path READ fixed_path NOTIFY changed)
  // U13: closed profile fill, open-gap/crossing rings, and vertex merging.
  Q_PROPERTY(QString profile_fill_path READ profile_fill_path NOTIFY changed)
  Q_PROPERTY(
      QString open_endpoints_path READ open_endpoints_path NOTIFY changed)
  Q_PROPERTY(int profile_count READ profile_count NOTIFY changed)
  Q_PROPERTY(int hole_count READ hole_count NOTIFY changed)
  Q_PROPERTY(int open_endpoint_count READ open_endpoint_count NOTIFY changed)
  Q_PROPERTY(int invalid_intersection_count READ invalid_intersection_count
                 NOTIFY changed)
  Q_PROPERTY(bool profile_ready READ profile_ready NOTIFY changed)
  Q_PROPERTY(double merge_tolerance READ merge_tolerance NOTIFY changed)

 public:
  explicit SketchController(QObject* parent = nullptr);

  const sketchcad::Document& document() const { return document_; }
  sketchcad::Document& document() { return document_; }
  const sketchcad::ProfileAnalysis& profile_analysis() const {
    return profile_analysis_;
  }

  QString tool() const;
  void set_tool(const QString& name);
  QString geometry_path() const { return geometry_path_; }
  QString selected_path() const { return selected_path_; }
  QString preview_path() const { return preview_path_; }
  QString construction_path() const { return construction_path_; }
  QString edit_preview_path() const { return edit_preview_path_; }
  QString points_path() const { return points_path_; }
  QString grid_minor_path() const { return grid_minor_path_; }
  QString grid_major_path() const { return grid_major_path_; }
  QString axes_path() const { return axes_path_; }
  bool snap_visible() const;
  double snap_x() const;
  double snap_y() const;
  QString snap_kind() const;
  bool snap_enabled() const { return snap_enabled_; }
  void set_snap_enabled(bool enabled);
  bool finger_draws() const { return finger_draws_; }
  bool grid_on_curves() const { return grid_on_curves_; }
  void set_grid_on_curves(bool enabled);
  void set_finger_draws(bool enabled);
  bool can_undo() const { return document_.can_undo(); }
  bool can_redo() const { return document_.can_redo(); }
  int entity_count() const;
  bool has_selection() const { return session_.selection().has_value(); }
  std::vector<sketchcad::EntityId> selected_entities() const {
    return session_.selected();
  }
  bool spline_selected() const;
  bool inserting_spline_point() const {
    return session_.inserting_spline_point();
  }
  bool in_progress() const { return session_.in_progress(); }
  bool can_finish() const { return session_.can_finish(); }
  QString chamfer_step() const;
  QString fillet_step() const;
  QVariantMap chamfer_handle() const;
  // Translation key of the last rejected action, empty when none.
  QString message() const { return message_; }
  bool formula_available() const {
    return document_.part_definition().has_value();
  }
  double scale() const { return view_.scale(); }
  QString reference_image() const { return reference_image_; }
  bool has_reference() const { return !reference_image_.isEmpty(); }
  double reference_opacity() const { return reference_opacity_; }
  double reference_width() const { return reference_width_mm_; }
  QPointF reference_center() const {
    return {reference_center_.x, reference_center_.y};
  }
  QRectF reference_rect() const;
  bool has_support_reference() const { return !support_loops_.empty(); }
  QString support_reference_path() const { return support_path_; }
  QString support_reference_label() const { return support_label_; }
  void set_reference_opacity(double value);
  void set_reference_width(double value);
  void set_reference_center(QPointF value);
  double grid_step() const { return session_.snap_settings().grid_step_mm; }
  QVariantList dimensions() const;
  QStringList applicable() const;
  QVariantList constraints() const;
  qulonglong selected_constraint() const { return selected_constraint_; }
  void set_selected_constraint(qulonglong id);
  QString constraint_path() const { return constraint_path_; }
  QString conflict_path() const { return conflict_path_; }
  QString diagnosis() const;
  int dof() const;
  QString diagnosis_reason() const;
  QVariantList dimension_labels() const;
  QVariantList constraint_glyphs() const;
  bool constraint_glyphs_enabled() const {
    return constraint_glyphs_enabled_;
  }
  void set_constraint_glyphs_enabled(bool enabled);
  QVariantList selection_properties() const;
  QString selection_title() const;
  QString fixed_path() const { return fixed_path_; }
  QString profile_fill_path() const { return profile_fill_path_; }
  QString open_endpoints_path() const { return open_endpoints_path_; }
  int profile_count() const {
    return static_cast<int>(profile_analysis_.faces.size());
  }
  int hole_count() const;
  int open_endpoint_count() const {
    return static_cast<int>(profile_analysis_.open_endpoints.size());
  }
  int invalid_intersection_count() const {
    return static_cast<int>(profile_analysis_.invalid_intersections.size());
  }
  bool profile_ready() const { return profile_analysis_.ready_for_extrude(); }
  double merge_tolerance() const { return merge_tolerance_; }
  bool auto_dimensions() const { return session_.auto_dimensions(); }
  void set_auto_dimensions(bool enabled);
  bool auto_constraints() const { return session_.auto_constraints(); }
  void set_auto_constraints(bool enabled);
  QString input_field() const;
  double input_value() const;
  QString preview_dimension_path() const { return preview_dimension_path_; }
  QString preview_dimension_arrows_path() const {
    return preview_dimension_arrows_path_;
  }
  QVariantList preview_dimension_labels() const;
  QString dimension_path() const { return dimension_path_; }
  QString dimension_arrows_path() const { return dimension_arrows_path_; }

  Q_INVOKABLE void set_viewport_size(double width, double height);
  Q_INVOKABLE void hover(double x, double y);
  Q_INVOKABLE void press(double x, double y);
  Q_INVOKABLE void drag(double x, double y);
  Q_INVOKABLE void release(double x, double y);
  Q_INVOKABLE void pan(double dx, double dy);
  Q_INVOKABLE void zoom_at(double x, double y, double factor);
  Q_INVOKABLE void fit();
  Q_INVOKABLE bool finish();
  Q_INVOKABLE bool cancel();
  Q_INVOKABLE void clear_selection();
  Q_INVOKABLE bool delete_selection();
  Q_INVOKABLE bool sketch_pattern(int count_x, double step_x, int count_y,
                                  double step_y);
  Q_INVOKABLE bool sketch_circular_pattern(int count, double step_degrees);
  Q_INVOKABLE bool sketch_mirror(const QString& axis);
  Q_INVOKABLE bool sketch_text(const QString& text, double height);
  Q_INVOKABLE bool undo();
  Q_INVOKABLE bool redo();
  // Creates a dimension at the current measured value; 0 on failure.
  Q_INVOKABLE qulonglong add_dimension(const QString& kind, qulonglong first,
                                       qulonglong second = 0);
  // Angles in degrees. False with a message key when rejected.
  Q_INVOKABLE bool set_dimension(qulonglong id, double value);
  // Binds a driving dimension to a part-parameter formula (degrees for an
  // angle). An empty formula keeps the current value and clears the binding.
  Q_INVOKABLE bool set_dimension_expression(qulonglong id,
                                            const QString& expression);
  // Creates the constraint or dimension `key` on the selection; 0 when it is
  // not applicable (message invalid_action) or rejected.
  Q_INVOKABLE qulonglong apply(const QString& key);
  Q_INVOKABLE bool remove_constraint(qulonglong id);
  Q_INVOKABLE bool enter_value(double value);
  Q_INVOKABLE bool resize_chamfer(double dx, double dy);
  Q_INVOKABLE bool merge_vertices(double tolerance,
                                  bool collapse_short_edges = false);
  // U09: moving a dimension by its text, as one gesture.
  Q_INVOKABLE bool begin_dimension_drag(qulonglong id);
  Q_INVOKABLE void drag_dimension(double x, double y);
  Q_INVOKABLE void end_dimension_drag();
  Q_INVOKABLE void cancel_dimension_drag();
  // Highlights the constraints the diagnosis lists as dependent.
  Q_INVOKABLE void highlight_dependent();
  Q_INVOKABLE QPointF screen_of(double x_mm, double y_mm) const;
  // Underlay controls: load/clear, aspect from the decoded image, nudge in mm.
  Q_INVOKABLE void set_reference_image(const QString& path);
  Q_INVOKABLE void clear_reference_image();
  Q_INVOKABLE void center_reference();
  Q_INVOKABLE void set_reference_aspect(double aspect);
  Q_INVOKABLE void nudge_reference(double dx, double dy);
  Q_INVOKABLE void begin_insert_spline_point();
  // Updates the screen-only support outline. Loops are sketch-local mm and
  // include outer boundaries as well as inner hole wires.
  void set_support_reference(
      const std::vector<std::vector<sketchcad::Position>>& loops,
      const QString& label);
  void set_support_reference(const std::vector<sketchcad::Position>& points,
                             const QString& label);
  void clear_support_reference();
  Q_INVOKABLE QPointF world_of(double x, double y) const;
  Q_INVOKABLE void prepare_file_operation();
  // Replaces the active sketch with a stored house floor plan, resetting the
  // sketch tool and undo history. Rejected while a part document is active.
  bool load_plan_sketch(const sketchcad::Sketch& plan);

 signals:
  void changed();
  void reference_changed();
  void reference_image_changed();
  void file_operation_prepared();

 private:
  friend class ProjectSession;
  void reset_after_open();
  sketchcad::Position world(double x, double y) const;
  void sync_tolerances();
  void refresh_scene();
  void refresh_grid();
  void refresh_support_path();
  void refresh_dimensions();
  void dimension_paths(const sketchcad::Sketch& sketch, QString& lines,
                       QString& arrows) const;
  QString curve_path(const sketchcad::Sketch& sketch,
                     const sketchcad::Entity& entity) const;
  QString marker_path(sketchcad::Position p, double radius_px) const;
  // First selected line, circle or arc; 0 if none.
  sketchcad::EntityId first_curve() const;
  QString entity_path(const sketchcad::Sketch& sketch, sketchcad::EntityId id,
                      double marker_px) const;
  std::optional<sketchcad::EntityId> add_action(sketchcad::Sketch& sketch,
                                                const QString& key) const;
  // Diagnosis and applicable actions, recomputed only when needed.
  void refresh_analysis();
  // After a rejected command, highlights the conflict of `candidate`.
  void highlight_rejected(bool ok, const sketchcad::Sketch& candidate);

  sketchcad::Document document_;
  sketchcad::ToolSession session_{document_};
  sketchcad::ViewTransform view_;
  std::vector<std::vector<sketchcad::Position>> support_loops_;
  QString support_label_;
  QString support_path_;
  QString reference_image_;
  double reference_opacity_ = 0.35;
  double reference_width_mm_ = 100;
  double reference_aspect_ = 1;
  sketchcad::Position reference_center_{0, 0};
  double width_ = 0;
  double height_ = 0;
  bool snap_enabled_ = true;
  bool finger_draws_ = true;
  bool grid_on_curves_ = false;
  bool snap_hint_ = false;
  bool constraint_glyphs_enabled_ = true;
  sketchcad::SolveStatus last_status_ = sketchcad::SolveStatus::kSolved;
  void refresh_tool_message();
  QString message_;
  QString geometry_path_;
  QString selected_path_;
  QString preview_path_;
  QString construction_path_;
  QString edit_preview_path_;
  QString points_path_;
  QString grid_minor_path_;
  QString grid_major_path_;
  QString axes_path_;
  QString constraint_path_;
  QString conflict_path_;
  QString fixed_path_;
  QString profile_fill_path_;
  QString open_endpoints_path_;
  sketchcad::ProfileAnalysis profile_analysis_;
  std::uint64_t profile_revision_ = 0;
  bool profile_analysed_ = false;
  bool profile_was_gesture_ = false;
  double merge_tolerance_ = sketchcad::kDefaultMergeTolerance;
  QString dimension_path_;
  QString dimension_arrows_path_;
  QString preview_dimension_path_;
  sketchcad::EntityId dragged_dimension_ = 0;
  QString preview_dimension_arrows_path_;
  qulonglong selected_constraint_ = 0;
  std::vector<sketchcad::EntityId> conflict_entities_;
  sketchcad::Diagnosis diagnosis_;
  std::uint64_t analysed_revision_ = 0;
  bool analysed_ = false;
  std::uint64_t scene_revision_ = std::numeric_limits<std::uint64_t>::max();
  QStringList applicable_;
  std::optional<std::vector<sketchcad::EntityId>> applicable_selection_;
};
