#include "cad_view.h"

#include <QFile>
#include <QFileInfo>
#include <QOpenGLFramebufferObject>
#include <QPointer>

#include <cmath>
#include <utility>

#include "sketchcad/project_io.h"
#include "sketchcad/sketch_edit.h"

namespace {
QString describe(sketchcad::ExtrusionError error) {
  using E = sketchcad::ExtrusionError;
  switch (error) {
    case E::kInvalidHeight: return QObject::tr("Высота должна быть больше 0,00001 и не больше 1000000 мм.");
    case E::kUnsatisfiedConstraints: return QObject::tr("Геометрия эскиза не соответствует заданным размерам или связям. Исправьте эскиз перед выдавливанием.");
    case E::kInvalidProfile: return QObject::tr("Нужен один замкнутый контур без пересечений.");
    case E::kInvalidTaper: return QObject::tr("Сужение должно быть больше 0 и не больше 100.");
    case E::kMultipleProfiles: return QObject::tr("Пока поддерживается один внешний контур с отверстиями.");
    case E::kKernelFailure: return QObject::tr("OCCT не смог построить тело.");
    case E::kInvalidSolid: return QObject::tr("Полученное тело не прошло проверку геометрии.");
  }
  return {};
}
}  // namespace

CadView::CadView(QQuickItem* parent) : QQuickFramebufferObject(parent) {
  setMirrorVertically(true);
  sketchcad::Sketch demo;
  const auto rectangle = demo.create_rectangle({0, 0}, 50, 20);
  if (rectangle) sketchcad::fillet(demo, rectangle->points[0], 3);
  const auto center = demo.create_point({25, 10});
  if (center) demo.create_circle(*center, 4);
  const auto failure = part_.update(demo, 10);
  if (failure) error_ = describe(*failure);
  source_title_ = tr("Пример: пластина с отверстием");
}

bool CadView::extrude_height(double height) {
  if (!part_.source()) return false;
  if (const auto failure = part_.update(*part_.source(), height)) {
    error_ = describe(*failure);
    emit changed();
    return false;
  }
  error_.clear();
  ++revision_;
  update();
  emit changed();
  return true;
}

bool CadView::load_sketch(const QUrl& url) {
  QFile file(url.toLocalFile());
  if (!url.isLocalFile() || !file.open(QIODevice::ReadOnly) ||
      file.size() > qint64(sketchcad::kProjectMaxBytes)) {
    error_ = tr("Не удалось прочитать локальный файл эскиза.");
    emit changed();
    return false;
  }
  const QByteArray bytes = file.read(sketchcad::kProjectMaxBytes + 1);
  const auto decoded = sketchcad::decode_project(
      std::string_view(bytes.constData(), bytes.size()));
  const auto* project = std::get_if<sketchcad::ProjectData>(&decoded);
  if (!project) {
    error_ = tr("Файл эскиза повреждён или имеет неподдерживаемую версию.");
    emit changed();
    return false;
  }
  if (const auto failure = part_.update(project->sketch, height_mm())) {
    error_ = describe(*failure);
    emit changed();
    return false;
  }
  source_title_ = QFileInfo(url.toLocalFile()).fileName();
  error_.clear();
  ++revision_;
  fit_all();
  emit changed();
  return true;
}

void CadView::set_dark_theme(bool dark) {
  if (dark_ == dark) return;
  dark_ = dark;
  background_dirty_ = true;
  update();
  emit changed();
}

void CadView::set_grid_step(double step) {
  // Finite parameter validation; the grid is a reference, not a snap input.
  if (!std::isfinite(step) || step <= 0 || step > 1e5 ||
      step == grid_step_) return;
  grid_step_ = step;
  grid_dirty_ = true;
  update();
  emit changed();
}

bool CadView::set_standard_view(const QString& name) {
  CommandKind kind;
  if (name == QStringLiteral("top")) kind = CommandKind::kViewTop;
  else if (name == QStringLiteral("front")) kind = CommandKind::kViewFront;
  else if (name == QStringLiteral("left")) kind = CommandKind::kViewLeft;
  else if (name == QStringLiteral("right")) kind = CommandKind::kViewRight;
  else if (name == QStringLiteral("iso")) kind = CommandKind::kViewIso;
  else if (name == QStringLiteral("iso_left")) kind = CommandKind::kViewIsoLeft;
  else if (name == QStringLiteral("photo_left"))
    kind = CommandKind::kViewIsoLeft;
  else if (name == QStringLiteral("photo_front"))
    kind = CommandKind::kViewFront;
  else if (name == QStringLiteral("backzup")) kind = CommandKind::kViewBackZUp;
  else if (name == QStringLiteral("bottom")) kind = CommandKind::kViewBottom;
  else if (name == QStringLiteral("frontz")) kind = CommandKind::kViewFrontZ;
  else if (name == QStringLiteral("backz")) kind = CommandKind::kViewBackZ;
  else if (name == QStringLiteral("back")) kind = CommandKind::kViewBackY;
  else if (name == QStringLiteral("lefty")) kind = CommandKind::kViewLeftYUp;
  else if (name == QStringLiteral("righty")) kind = CommandKind::kViewRightYUp;
  else if (name == QStringLiteral("isoy")) kind = CommandKind::kViewIsoYUp;
  else return false;
  standard_view_ =
      name == QStringLiteral("photo_left")
          ? QStringLiteral("iso_left")
          : (name == QStringLiteral("photo_front") ? QStringLiteral("front")
                                                    : name);
  emit changed();
  command(kind);
  return true;
}

void CadView::command(CommandKind kind, double x, double y) {
  if (!std::isfinite(x) || !std::isfinite(y)) return;
  commands_.push_back({kind, x, y});
  update();
}
void CadView::fit_all() { command(CommandKind::kFit); }
void CadView::set_perspective(bool enabled) {
  if (perspective_ == enabled) return;
  perspective_ = enabled;
  Command cmd{CommandKind::kPerspective};
  cmd.perspective = enabled;
  commands_.push_back(cmd);
  update();
  emit changed();
}

void CadView::start_orbit(double x, double y) {
  if (!standard_view_.isEmpty()) {
    standard_view_.clear();
    emit changed();
  }
  command(CommandKind::kStartOrbit, x, y);
}
void CadView::orbit(double x, double y) {
  if (!standard_view_.isEmpty()) {
    standard_view_.clear();
    emit changed();
  }
  command(CommandKind::kOrbit, x, y);
}
void CadView::pan(double dx, double dy) { command(CommandKind::kPan, dx, dy); }
void CadView::zoom(double factor) {
  if (factor > 0 && factor >= .1 && factor <= 10) command(CommandKind::kZoom, factor);
}

bool CadView::pick_edge(double x, double y) {
  if (!std::isfinite(x) || !std::isfinite(y)) return false;
  command(CommandKind::kPick, x, y);
  return true;
}

bool CadView::pick_face(double x, double y) {
  if (!std::isfinite(x) || !std::isfinite(y)) return false;
  command(CommandKind::kPickFace, x, y);
  return true;
}

void CadView::clear_face_highlight() {
  command(CommandKind::kClearFaceHighlight);
}

bool CadView::pick_assembly_reference(double x, double y, int mode) {
  if (!std::isfinite(x) || !std::isfinite(y) || mode < 0 || mode > 3)
    return false;
  Command command_value{CommandKind::kPickAssemblyReference, x, y};
  command_value.reference_mode = mode;
  commands_.push_back(command_value);
  update();
  return true;
}

bool CadView::pick_edge_at_reference(const QVariantList& reference) {
  if (reference.size() != 6) return false;
  sketchcad::EdgeReference values;
  for (int i = 0; i < 6; ++i) {
    bool ok = false;
    values[i] = reference[i].toDouble(&ok);
    if (!ok || !std::isfinite(values[i])) return false;
  }
  commands_.push_back({CommandKind::kPickReference, 0, 0, values});
  update();
  return true;
}

void CadView::set_selected_edges(
    const std::vector<sketchcad::EdgeReference>& edges) {
  if (selected_edges_ == edges) return;
  selected_edges_ = edges;
  ++selection_revision_;
  update();
}

void CadView::report_edge_pick(bool detected,
                               std::optional<sketchcad::EdgeReference> reference) {
  if (!detected) {
    emit edge_pick_missed();
    return;
  }
  if (!reference) {
    emit edge_pick_unsupported();
    return;
  }
  const auto& edge = *reference;
  emit edge_picked(QVariantList{edge[0], edge[1], edge[2],
                                edge[3], edge[4], edge[5]});
}

void CadView::report_face_pick(
    bool detected, const std::optional<std::array<double, 9>>& plane) {
  if (!detected) {
    emit face_pick_missed();
    return;
  }
  if (!plane) {
    emit face_pick_unsupported();
    return;
  }
  emit face_picked(QVariantList{(*plane)[0], (*plane)[1], (*plane)[2],
                                (*plane)[3], (*plane)[4], (*plane)[5],
                                (*plane)[6], (*plane)[7], (*plane)[8]});
}

void CadView::report_assembly_reference_pick(
    bool detected, std::optional<CadReferencePick> reference) {
  if (!detected) {
    emit assembly_reference_pick_missed();
    return;
  }
  if (!reference) {
    emit assembly_reference_pick_unsupported();
    return;
  }
  QString kind;
  switch (reference->kind) {
    case 0: kind = QStringLiteral("point"); break;
    case 1: kind = QStringLiteral("axis"); break;
    case 2: kind = QStringLiteral("plane"); break;
    default: kind = QString();
  }
  emit assembly_reference_picked(
      QVariantList{kind, reference->point[0], reference->point[1],
                   reference->point[2], reference->direction[0],
                   reference->direction[1], reference->direction[2]});
}

void CadView::report_render(const QString& error) {
  if (render_error_ != error) {
    render_error_ = error;
    emit changed();
  }
  if (error.isEmpty()) {
    ++rendered_frames_;
    emit frame_rendered();
  }
}

void CadView::report_camera_state(const CadCameraState& state) {
  camera_state_ = state;
  QVariantMap map;
  map.insert(QStringLiteral("valid"), state.valid);
  map.insert(QStringLiteral("eye"),
             QVariantList{state.eye[0], state.eye[1], state.eye[2]});
  map.insert(QStringLiteral("center"),
             QVariantList{state.center[0], state.center[1], state.center[2]});
  map.insert(QStringLiteral("up"),
             QVariantList{state.up[0], state.up[1], state.up[2]});
  map.insert(QStringLiteral("orthographic"), state.orthographic);
  map.insert(QStringLiteral("fovY"), state.fov_y);
  map.insert(QStringLiteral("orthoHeight"), state.ortho_height);
  map.insert(QStringLiteral("aspect"), state.aspect);
  map.insert(QStringLiteral("near"), state.near_plane);
  map.insert(QStringLiteral("far"), state.far_plane);
  map.insert(QStringLiteral("background"),
             QVariantList{state.background[0], state.background[1],
                          state.background[2]});
  camera_state_map_ = map;
  emit changed();
}

void CadView::show_shape(const TopoDS_Shape& shape) {
  external_shape_ = shape;
  external_components_.clear();
  ++revision_;
  update();
}

void CadView::show_colored_shape(const TopoDS_Shape& shape,
                                 std::vector<CadColoredShape> components) {
  external_shape_ = shape;
  external_components_ = std::move(components);
  ++revision_;
  update();
}
