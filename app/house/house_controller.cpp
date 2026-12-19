#include "house/house_controller.h"

#include <QColor>
#include <QLinearGradient>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QPolygonF>
#include <QUrl>
#include <QVariant>

#include <TopoDS_Compound.hxx>
#include <TopoDS_Shape.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

#include "ai_key.h"
#include "ai_settings.h"
#include "cad_colored_shape.h"
#include "cad_view.h"
#include "house/house_ai_worker.h"
#include "sketchcad/house_plan.h"

namespace {

constexpr const char* kWallColor = "#9aa5b1";
constexpr const char* kBattenColor = "#b98a4f";
constexpr const char* kFramingColor = "#a97b43";
constexpr const char* kPanelColor = "#d9d0bd";
constexpr const char* kCornerColor = "#ece7dd";
constexpr const char* kJProfileColor = "#f4f4f4";
constexpr const char* kDripCapColor = "#59606b";
constexpr const char* kBackgroundColor = "#f0f2f5";

QColor material_color(sketchcad::FacadeBoxKind kind) {
  switch (kind) {
    case sketchcad::FacadeBoxKind::kWall:
      return QColor(QString::fromLatin1(kWallColor));
    case sketchcad::FacadeBoxKind::kBatten:
      return QColor(QString::fromLatin1(kBattenColor));
    case sketchcad::FacadeBoxKind::kFraming:
      return QColor(QString::fromLatin1(kFramingColor));
    case sketchcad::FacadeBoxKind::kPanel:
      return QColor(QString::fromLatin1(kPanelColor));
    case sketchcad::FacadeBoxKind::kCorner:
      return QColor(QString::fromLatin1(kCornerColor));
    case sketchcad::FacadeBoxKind::kJProfile:
      return QColor(QString::fromLatin1(kJProfileColor));
    case sketchcad::FacadeBoxKind::kDripCap:
      return QColor(QString::fromLatin1(kDripCapColor));
  }
  return Qt::gray;
}

bool assign_parameter(sketchcad::FacadeParams& params, const QString& name,
                      double value) {
  if (name == QStringLiteral("wall_width")) params.wall_width = value;
  else if (name == QStringLiteral("wall_height")) params.wall_height = value;
  else if (name == QStringLiteral("wall_thickness")) params.wall_thickness = value;
  else if (name == QStringLiteral("batten_width")) params.batten_width = value;
  else if (name == QStringLiteral("batten_depth")) params.batten_depth = value;
  else if (name == QStringLiteral("max_batten_step")) params.max_batten_step = value;
  else if (name == QStringLiteral("bottom_gap")) params.bottom_gap = value;
  else if (name == QStringLiteral("vent_gap")) params.vent_gap = value;
  else if (name == QStringLiteral("panel_length")) params.panel_length = value;
  else if (name == QStringLiteral("panel_height")) params.panel_height = value;
  else if (name == QStringLiteral("panel_thickness")) params.panel_thickness = value;
  else if (name == QStringLiteral("row_offset")) params.row_offset = value;
  else if (name == QStringLiteral("corner_width")) params.corner_width = value;
  else if (name == QStringLiteral("corner_thickness")) params.corner_thickness = value;
  else if (name == QStringLiteral("expansion_gap")) params.expansion_gap = value;
  else if (name == QStringLiteral("j_profile_size")) params.j_profile_size = value;
  else if (name == QStringLiteral("j_profile_thickness"))
    params.j_profile_thickness = value;
  else if (name == QStringLiteral("drip_cap_depth")) params.drip_cap_depth = value;
  else if (name == QStringLiteral("drip_cap_height")) params.drip_cap_height = value;
  else if (name == QStringLiteral("framing_width")) params.framing_width = value;
  else return false;
  return true;
}

struct RenderVec {
  double x = 0;
  double y = 0;
  double z = 0;
};

double dot(const RenderVec& a, const RenderVec& b) {
  return a.x * b.x + a.y * b.y + a.z * b.z;
}

RenderVec cross(const RenderVec& a, const RenderVec& b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
          a.x * b.y - a.y * b.x};
}

RenderVec normalized(const RenderVec& v) {
  const double length = std::sqrt(dot(v, v));
  if (length <= 1e-12) return v;
  return {v.x / length, v.y / length, v.z / length};
}

QColor shaded(const QColor& color, double factor) {
  return QColor::fromRgbF(
      std::clamp(color.redF() * factor, 0.0, 1.0),
      std::clamp(color.greenF() * factor, 0.0, 1.0),
      std::clamp(color.blueF() * factor, 0.0, 1.0));
}

struct RenderFace {
  std::vector<RenderVec> points;
  RenderVec normal;
  double depth = 0;
  int layer = 0;
  QColor color;
};

// The facade is layered: wall, battens/framing, panels, corners/J-profile,
// drip cap. Ordinary painter depth sorting by face centre fails for a large
// wall face spanning the whole facade, so the material layer is the primary
// order and depth only refines inside one layer.
int render_layer(sketchcad::FacadeBoxKind kind) {
  switch (kind) {
    case sketchcad::FacadeBoxKind::kWall:
      return 0;
    case sketchcad::FacadeBoxKind::kBatten:
    case sketchcad::FacadeBoxKind::kFraming:
      return 1;
    case sketchcad::FacadeBoxKind::kPanel:
      return 2;
    case sketchcad::FacadeBoxKind::kCorner:
    case sketchcad::FacadeBoxKind::kJProfile:
      return 3;
    case sketchcad::FacadeBoxKind::kDripCap:
      return 4;
  }
  return 0;
}

}  // namespace

struct HouseController::Impl {
  QPointer<CadView> view;
  TopoDS_Shape overall;
  std::vector<CadColoredShape> components;
  bool geometry_ready = false;
};

HouseController::HouseController(QObject* parent)
    : QObject(parent), impl_(std::make_unique<Impl>()) {
  layout_ = sketchcad::layout_facade(params_);
  if (!layout_.error.empty()) {
    error_ = QString::fromStdString(layout_.error);
  } else {
    rebuild_geometry();
  }
  ai_worker_ = new HouseAiWorker();
  ai_worker_->moveToThread(&ai_thread_);
  connect(&ai_thread_, &QThread::finished, ai_worker_, &QObject::deleteLater);
  connect(ai_worker_, &HouseAiWorker::finished, this,
          &HouseController::ai_finished, Qt::QueuedConnection);
  ai_thread_.start();
}

HouseController::~HouseController() {
  ai_thread_.quit();
  ai_thread_.wait();
}

QVariantMap HouseController::parameters() const {
  QVariantMap map;
  map.insert(QStringLiteral("wall_width"), params_.wall_width);
  map.insert(QStringLiteral("wall_height"), params_.wall_height);
  map.insert(QStringLiteral("wall_thickness"), params_.wall_thickness);
  map.insert(QStringLiteral("batten_width"), params_.batten_width);
  map.insert(QStringLiteral("batten_depth"), params_.batten_depth);
  map.insert(QStringLiteral("max_batten_step"), params_.max_batten_step);
  map.insert(QStringLiteral("bottom_gap"), params_.bottom_gap);
  map.insert(QStringLiteral("vent_gap"), params_.vent_gap);
  map.insert(QStringLiteral("panel_length"), params_.panel_length);
  map.insert(QStringLiteral("panel_height"), params_.panel_height);
  map.insert(QStringLiteral("panel_thickness"), params_.panel_thickness);
  map.insert(QStringLiteral("row_offset"), params_.row_offset);
  map.insert(QStringLiteral("corner_width"), params_.corner_width);
  map.insert(QStringLiteral("corner_thickness"), params_.corner_thickness);
  map.insert(QStringLiteral("expansion_gap"), params_.expansion_gap);
  map.insert(QStringLiteral("j_profile_size"), params_.j_profile_size);
  map.insert(QStringLiteral("j_profile_thickness"), params_.j_profile_thickness);
  map.insert(QStringLiteral("drip_cap_depth"), params_.drip_cap_depth);
  map.insert(QStringLiteral("drip_cap_height"), params_.drip_cap_height);
  map.insert(QStringLiteral("framing_width"), params_.framing_width);
  return map;
}

QVariantList HouseController::openings() const {
  QVariantList list;
  for (const sketchcad::FacadeOpening& opening : params_.openings) {
    QVariantMap map;
    map.insert(QStringLiteral("x"), opening.x);
    map.insert(QStringLiteral("y"), opening.y);
    map.insert(QStringLiteral("width"), opening.width);
    map.insert(QStringLiteral("height"), opening.height);
    list.push_back(map);
  }
  return list;
}

bool HouseController::geometry_ready() const { return impl_->geometry_ready; }

int HouseController::component_count() const {
  return static_cast<int>(impl_->components.size());
}

QString HouseController::summary() const {
  return QStringLiteral("Брусьев: %1 · шаг %2 мм · рама: %3 · рядов: %4 · панелей: %5")
      .arg(layout_.batten_count)
      .arg(QString::number(layout_.step, 'g', 6))
      .arg(layout_.framing_count)
      .arg(layout_.row_count)
      .arg(layout_.panel_count);
}

bool HouseController::set_parameter(const QString& name, double value) {
  sketchcad::FacadeParams next = params_;
  if (!assign_parameter(next, name, value)) {
    error_ = QStringLiteral("unknown_parameter");
    emit changed();
    return false;
  }
  return apply(next);
}

bool HouseController::set_parameters(const QVariantMap& values) {
  sketchcad::FacadeParams next = params_;
  for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
    bool ok = false;
    const double value = it.value().toDouble(&ok);
    if (!ok) {
      error_ = QStringLiteral("invalid_number");
      emit changed();
      return false;
    }
    if (!assign_parameter(next, it.key(), value)) {
      error_ = QStringLiteral("unknown_parameter");
      emit changed();
      return false;
    }
  }
  return apply(next);
}

bool HouseController::add_opening(double x, double y, double width,
                                  double height) {
  sketchcad::FacadeParams next = params_;
  sketchcad::FacadeOpening opening;
  opening.x = x;
  opening.y = y;
  opening.width = width;
  opening.height = height;
  next.openings.push_back(opening);
  return apply(next);
}

bool HouseController::remove_opening(int index) {
  if (index < 0 || index >= static_cast<int>(params_.openings.size())) {
    error_ = QStringLiteral("opening_index_invalid");
    emit changed();
    return false;
  }
  sketchcad::FacadeParams next = params_;
  next.openings.erase(next.openings.begin() + index);
  return apply(next);
}

void HouseController::clear_openings() {
  sketchcad::FacadeParams next = params_;
  next.openings.clear();
  apply(next);
}

bool HouseController::apply(const sketchcad::FacadeParams& next) {
  sketchcad::FacadeLayout layout = sketchcad::layout_facade(next);
  if (!layout.error.empty()) {
    error_ = QString::fromStdString(layout.error);
    emit changed();
    return false;
  }
  params_ = next;
  layout_ = std::move(layout);
  error_.clear();
  rebuild_geometry();
  publish();
  emit changed();
  return true;
}

void HouseController::rebuild_geometry() {
  impl_->overall = TopoDS_Shape();
  impl_->components.clear();
  impl_->geometry_ready = false;
  BRep_Builder builder;
  TopoDS_Compound overall;
  builder.MakeCompound(overall);
  bool has_box = false;
  const std::array<sketchcad::FacadeBoxKind, 7> kinds{
      sketchcad::FacadeBoxKind::kWall,
      sketchcad::FacadeBoxKind::kBatten,
      sketchcad::FacadeBoxKind::kFraming,
      sketchcad::FacadeBoxKind::kPanel,
      sketchcad::FacadeBoxKind::kCorner,
      sketchcad::FacadeBoxKind::kJProfile,
      sketchcad::FacadeBoxKind::kDripCap,
  };
  for (const sketchcad::FacadeBoxKind kind : kinds) {
    std::vector<const sketchcad::FacadeBox*> boxes;
    for (const sketchcad::FacadeBox& box : layout_.boxes)
      if (box.kind == kind) boxes.push_back(&box);
    if (boxes.empty()) continue;
    TopoDS_Compound component;
    builder.MakeCompound(component);
    for (const sketchcad::FacadeBox* box : boxes) {
      BRepPrimAPI_MakeBox primitive(
          gp_Pnt(box->x0, box->y0, box->z0), box->x1 - box->x0,
          box->y1 - box->y0, box->z1 - box->z0);
      builder.Add(component, primitive.Shape());
      has_box = true;
    }
    impl_->components.push_back(CadColoredShape{component, material_color(kind)});
    builder.Add(overall, component);
  }
  if (has_box) {
    impl_->overall = overall;
    impl_->geometry_ready = true;
  }
}

void HouseController::attach_view(QObject* view) {
  impl_->view = qobject_cast<CadView*>(view);
  publish();
}

void HouseController::publish() {
  if (!impl_->view || !impl_->geometry_ready) return;
  impl_->view->show_colored_shape(impl_->overall, impl_->components);
  impl_->view->fit_all();
}

void HouseController::plan_ai(const QString& goal, const QString& image_path) {
  if (ai_running_) return;
  QString key = ai_settings_ ? ai_settings_->api_key() : QString();
  if (key.isEmpty() && ai_settings_) key = load_ai_key();
  if (key.isEmpty()) {
    ai_error_ = QStringLiteral(
        "AI key is not configured. Open settings to enter the key.");
    ai_status_ = QStringLiteral("Ключ не настроен");
    ai_text_.clear();
    emit changed();
    return;
  }
  const QString base_url =
      ai_settings_ && !ai_settings_->base_url().isEmpty()
          ? ai_settings_->base_url()
          : default_ai_base_url();
  const QString model = ai_settings_ && !ai_settings_->model().isEmpty()
                            ? ai_settings_->model()
                            : default_ai_model();
  ai_generation_++;
  ai_running_ = true;
  ai_error_.clear();
  ai_text_.clear();
  ai_status_ = QStringLiteral("Анализирую фото…");
  emit changed();
  QMetaObject::invokeMethod(
      ai_worker_, "run", Qt::QueuedConnection, Q_ARG(QString, goal),
      Q_ARG(QString, image_path), Q_ARG(quint64, ai_generation_),
      Q_ARG(QString, base_url), Q_ARG(QString, model), Q_ARG(QString, key));
}

void HouseController::cancel_ai() {
  if (!ai_running_) return;
  ai_generation_++;
  ai_running_ = false;
  ai_status_ = QStringLiteral("AI отменён");
  emit changed();
}

void HouseController::ai_finished(quint64 generation, bool ok,
                                  const QString& error,
                                  const QString& arguments_json,
                                  const QString& text) {
  if (generation != ai_generation_) return;
  ai_running_ = false;
  ai_text_ = text;
  if (!ok) {
    ai_error_ = error;
    ai_status_ = QStringLiteral("AI не смог предложить параметры");
    emit changed();
    return;
  }
  apply_ai_plan(arguments_json, text);
}

bool HouseController::apply_ai_plan(const QString& arguments_json,
                                    const QString& text) {
  ai_text_ = text;
  const sketchcad::HousePlanParse parsed =
      sketchcad::parse_house_plan(arguments_json.toStdString());
  if (!parsed.ok) {
    ai_error_ = QString::fromStdString(parsed.error);
    ai_status_ = QStringLiteral("AI вернул некорректные параметры");
    emit changed();
    return false;
  }
  ai_error_.clear();
  if (!apply(parsed.params)) {
    ai_error_ = error_;
    ai_status_ = QStringLiteral("AI предложил параметры, но проверка не пройдена");
    emit changed();
    return false;
  }
  ai_status_ = QStringLiteral("Параметры фасада обновлены по AI");
  emit ai_applied();
  emit changed();
  return true;
}

QImage HouseController::render_axonometric_image() const {
  if (layout_.boxes.empty() || params_.wall_width <= 0) return {};
  const int width = 1600;
  const int height = 900;
  const int margin = 70;
  const double azimuth = 35.0 * 3.14159265358979323846 / 180.0;
  const double elevation = 20.0 * 3.14159265358979323846 / 180.0;
  const RenderVec view = normalized(
      {std::sin(azimuth) * std::cos(elevation), std::sin(elevation),
       std::cos(azimuth) * std::cos(elevation)});
  const RenderVec right = normalized(cross({0, 1, 0}, view));
  const RenderVec up = normalized(cross(view, right));
  const double panel_front = params_.vent_gap + params_.panel_thickness;
  const std::array<RenderVec, 4> ground{
      RenderVec{-1000, 0, -params_.wall_thickness - 600},
      RenderVec{params_.wall_width + 1000, 0, -params_.wall_thickness - 600},
      RenderVec{params_.wall_width + 1000, 0,
                panel_front + params_.drip_cap_depth + 1000},
      RenderVec{-1000, 0, panel_front + params_.drip_cap_depth + 1000},
  };

  // Fit all box corners and the ground into the image.
  double min_x = 0, max_x = 0, min_y = 0, max_y = 0;
  bool first = true;
  auto include = [&](const RenderVec& point) {
    const double x = dot(point, right);
    const double y = dot(point, up);
    if (first) {
      min_x = max_x = x;
      min_y = max_y = y;
      first = false;
      return;
    }
    min_x = std::min(min_x, x);
    max_x = std::max(max_x, x);
    min_y = std::min(min_y, y);
    max_y = std::max(max_y, y);
  };
  for (const RenderVec& point : ground) include(point);
  for (const sketchcad::FacadeBox& box : layout_.boxes) {
    for (double x : {box.x0, box.x1})
      for (double y : {box.y0, box.y1})
        for (double z : {box.z0, box.z1}) include({x, y, z});
  }
  const double span_x = max_x - min_x;
  const double span_y = max_y - min_y;
  if (span_x <= 1e-9 || span_y <= 1e-9) return {};
  const double scale = std::min((width - 2 * margin) / span_x,
                                (height - 2 * margin) / span_y);
  auto project = [&](const RenderVec& point) {
    const double x = dot(point, right);
    const double y = dot(point, up);
    return QPointF(margin + (x - min_x) * scale,
                   height - margin - (y - min_y) * scale);
  };

  QImage image(width, height, QImage::Format_RGB32);
  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing, true);
  QLinearGradient gradient(0, 0, 0, height);
  gradient.setColorAt(0.0, QColor(QStringLiteral("#d6e5f5")));
  gradient.setColorAt(0.65, QColor(QStringLiteral("#eef4fa")));
  gradient.setColorAt(1.0, QColor(QStringLiteral("#f8fafc")));
  painter.fillRect(image.rect(), gradient);

  QPolygonF ground_polygon;
  for (const RenderVec& point : ground) ground_polygon << project(point);
  painter.setPen(Qt::NoPen);
  painter.setBrush(QColor(QStringLiteral("#c8d1db")));
  painter.drawPolygon(ground_polygon);

  std::vector<RenderFace> faces;
  for (const sketchcad::FacadeBox& box : layout_.boxes) {
    const double x0 = box.x0, x1 = box.x1;
    const double y0 = box.y0, y1 = box.y1;
    const double z0 = box.z0, z1 = box.z1;
    const QColor color = material_color(box.kind);
    auto add_face = [&](std::array<RenderVec, 4> points,
                        const RenderVec& normal) {
      if (dot(normal, view) <= 1e-9) return;
      RenderFace face;
      face.points.assign(points.begin(), points.end());
      face.normal = normal;
      face.color = color;
      face.layer = render_layer(box.kind);
      RenderVec center;
      for (const RenderVec& point : points) {
        center.x += point.x / 4.0;
        center.y += point.y / 4.0;
        center.z += point.z / 4.0;
      }
      face.depth = dot(center, view);
      faces.push_back(std::move(face));
    };
    // Front (+Z), back (-Z), right (+X), left (-X), top (+Y), bottom (-Y).
    add_face({RenderVec{x0, y0, z1}, RenderVec{x1, y0, z1},
              RenderVec{x1, y1, z1}, RenderVec{x0, y1, z1}},
             {0, 0, 1});
    add_face({RenderVec{x1, y0, z0}, RenderVec{x0, y0, z0},
              RenderVec{x0, y1, z0}, RenderVec{x1, y1, z0}},
             {0, 0, -1});
    add_face({RenderVec{x1, y0, z0}, RenderVec{x1, y0, z1},
              RenderVec{x1, y1, z1}, RenderVec{x1, y1, z0}},
             {1, 0, 0});
    add_face({RenderVec{x0, y0, z1}, RenderVec{x0, y0, z0},
              RenderVec{x0, y1, z0}, RenderVec{x0, y1, z1}},
             {-1, 0, 0});
    add_face({RenderVec{x0, y1, z0}, RenderVec{x1, y1, z0},
              RenderVec{x1, y1, z1}, RenderVec{x0, y1, z1}},
             {0, 1, 0});
    add_face({RenderVec{x0, y0, z1}, RenderVec{x1, y0, z1},
              RenderVec{x1, y0, z0}, RenderVec{x0, y0, z0}},
             {0, -1, 0});
  }
  std::sort(faces.begin(), faces.end(),
            [](const RenderFace& a, const RenderFace& b) {
              if (a.layer != b.layer) return a.layer < b.layer;
              return a.depth < b.depth;
            });
  const RenderVec light = normalized({0.35, 1.0, 0.75});
  for (const RenderFace& face : faces) {
    const double lit = std::max(0.0, dot(face.normal, light));
    const double factor = 0.60 + 0.40 * lit;
    QPolygonF polygon;
    for (const RenderVec& point : face.points) polygon << project(point);
    painter.setBrush(shaded(face.color, factor));
    painter.setPen(QPen(shaded(face.color, factor * 0.78), 1.0));
    painter.drawPolygon(polygon);
  }
  painter.end();
  return image;
}

bool HouseController::render_axonometric(const QString& path) const {
  QString file = path;
  const QUrl url(path);
  if (url.isLocalFile()) file = url.toLocalFile();
  const QImage image = render_axonometric_image();
  if (image.isNull()) return false;
  return image.save(file, "PNG");
}

QImage HouseController::render_elevation_image() const {
  if (layout_.boxes.empty() || params_.wall_width <= 0) return {};
  const int width = 1200;
  const int margin = 40;
  const double content_width = width - 2 * margin;
  const double scale = content_width / params_.wall_width;
  const int content_height =
      static_cast<int>(std::lround(params_.wall_height * scale));
  const int height = content_height + 2 * margin;
  QImage image(width, height, QImage::Format_RGB32);
  image.fill(QColor(QString::fromLatin1(kBackgroundColor)));
  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing, false);
  for (const sketchcad::FacadeBox& box : layout_.boxes) {
    const QRectF rect(margin + box.x0 * scale,
                      margin + content_height - box.y1 * scale,
                      (box.x1 - box.x0) * scale, (box.y1 - box.y0) * scale);
    painter.fillRect(rect, material_color(box.kind));
    // Visible seams make the elevation read as rows of panels, corners and
    // trim instead of one flat beige rectangle.
    QColor border = QColor(QStringLiteral("#b9ae99"));
    if (box.kind == sketchcad::FacadeBoxKind::kWall)
      border = QColor(QStringLiteral("#7a8591"));
    else if (box.kind == sketchcad::FacadeBoxKind::kCorner ||
             box.kind == sketchcad::FacadeBoxKind::kJProfile)
      border = QColor(QStringLiteral("#cfc8bb"));
    else if (box.kind == sketchcad::FacadeBoxKind::kDripCap)
      border = QColor(QStringLiteral("#444b55"));
    else if (box.kind == sketchcad::FacadeBoxKind::kBatten ||
             box.kind == sketchcad::FacadeBoxKind::kFraming)
      border = QColor(QStringLiteral("#8f6a38"));
    painter.setPen(border);
    painter.drawRect(rect);
  }
  painter.end();
  return image;
}

bool HouseController::render_elevation(const QString& path) const {
  QString file = path;
  const QUrl url(path);
  if (url.isLocalFile()) file = url.toLocalFile();
  const QImage image = render_elevation_image();
  if (image.isNull()) return false;
  return image.save(file, "PNG");
}
