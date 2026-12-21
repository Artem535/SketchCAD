#pragma once

#include <QColor>
#include <QFutureWatcher>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QVariant>
#include <QVariantList>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "cad_colored_shape.h"
#include "sketchcad/assembly_geometry.h"
#include "sketchcad/assembly_solver.h"
#include "sketchcad/document.h"
#include "sketchcad/extrusion.h"
#include "sketchcad/part_rebuild.h"

class SketchController;
class CadView;

struct AssemblyModelCacheEntry {
  TopoDS_Shape shape;
  std::array<double, 6> bounds{};
  std::optional<QColor> color;
  QString error;
};

// Result of an off-thread assembly geometry build. It is moved back to the
// PartController on the GUI thread; TopoDS shape handles are safe to transfer
// after the worker stops touching them.
struct AssemblyGeometrySnapshot {
  std::optional<TopoDS_Shape> shape;
  QString message;
  QStringList conflicts;
  std::map<std::string, AssemblyModelCacheEntry> models;
  std::map<std::string, sketchcad::StlImportResult> stls;
  std::vector<CadColoredShape> colors;
};

class PartController : public QObject {
  Q_OBJECT
  Q_PROPERTY(bool has_extrusion READ has_extrusion NOTIFY changed)
  Q_PROPERTY(bool can_add_gear READ can_add_gear NOTIFY changed)
  Q_PROPERTY(bool previewing READ previewing NOTIFY changed)
  Q_PROPERTY(bool can_confirm READ can_confirm NOTIFY changed)
  Q_PROPERTY(double height READ height NOTIFY changed)
  Q_PROPERTY(double volume READ volume NOTIFY changed)
  Q_PROPERTY(double clearance READ clearance NOTIFY changed)
  Q_PROPERTY(int bodyCount READ bodyCount NOTIFY changed)
  Q_PROPERTY(QVariantList layers READ layers NOTIFY changed)
  Q_PROPERTY(QString error READ error NOTIFY changed)
  Q_PROPERTY(QString active_sketch READ active_sketch NOTIFY changed)
  Q_PROPERTY(QVariantList features READ features NOTIFY changed)
  Q_PROPERTY(QVariantList parameters READ parameters NOTIFY changed)
  Q_PROPERTY(QString preview_kind READ preview_kind NOTIFY changed)
  Q_PROPERTY(int selected_edge_count READ selected_edge_count NOTIFY changed)
  Q_PROPERTY(QVariantList selected_edges READ selected_edges NOTIFY changed)
  Q_PROPERTY(double cut_depth READ cut_depth NOTIFY changed)
  Q_PROPERTY(bool extrusion_reversed READ extrusion_reversed NOTIFY changed)
  Q_PROPERTY(bool assembly_mode READ assembly_mode NOTIFY changed)
  Q_PROPERTY(bool assembly_available READ assembly_available NOTIFY changed)
  Q_PROPERTY(bool assemblyOnly READ assembly_only NOTIFY changed)
  Q_PROPERTY(bool assembly_loading READ assembly_loading NOTIFY changed)
  Q_PROPERTY(QVariantList assembly_components READ assembly_components NOTIFY changed)
  Q_PROPERTY(QString assembly_message READ assembly_message NOTIFY changed)
  Q_PROPERTY(QStringList assembly_conflicts READ assembly_conflicts NOTIFY changed)
  Q_PROPERTY(QVariantList assembly_constraints READ assembly_constraints NOTIFY changed)
  Q_PROPERTY(int assembly_dof READ assembly_dof NOTIFY changed)
  Q_PROPERTY(QString assembly_status READ assembly_status NOTIFY changed)
 public:
  explicit PartController(SketchController&, QObject* parent = nullptr);
  ~PartController() override;
  bool has_extrusion() const;
  bool can_add_gear() const;
  // A body may start from a solid primitive, without a base extrusion.
  bool has_body() const;
  bool previewing() const { return previewing_; }
  bool can_confirm() const;
  double height() const { return input_height_; }
  double volume() const;
  double clearance() const;
  int bodyCount() const;
  QVariantList layers() const;
  QString error() const { return error_; }
  QString active_sketch() const { return QString::number(document_.active_sketch()); }
  QVariantList features() const;
  QVariantList parameters() const;
  QString preview_kind() const {
    if (preview_ai_) return "ai";
    if (preview_fillet_) return "fillet";
    if (preview_chamfer_) return "chamfer";
    if (preview_cut_) return preview_bounded_cut_ ? "cut_depth" : "cut";
    return "extrusion";
  }
  double cut_depth() const { return input_cut_depth_; }
  bool extrusion_reversed() const { return extrusion_reversed_; }
  bool assembly_mode() const { return assembly_mode_; }
  bool assembly_available() const;
  bool assembly_only() const;
  // Sets the directory used to resolve relative external model paths.
  void set_project_directory(const QString& directory);
  QVariantList assembly_components() const;
  bool assembly_loading() const { return assembly_loading_; }
  QString assembly_message() const { return assembly_message_; }
  QStringList assembly_conflicts() const { return assembly_conflicts_; }
  QVariantList assembly_constraints() const;
  int assembly_dof() const { return assembly_dof_; }
  QString assembly_status() const { return assembly_status_; }
  // Result transfer and worker-only switch. The worker PartController must
  // compute synchronously; the public controller loads in the background.
  void set_assembly_async_enabled(bool enabled) {
    assembly_async_enabled_ = enabled;
  }
  AssemblyGeometrySnapshot take_assembly_snapshot();
  int selected_edge_count() const { return int(selected_edges_.size()); }
  QVariantList selected_edges() const;
  Q_INVOKABLE bool add_top_sketch();
  Q_INVOKABLE bool add_base_sketch(const QString& plane);
  Q_INVOKABLE bool add_gear(int teeth, double module, double face_width,
                            double bore_diameter, double hub_diameter,
                            double hub_protrusion);
  Q_INVOKABLE bool add_body_sketch(const QString& face,
                                   const QString& body = QString());
  Q_INVOKABLE bool add_helix(double radius, double pitch, double height,
                             double width, double thickness,
                             bool right_handed = true,
                             const QString& profile = QString());
  Q_INVOKABLE bool set_clearance(double millimetres);
  Q_INVOKABLE bool pattern_sketch(const QString& id, int count_x,
                                  double step_x, int count_y, double step_y);
  Q_INVOKABLE bool import_contour(const QString& id, const QString& path);
  Q_INVOKABLE bool import_artwork_regions(const QString& id, const QString& path);
  Q_INVOKABLE bool add_image_trace_sketches(const QString& id,
                                            const QString& image_path,
                                            double width_mm,
                                            bool all_components, bool invert,
                                            bool exclude_border);
  Q_INVOKABLE bool offset_sketch(const QString& id, double distance,
                                 bool round_joins);
  Q_INVOKABLE bool add_text(const QString& text, double height,
                            double depth, bool raised = false);
  Q_INVOKABLE bool boolean_bodies(const QString& body_a,
                                  const QString& body_b, bool cut);
  Q_INVOKABLE bool add_layer(const QString& name, const QString& color,
                             const QString& parent = QString());
  Q_INVOKABLE bool set_layer_color(const QString& name, const QColor& color);
  Q_INVOKABLE bool set_layer_visible(const QString& name, bool visible);
  Q_INVOKABLE bool set_layer_parent(const QString& name, const QString& parent);
  Q_INVOKABLE bool set_feature_layer(const QString& id, const QString& layer);
  Q_INVOKABLE bool add_parametric_pattern(int count, double step_degrees);
  Q_INVOKABLE bool add_parametric_linear_pattern(int count_x, double step_x,
                                                 int count_y, double step_y);
  Q_INVOKABLE bool set_pattern_parameters(const QString& id, int count,
                                          double step_degrees);
  Q_INVOKABLE bool add_parametric_mirror(bool mirror_x);
  // Creates a separate sketch filled with diamond holes inside the closed
  // boundary contour(s) of the active body/fixed-plane sketch.
  Q_INVOKABLE bool add_diamond_fill_sketch(double step_x, double step_y,
                                           double width, double height,
                                           double margin = 2.0);
  // Creates a separate sketch filled with regular hexagons inside the closed
  // boundary of the active body/fixed-plane sketch.
  Q_INVOKABLE bool add_honeycomb_fill_sketch(double cell, double wall,
                                             double margin, bool flat_top);
  // Creates a new sketch on the active support with TTF/OTF text outlines.
  Q_INVOKABLE bool add_font_sketch(const QString& font_path,
                                   const QString& text, double height);
  Q_INVOKABLE bool set_mirror_axis(const QString& id, bool mirror_x);
  Q_INVOKABLE bool add_parametric_text(const QString& text, double height,
                                       double depth, bool raised = false,
                                       const QString& face = QString());
  Q_INVOKABLE bool set_text_parameters(const QString& id, const QString& text,
                                       double height);
  Q_INVOKABLE bool set_fillet_radius(const QString& id, double radius);
  Q_INVOKABLE bool set_chamfer_distance(const QString& id, double distance);
  Q_INVOKABLE bool set_shell_parameters(const QString& id, double thickness,
                                        int opening);
  // Creates a sketch on a world plane reported by CadView::face_picked.
  Q_INVOKABLE bool add_fixed_plane_sketch(const QVariantList& plane);
  Q_INVOKABLE bool add_offset_plane_sketch(const QVariantList& plane,
                                           double offset);
  Q_INVOKABLE bool add_mid_plane_sketch(const QVariantList& first,
                                        const QVariantList& second);
  Q_INVOKABLE bool add_face_plane_sketch(const QVariantList& plane,
                                         double offset, const QString& body);
  Q_INVOKABLE bool add_through_hole(const QVariantList& plane, double diameter,
                                    double offset_x, double offset_y,
                                    const QString& body);
  Q_INVOKABLE bool add_body_mirror(int axis, const QString& body);
  Q_INVOKABLE bool add_body_pattern(int count_x, int count_y, double step_x,
                                    double step_y, const QString& body);
  Q_INVOKABLE bool add_shell(double thickness, int opening,
                             const QString& body);
  Q_INVOKABLE bool edit_sketch(const QString& id);
  Q_INVOKABLE bool begin_cut(const QString& id);
  Q_INVOKABLE bool begin_cut_depth(const QString& id, const QVariant& depth);
  Q_INVOKABLE bool preview_cut_depth(const QVariant& depth);
  Q_INVOKABLE bool set_parameter(const QString& name, const QString& expression);
  // Exports the last successfully built body; false with `error` otherwise.
  Q_INVOKABLE bool export_stl(const QString& path);
  Q_INVOKABLE bool export_step(const QString& path);
  Q_INVOKABLE bool export_3mf(const QString& path);
  Q_INVOKABLE bool export_stl_set(const QString& path);
  // Replaces the current part with one body from an OpenSCAD-subset script
  // (ADR-0006); the script is stored in the part definition.
  Q_INVOKABLE bool import_script_body(const QString& script, int solid);
  // Multi-body (ADR-0007): one independent chain per script solid.
  Q_INVOKABLE bool import_script_all(const QString& script, int solids);
  Q_INVOKABLE bool remove_parameter(const QString& name);
  Q_INVOKABLE bool remove_feature(const QString& id);
  Q_INVOKABLE bool move_feature(const QString& id, int direction);
  Q_INVOKABLE bool begin_preview();
  Q_INVOKABLE bool begin_fillet(double radius,
                                const QString& body = QString());
  Q_INVOKABLE bool begin_fillet_edges(const QVariantList& edges);
  Q_INVOKABLE bool begin_chamfer(double distance,
                                 const QString& body = QString());
  Q_INVOKABLE bool begin_chamfer_edges(const QVariantList& edges);
  Q_INVOKABLE bool toggle_edge(const QVariantList& reference);
  Q_INVOKABLE void clear_edges();
  Q_INVOKABLE bool begin_selected_fillet();
  Q_INVOKABLE bool begin_selected_chamfer();
  // Preview a complete scripted/AI definition without committing it.
  bool begin_ai_preview(const sketchcad::PartDefinition& definition,
                        std::string label = "AI build");
  Q_INVOKABLE bool preview_fillet(double radius);
  Q_INVOKABLE bool preview_chamfer(double distance);
  Q_INVOKABLE bool preview_height(const QVariant& height);
  Q_INVOKABLE bool set_extrusion_direction(bool inward);
  Q_INVOKABLE bool enter_assembly_mode();
  Q_INVOKABLE void leave_assembly_mode();
  Q_INVOKABLE bool set_assembly_placement(const QString& component, double tx,
                                          double ty, double tz, double rx,
                                          double ry, double rz, bool visible);
  Q_INVOKABLE bool set_assembly_visibility(const QString& component,
                                           bool visible);
  Q_INVOKABLE bool reset_assembly_placement(const QString& component);
  Q_INVOKABLE bool import_assembly_stl(const QString& path);
  Q_INVOKABLE bool import_assembly_model(const QString& path);
  Q_INVOKABLE bool add_assembly_constraint(const QString& kind,
                                           const QString& first,
                                           const QString& second,
                                           const QString& first_axis,
                                           const QString& second_axis,
                                           double value);
  // Adds a coincident/coaxial constraint from local point/axis/plane
  // references. Each reference list is [kind, px,py,pz, dx,dy,dz] with kind
  // "point", "axis" or "plane". Only body components are accepted.
  Q_INVOKABLE bool add_assembly_reference_constraint(
      const QString& kind, const QString& first, const QString& second,
      const QVariantList& first_reference,
      const QVariantList& second_reference);
  // Converts a world-space CadView reference [kind,px,py,pz,dx,dy,dz] into
  // the selected body's local coordinates. Empty on invalid/mesh/outside pick.
  Q_INVOKABLE QVariantList localize_assembly_reference(
      const QString& component, const QVariantList& world_reference);
  Q_INVOKABLE bool remove_assembly_constraint(const QString& id);
  Q_INVOKABLE bool confirm();
  Q_INVOKABLE void cancel();
  Q_INVOKABLE bool remove();
  Q_INVOKABLE void attach_view(QObject* view);
  // Target body for a fixed-plane cut; cleared when the document changes.
  Q_INVOKABLE void select_body(const QString& id);
  // Automatic read-only drawing sheet for the current committed part, as a
  // PNG data URL, and the exact dimension list that the AI also receives.
  Q_INVOKABLE QString render_drawing_sheet(int width, int height) const;
  Q_INVOKABLE QVariantList drawing_dimensions() const;
  // Current part (or the implicit 2D extrusion) for AI chat context.
  sketchcad::PartDefinition current_definition() const;
  void reset();
 signals:
  void changed();
 private:
  bool validate(const sketchcad::Sketch&, std::optional<double>);
  bool validate_part(const sketchcad::PartDefinition&);
  std::optional<sketchcad::Extrusion> build(const sketchcad::PartDefinition&);
  enum class ExportFormat { kStl, kStep, kThreeMf };
  bool export_shape(const QString& path, ExportFormat format);
  sketchcad::PartDefinition definition() const;
  bool begin_cut_impl(const QString& id, std::optional<QVariant> depth);
  static std::optional<sketchcad::Length> parse_length(const QVariant& value);
  static QString length_text(const sketchcad::Length& value,
                             const sketchcad::ParameterValues& parameters);
  static std::optional<sketchcad::EdgeReference> parse_edge_reference(
      const QVariantList& values);
  void clear_selection_state();
  void refresh();
  QString resolve_assembly_model_path(const std::string& path) const;
  const AssemblyModelCacheEntry* load_assembly_model(const QString& resolved);
  void sync_extrusion_direction();
  void update_sketch_support_reference();
  void publish();
  void publish_selection();
  void notify_document();
  void apply_layer_visibility();
  void update_assembly_geometry();
  bool start_assembly_load();
  void apply_assembly_snapshot(AssemblyGeometrySnapshot snapshot);
  void update_assembly_diagnosis();
  std::vector<sketchcad::AssemblyFrame> assembly_frames(
      const sketchcad::PartDefinition& part) const;
  void clear_assembly_state();
  SketchController& controller_;
  sketchcad::Document& document_;
  QPointer<CadView> view_;
  std::optional<sketchcad::Extrusion> committed_;
  std::vector<sketchcad::Extrusion> bodies_;
  std::vector<sketchcad::FeatureId> body_feature_ids_;
  std::optional<sketchcad::Extrusion> candidate_;
  std::optional<std::uint64_t> revision_seen_;
  std::uint64_t preview_revision_ = 0;
  double input_height_ = 10;
  bool previewing_ = false;
  QString error_;
  bool preview_cut_ = false;
  bool preview_bounded_cut_ = false;
  bool preview_ai_ = false;
  std::string preview_label_;
  bool preview_fillet_ = false;
  bool preview_chamfer_ = false;
  double input_cut_depth_ = 1;
  bool extrusion_reversed_ = false;
  std::optional<sketchcad::PartDefinition> candidate_definition_;
  std::vector<sketchcad::EdgeReference> selected_edges_;
  std::optional<sketchcad::FeatureId> selected_body_;
  bool assembly_mode_ = false;
  QString assembly_message_;
  QStringList assembly_conflicts_;
  int assembly_dof_ = -1;
  QString assembly_status_;
  std::vector<std::uint64_t> assembly_violated_;
  std::vector<std::uint64_t> assembly_dependent_;
  std::optional<TopoDS_Shape> assembly_shape_;
  std::vector<CadColoredShape> assembly_colored_components_;
  std::map<std::string, sketchcad::StlImportResult> assembly_stl_cache_;
  std::map<std::string, AssemblyModelCacheEntry> assembly_model_cache_;
  QString project_directory_;
  QFutureWatcher<AssemblyGeometrySnapshot>* assembly_watcher_ = nullptr;
  bool assembly_loading_ = false;
  bool assembly_async_enabled_ = true;
  std::uint64_t assembly_generation_ = 0;
  std::uint64_t assembly_load_revision_ = 0;
  // Cached geometry-derived drawing dimensions from the last sheet render.
  mutable QVariantList drawing_auto_dimensions_;
  mutable qint64 drawing_auto_revision_ = -1;

};
