#include "house/house_controller.h"

#include <QColor>
#include <QPainter>
#include <QPointer>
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

#include "cad_colored_shape.h"
#include "cad_view.h"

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
}

HouseController::~HouseController() = default;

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
