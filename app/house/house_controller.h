#pragma once

#include <QImage>
#include <QObject>
#include <QString>
#include <QThread>
#include <QUrl>

#include <functional>
#include <QVariantList>
#include <QVariantMap>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include "sketchcad/facade_layout.h"
#include "sketchcad/house_levels.h"

class AiSettings;
class HouseAiWorker;
struct SketchcadFilamentCamera;

struct PlanRectangle {
  double x0 = 0;
  double y0 = 0;
  double x1 = 0;
  double y1 = 0;
};

// House-design plugin controller. Owns the facade parameters, validates them
// against the Yafasad instruction rules, builds the OCCT compound shown by the
// normal 3D viewport and renders a flat elevation PNG without OpenGL.
class HouseController : public QObject {
  Q_OBJECT
  Q_PROPERTY(QVariantMap parameters READ parameters NOTIFY changed)
  Q_PROPERTY(QVariantList openings READ openings NOTIFY changed)
  Q_PROPERTY(QVariantList object_library READ object_library NOTIFY changed)
  Q_PROPERTY(QVariantList component_library READ component_library NOTIFY changed)
  Q_PROPERTY(QVariantList component_instances READ component_instances NOTIFY changed)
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
  Q_PROPERTY(bool ai_running READ ai_running NOTIFY changed)
  Q_PROPERTY(QString ai_status READ ai_status NOTIFY changed)
  Q_PROPERTY(QString ai_error READ ai_error NOTIFY changed)
  Q_PROPERTY(QString ai_text READ ai_text NOTIFY changed)
  Q_PROPERTY(QString shape READ shape NOTIFY changed)
  Q_PROPERTY(double house_width READ house_width NOTIFY changed)
  Q_PROPERTY(double house_depth READ house_depth NOTIFY changed)
  Q_PROPERTY(int active_wall READ active_wall NOTIFY changed)
  Q_PROPERTY(QString active_wall_name READ active_wall_name NOTIFY changed)
  Q_PROPERTY(bool filament_available READ filament_available CONSTANT)
  Q_PROPERTY(QString filament_error READ filament_error NOTIFY changed)
  Q_PROPERTY(int render_width READ render_width NOTIFY changed)
  Q_PROPERTY(int render_height READ render_height NOTIFY changed)
  Q_PROPERTY(int render_quality READ render_quality NOTIFY changed)
  Q_PROPERTY(QString render_mode READ render_mode NOTIFY changed)
  Q_PROPERTY(int render_samples READ render_samples NOTIFY changed)
  Q_PROPERTY(QString preview_url READ preview_url NOTIFY changed)
  Q_PROPERTY(QString preview_error READ preview_error NOTIFY changed)
  Q_PROPERTY(QString reference_photo_path READ reference_photo_path NOTIFY changed)
  Q_PROPERTY(QUrl reference_photo_url READ reference_photo_url NOTIFY changed)
  Q_PROPERTY(bool reference_photo_available READ reference_photo_available NOTIFY changed)
  Q_PROPERTY(QVariantList facade_layers READ facade_layers NOTIFY changed)
  Q_PROPERTY(bool facade_visible READ facade_visible NOTIFY changed)
  Q_PROPERTY(bool render_camera_ready READ render_camera_ready NOTIFY changed)
  Q_PROPERTY(QString batten_type READ batten_type NOTIFY changed)
  Q_PROPERTY(bool plan_mode READ plan_mode NOTIFY changed)
  Q_PROPERTY(bool component_mode READ component_mode NOTIFY changed)
  Q_PROPERTY(int plan_wall_count READ plan_wall_count NOTIFY changed)
  Q_PROPERTY(bool plan_source_available READ plan_source_available NOTIFY changed)
  Q_PROPERTY(int plan_level_count READ plan_level_count NOTIFY changed)
  Q_PROPERTY(int active_plan_level READ active_plan_level NOTIFY changed)
  Q_PROPERTY(QVariantList plan_level_names READ plan_level_names NOTIFY changed)
  Q_PROPERTY(QVariantList plan_objects READ plan_objects NOTIFY changed)
  Q_PROPERTY(QString active_plan_name READ active_plan_name NOTIFY changed)
  Q_PROPERTY(bool plan_facade_enabled READ plan_facade_enabled NOTIFY changed)
  Q_PROPERTY(bool plan_roof_enabled READ plan_roof_enabled NOTIFY changed)
  Q_PROPERTY(double plan_roof_height READ plan_roof_height NOTIFY changed)
  Q_PROPERTY(double plan_roof_overhang READ plan_roof_overhang NOTIFY changed)
  Q_PROPERTY(bool plan_slab_enabled READ plan_slab_enabled NOTIFY changed)
  Q_PROPERTY(double plan_slab_thickness READ plan_slab_thickness NOTIFY changed)
  Q_PROPERTY(bool plan_chimney_enabled READ plan_chimney_enabled NOTIFY changed)
  Q_PROPERTY(double plan_chimney_x READ plan_chimney_x NOTIFY changed)
  Q_PROPERTY(double plan_chimney_y READ plan_chimney_y NOTIFY changed)
  Q_PROPERTY(double plan_chimney_width READ plan_chimney_width NOTIFY changed)
  Q_PROPERTY(double plan_chimney_depth READ plan_chimney_depth NOTIFY changed)
  Q_PROPERTY(double plan_chimney_height READ plan_chimney_height NOTIFY changed)
  Q_PROPERTY(bool plan_terrace_enabled READ plan_terrace_enabled NOTIFY changed)
  Q_PROPERTY(QString plan_terrace_side READ plan_terrace_side NOTIFY changed)
  Q_PROPERTY(bool plan_terrace_railing READ plan_terrace_railing NOTIFY changed)
  Q_PROPERTY(int plan_terrace_steps READ plan_terrace_steps NOTIFY changed)
  Q_PROPERTY(bool plan_terrace_under_roof READ plan_terrace_under_roof NOTIFY changed)
  Q_PROPERTY(double plan_terrace_offset READ plan_terrace_offset NOTIFY changed)
  Q_PROPERTY(double plan_terrace_width READ plan_terrace_width NOTIFY changed)
  Q_PROPERTY(double plan_terrace_depth READ plan_terrace_depth NOTIFY changed)
  Q_PROPERTY(double plan_terrace_height READ plan_terrace_height NOTIFY changed)
  Q_PROPERTY(int plan_terrace_columns READ plan_terrace_columns NOTIFY changed)
  Q_PROPERTY(QString plan_wall_color READ plan_wall_color NOTIFY changed)
  Q_PROPERTY(QString plan_roof_color READ plan_roof_color NOTIFY changed)
  Q_PROPERTY(QString plan_panel_color READ plan_panel_color NOTIFY changed)
  Q_PROPERTY(QString plan_wall_finish READ plan_wall_finish NOTIFY changed)
  Q_PROPERTY(QString plan_assumptions READ plan_assumptions NOTIFY changed)
  Q_PROPERTY(QString plan_roof_type READ plan_roof_type NOTIFY changed)
  Q_PROPERTY(QString plan_accent_side READ plan_accent_side NOTIFY changed)
  Q_PROPERTY(QString plan_accent_finish READ plan_accent_finish NOTIFY changed)
  Q_PROPERTY(QString plan_accent_color READ plan_accent_color NOTIFY changed)
  Q_PROPERTY(QString plan_trim_color READ plan_trim_color NOTIFY changed)
  Q_PROPERTY(bool plan_plinth_enabled READ plan_plinth_enabled NOTIFY changed)
  Q_PROPERTY(double plan_plinth_height READ plan_plinth_height NOTIFY changed)
  Q_PROPERTY(double plan_plinth_thickness READ plan_plinth_thickness NOTIFY changed)
  Q_PROPERTY(QString plan_plinth_color READ plan_plinth_color NOTIFY changed)
  Q_PROPERTY(bool plan_gutter_enabled READ plan_gutter_enabled NOTIFY changed)
  Q_PROPERTY(QString view_preset READ view_preset NOTIFY changed)
 public:
  explicit HouseController(QObject* parent = nullptr);
  ~HouseController() override;

  QVariantMap parameters() const;
  QVariantList openings() const;
  QVariantList object_library() const;
  QVariantList component_library() const;
  QVariantList component_instances() const;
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
  bool ai_running() const { return ai_running_; }
  QString ai_status() const { return ai_status_; }
  QString ai_error() const { return ai_error_; }
  QString ai_text() const { return ai_text_; }
  // "wall" (single flat wall) or "house" (rectangular plan of four walls).
  QString shape() const { return shape_; }
  double house_width() const { return house_width_; }
  double house_depth() const { return house_depth_; }
  int active_wall() const { return active_wall_; }
  QString active_wall_name() const;
  // True only when the optional Filament desktop renderer was compiled in.
  bool filament_available() const;
  QString filament_error() const { return filament_error_; }
  int render_width() const { return render_width_; }
  int render_height() const { return render_height_; }
  int render_quality() const { return render_quality_; }
  QString render_mode() const { return render_mode_; }
  int render_samples() const { return render_samples_; }
  QString preview_url() const { return preview_url_; }
  QString preview_error() const { return preview_error_; }
  QString reference_photo_path() const { return reference_photo_path_; }
  QUrl reference_photo_url() const;
  bool reference_photo_available() const { return !reference_photo_path_.isEmpty(); }
  QVariantList facade_layers() const;
  bool facade_visible() const;
  bool render_camera_ready() const;
  QString batten_type() const { return batten_type_; }

  // The AI connection settings are owned by the app shell (main.cpp) and may
  // be absent in tests; without them plan_ai reports a missing key.
  void set_ai_settings(AiSettings* settings) { ai_settings_ = settings; }
  // The app shell supplies the active Sketch document. The facade/sketch
  // bridge is optional so standalone HouseController tests still work.
  using PlanProvider = std::function<sketchcad::Sketch()>;
  using PlanLoader = std::function<bool(const sketchcad::Sketch&)>;
  void set_plan_provider(PlanProvider provider);
  void set_plan_loader(PlanLoader loader);
  bool plan_mode() const;
  bool component_mode() const;
  int plan_wall_count() const;
  int plan_opening_cut_count() const { return plan_opening_cut_count_; }
  int plan_level_count() const;
  int active_plan_level() const;
  QVariantList plan_level_names() const;
  QVariantList plan_objects() const;
  QString active_plan_name() const;
  bool plan_source_available() const;
  // Uses the current Sketch as the single plan and shows its walls in the
  // Z-up view. Floors, facade attachment and persistence come later.
  Q_INVOKABLE bool use_current_sketch_as_plan();
  // HITL: turns the current closed sketch contour into a fixed component-only
  // house.shell_polygon (plus a hip roof). The confirmed vertices are then
  // locked for subsequent AI declarations.
  Q_INVOKABLE bool use_current_sketch_as_component_footprint();
  Q_INVOKABLE bool add_plan_level();
  Q_INVOKABLE bool add_plan_object(const QString& type_id, int wall,
                                   double offset, double width, double height,
                                   double sill,
                                   const QString& label = QString());
  Q_INVOKABLE bool add_floor_plan_object(const QString& type_id, double x,
                                         double y, double width, double depth,
                                         double height, double sill,
                                         const QString& label = QString());
  Q_INVOKABLE bool remove_plan_object(int index);
  Q_INVOKABLE bool set_plan_object_override(int index, const QString& name,
                                            const QString& expression);
  Q_INVOKABLE QVariantList plan_object_parameters(int index) const;
  Q_INVOKABLE bool set_active_plan_level(int index);
  Q_INVOKABLE bool rename_active_plan_level(const QString& name);
  Q_INVOKABLE bool remove_active_plan_level();
  Q_INVOKABLE bool set_plan_facade_enabled(bool enabled);
  bool plan_facade_enabled() const { return plan_facade_enabled_; }
  Q_INVOKABLE bool set_plan_roof_enabled(bool enabled);
  Q_INVOKABLE bool set_plan_roof_height(double height);
  Q_INVOKABLE bool set_plan_roof_overhang(double overhang);
  Q_INVOKABLE bool set_plan_slab_enabled(bool enabled);
  Q_INVOKABLE bool set_plan_slab_thickness(double thickness);
  Q_INVOKABLE bool set_plan_chimney(bool enabled, double x, double y,
                                    double width, double depth, double height);
  Q_INVOKABLE bool set_plan_terrace(bool enabled, const QString& side,
                                    double offset, double width, double depth,
                                    double height, int columns);
  Q_INVOKABLE bool set_plan_terrace_railing(bool enabled);
  Q_INVOKABLE bool set_plan_terrace_steps(int steps);
  Q_INVOKABLE bool set_plan_terrace_under_roof(bool enabled);
  Q_INVOKABLE bool set_plan_colors(const QString& wall_color,
                                   const QString& roof_color,
                                   const QString& panel_color);
  Q_INVOKABLE bool set_plan_trim_color(const QString& trim_color);
  Q_INVOKABLE bool set_plan_wall_finish(const QString& finish);
  Q_INVOKABLE bool set_plan_assumptions(const QString& text);
  Q_INVOKABLE bool set_plan_roof_type(const QString& type);
  Q_INVOKABLE bool set_plan_accent(const QString& side, const QString& finish,
                                    const QString& color);
  Q_INVOKABLE bool set_plan_plinth(bool enabled, double height,
                                    double thickness, const QString& color);
  Q_INVOKABLE bool set_plan_gutter(bool enabled);
  Q_INVOKABLE bool set_view_preset(const QString& preset);
  // Material library assignments (slot id -> material id). Empty means the
  // legacy colour/procedural finish. The material plugin drives these from
  // its own QML workspace; rendering/export reads the same project state.
  std::map<std::string, std::string> material_assignments() const;
  bool set_material_assignment(const std::string& slot,
                               const std::string& material_id);
  bool clear_material_assignment(const std::string& slot);
  bool plan_roof_enabled() const { return plan_roof_enabled_; }
  double plan_roof_height() const { return plan_roof_height_; }
  double plan_roof_overhang() const { return plan_roof_overhang_; }
  bool plan_slab_enabled() const { return plan_slab_enabled_; }
  double plan_slab_thickness() const { return plan_slab_thickness_; }
  bool plan_chimney_enabled() const { return plan_chimney_enabled_; }
  double plan_chimney_x() const { return plan_chimney_x_; }
  double plan_chimney_y() const { return plan_chimney_y_; }
  double plan_chimney_width() const { return plan_chimney_width_; }
  double plan_chimney_depth() const { return plan_chimney_depth_; }
  double plan_chimney_height() const { return plan_chimney_height_; }
  bool plan_terrace_enabled() const { return plan_terrace_enabled_; }
  QString plan_terrace_side() const { return plan_terrace_side_; }
  bool plan_terrace_railing() const { return plan_terrace_railing_; }
  int plan_terrace_steps() const { return plan_terrace_steps_; }
  bool plan_terrace_under_roof() const { return plan_terrace_under_roof_; }
  double plan_terrace_offset() const { return plan_terrace_offset_; }
  double plan_terrace_width() const { return plan_terrace_width_; }
  double plan_terrace_depth() const { return plan_terrace_depth_; }
  double plan_terrace_height() const { return plan_terrace_height_; }
  int plan_terrace_columns() const { return plan_terrace_columns_; }
  QString plan_wall_color() const { return plan_wall_color_; }
  QString plan_roof_color() const { return plan_roof_color_; }
  QString plan_panel_color() const { return plan_panel_color_; }
  QString plan_wall_finish() const { return plan_wall_finish_; }
  QString plan_assumptions() const {
    return plan_assumptions_.join(QStringLiteral("\n"));
  }
  QString plan_roof_type() const { return plan_roof_type_; }
  QString plan_accent_side() const { return plan_accent_side_; }
  QString plan_accent_finish() const { return plan_accent_finish_; }
  QString plan_accent_color() const { return plan_accent_color_; }
  QString plan_trim_color() const { return plan_trim_color_; }
  bool plan_plinth_enabled() const { return plan_plinth_enabled_; }
  double plan_plinth_height() const { return plan_plinth_height_; }
  double plan_plinth_thickness() const { return plan_plinth_thickness_; }
  QString plan_plinth_color() const { return plan_plinth_color_; }
  bool plan_gutter_enabled() const { return plan_gutter_enabled_; }
  QString view_preset() const { return view_preset_; }
  Q_INVOKABLE bool clear_plan();
  Q_INVOKABLE bool add_component(const QString& component_id,
                                  const QString& version, const QString& alias,
                                  double x, double y, double z,
                                  const QVariantMap& parameters,
                                  const QVariantMap& materials);
  Q_INVOKABLE bool remove_component(const QString& alias);
  Q_INVOKABLE bool set_component_parameter(const QString& alias,
                                           const QString& name,
                                           const QString& expression);
  Q_INVOKABLE bool set_component_material(const QString& alias,
                                          const QString& slot,
                                          const QString& material);
  Q_INVOKABLE bool set_component_transform(const QString& alias, double x,
                                            double y, double z, double rx,
                                            double ry, double rz);
  Q_INVOKABLE bool set_component_anchor(const QString& alias,
                                         const QString& anchor);
  void refresh_plan();
  // Project persistence hooks (house-plan.adoc).
  std::optional<sketchcad::HouseProject> house_project();
  void set_house_project(const std::optional<sketchcad::HouseProject>& project,
                         bool use_plan_provider = true);

  // Applies all values atomically: on a rule violation the error key is shown
  // and the last valid parameters, layout and geometry stay untouched.
  Q_INVOKABLE bool set_parameters(const QVariantMap& values);
  Q_INVOKABLE bool set_parameter(const QString& name, double value);
  Q_INVOKABLE bool set_shape(const QString& shape);
  Q_INVOKABLE bool set_active_wall(int wall);
  Q_INVOKABLE bool add_opening(double x, double y, double width, double height);
  Q_INVOKABLE bool remove_opening(int index);
  Q_INVOKABLE void clear_openings();
  Q_INVOKABLE void attach_view(QObject* view);
  Q_INVOKABLE bool render_elevation(const QString& path) const;
  Q_INVOKABLE bool render_axonometric(const QString& path) const;
  // Saves a Full HD 1920x1080 PBR + HDRI render through the optional Filament backend.
  // Returns false without touching the facade model when Filament is absent or
  // the render cannot be saved.
  Q_INVOKABLE bool render_filament(const QString& path);
  // Renders elevation/axonometric/filament into an in-memory preview and a
  // temporary PNG exposed through preview_url. The save dialog only follows
  // when the user explicitly asks to save.
  // Bounds of the displayed (Z-up) OCCT geometry: height runs along Z.
  Q_INVOKABLE QVariantMap viewer_bounds() const;
  // Layer visibility affects the OCCT view and the PNG/Filament renders;
  // counts and the facade layout stay intact. Toggling never refits the view.
  Q_INVOKABLE bool set_facade_layer_visible(const QString& id, bool visible);
  Q_INVOKABLE bool set_facade_visible(bool visible);
  Q_INVOKABLE bool set_render_size(int width, int height);
  Q_INVOKABLE bool set_render_quality(int quality);
  Q_INVOKABLE bool set_render_mode(const QString& mode);
  Q_INVOKABLE bool set_render_samples(int samples);
  Q_INVOKABLE bool set_batten_type(const QString& type);
  Q_INVOKABLE bool render_preview(const QString& kind);
  Q_INVOKABLE bool save_preview(const QString& path);
  // Writes a neutral geometry/material/camera-description JSON for an
  // external renderer (Blender/Cycles spike). Returns false with `error` when
  // the current visible layout is empty or cannot be written.
  bool export_render_scene(const QString& path, QString* error = nullptr);
  // Renders the exported scene through the external Blender photo backend.
  // Returns a data URL, or an empty string when Blender is not configured.
  // Used on the AI worker thread for photo feedback.
  QString render_photo_snapshot(const QString& scene_path) const;
  // Renders an already exported scene at explicit final quality through the
  // selected photo backend. Safe to call from a worker thread.
  QString render_photo_image(const QString& scene_path, int width, int height,
                             int samples, const QString& backend = QString()) const;
  Q_INVOKABLE bool save_reference_comparison(const QString& path);
  Q_INVOKABLE bool set_reference_photo(const QString& path);
  Q_INVOKABLE void clear_reference_photo();
  Q_INVOKABLE void clear_preview();
  // Sends a photo/text plan request to the configured OpenAI-compatible
  // provider on a worker thread. The result is validated by layout_facade
  // before it replaces the current facade.
  Q_INVOKABLE void plan_ai(const QString& goal, const QString& image_path);
  Q_INVOKABLE void cancel_ai();
  // Applies set_facade_parameters arguments directly; also the slot used by
  // the worker result and by tests.
  bool apply_ai_plan(const QString& arguments_json,
                     const QString& text = QString());
  // Applies a complete house-decl AI result after compiling it. Invalid
  // declarations leave the current house unchanged.
  bool apply_ai_declaration(const QString& declaration,
                            const QString& text = QString());

  // Deterministic front elevation without OpenGL (used by the PNG render and
  // by tests). Returns a null image when no valid layout exists.
  QImage render_elevation_image() const;
  // Deterministic 1920x1080 orthographic axonometric render of the same boxes
  // with a gradient sky, ground plane, directional light and outlines. No
  // OpenGL; a null image means there is no valid layout.
  QImage render_axonometric_image() const;

 signals:
  void changed();
  void ai_applied();

 private:
  bool apply_state(
      const sketchcad::FacadeParams& facade, const QString& shape,
      double house_width, double house_depth,
      const std::array<std::vector<sketchcad::FacadeOpening>, 4>& house_openings,
      int active_wall);
  bool replace_top_level_component(
      const QString& alias,
      const std::function<void(sketchcad::HouseComponentInstance&)>& mutate);
  void rebuild_geometry();
  void build_plan_geometry();
  void build_component_geometry();
  sketchcad::FacadeLayout plan_render_layout() const;
  std::vector<sketchcad::FacadeBox> plan_opening_boxes() const;
  std::vector<sketchcad::FacadeBox> plan_plinth_boxes() const;
  std::vector<sketchcad::FacadeBox> plan_gutter_boxes() const;
  std::vector<sketchcad::FacadeBox> plan_roof_fascia_boxes() const;
  PlanRectangle plan_roof_rectangle(const PlanRectangle& envelope) const;
  std::vector<sketchcad::FacadeBox> plan_terrace_detail_boxes() const;
  std::vector<sketchcad::FacadeBox> plan_accent_boxes() const;
  sketchcad::FacadeLayout plan_facade_layout() const;
  void publish(bool fit_all = true);
  sketchcad::FacadeLayout visible_layout() const;
  sketchcad::FacadeLayout presentation_layout(
      const sketchcad::FacadeLayout& source) const;
  QColor material_color(sketchcad::FacadeBoxKind kind) const;
  void ai_finished(quint64 generation, bool ok, const QString& error,
                   const QString& arguments_json, const QString& declaration,
                   const QString& text);
  struct AiBackup {
    bool plan_mode = false;
    sketchcad::HouseProject project;
    sketchcad::FacadeParams facade;
    QString shape;
    double house_width = 0.0;
    double house_depth = 0.0;
    std::array<std::vector<sketchcad::FacadeOpening>, 4> openings;
    int active_wall = 0;
  };
  void restore_ai_backup();
  void sync_camera_state();
  bool current_filament_camera(SketchcadFilamentCamera* camera);
  bool preset_filament_camera(SketchcadFilamentCamera* camera) const;

  sketchcad::FacadeParams params_;
  sketchcad::FacadeLayout layout_;
  QString shape_ = QStringLiteral("wall");
  double house_width_ = 6000;
  double house_depth_ = 8000;
  std::array<std::vector<sketchcad::FacadeOpening>, 4> house_openings_;
  int active_wall_ = 0;
  QString error_;
  AiSettings* ai_settings_ = nullptr;
  QThread ai_thread_;
  HouseAiWorker* ai_worker_ = nullptr;
  quint64 ai_generation_ = 0;
  bool ai_running_ = false;
  QString ai_status_;
  QString ai_error_;
  QString ai_text_;
  std::optional<AiBackup> ai_backup_;
  QString filament_error_;
  QString preview_url_;
  QString preview_error_;
  QString preview_path_;
  QImage preview_image_;
  QString reference_photo_path_;
  quint64 preview_generation_ = 0;
  std::array<bool, 8> facade_layer_visible_{true, true, true, true,
                                            true, true, true, true};
  int render_width_ = 1920;
  int render_height_ = 1080;
  int render_quality_ = 1;
  QString render_mode_ = QStringLiteral("filament");
  int render_samples_ = 1024;
  int plan_opening_cut_count_ = 0;
  QString batten_type_ = QStringLiteral("nfs");
  PlanProvider plan_provider_;
  PlanLoader plan_loader_;
  bool plan_facade_enabled_ = false;
  bool plan_roof_enabled_ = false;
  double plan_roof_height_ = 2500.0;
  double plan_roof_overhang_ = 500.0;
  bool plan_slab_enabled_ = false;
  double plan_slab_thickness_ = 300.0;
  bool plan_chimney_enabled_ = false;
  double plan_chimney_x_ = 0.0;
  double plan_chimney_y_ = 0.0;
  double plan_chimney_width_ = 500.0;
  double plan_chimney_depth_ = 500.0;
  double plan_chimney_height_ = 600.0;
  bool plan_terrace_enabled_ = false;
  QString plan_terrace_side_ = QStringLiteral("front");
  double plan_terrace_offset_ = 0.0;
  double plan_terrace_width_ = 4000.0;
  double plan_terrace_depth_ = 3000.0;
  double plan_terrace_height_ = 2800.0;
  int plan_terrace_columns_ = 4;
  bool plan_terrace_railing_ = false;
  int plan_terrace_steps_ = 0;
  bool plan_terrace_under_roof_ = false;
  QString plan_wall_color_ = QStringLiteral("#b9ad99");
  QString plan_roof_color_ = QStringLiteral("#a34d3d");
  QString plan_panel_color_ = QStringLiteral("#d9d0bd");
  QString plan_wall_finish_ = QStringLiteral("panels");
  QString plan_roof_type_ = QStringLiteral("hip");
  QString plan_accent_side_ = QStringLiteral("none");
  QString plan_accent_finish_ = QStringLiteral("stone");
  QString plan_accent_color_ = QStringLiteral("#8a8175");
  QString plan_trim_color_ = QStringLiteral("#f0ede6");
  bool plan_plinth_enabled_ = false;
  double plan_plinth_height_ = 500.0;
  double plan_plinth_thickness_ = 80.0;
  QString plan_plinth_color_ = QStringLiteral("#6f6a60");
  bool plan_gutter_enabled_ = false;
  std::map<std::string, std::string> plan_material_assignments_;
  std::optional<sketchcad::HousePhotoBrief> plan_photo_brief_;
  QString view_preset_ = QStringLiteral("iso");
  QStringList plan_assumptions_{
      QStringLiteral("Скрытые стороны и недостающие размеры восстановлены по "
                     "видимой части фото и приняты условно.")};
  struct Impl;
  std::unique_ptr<Impl> impl_;
};
