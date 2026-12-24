#include "house/house_ai_plan.h"

#include <QBuffer>
#include <QColor>
#include <QFont>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPen>
#include <QPolygonF>

#include "house/house_ai_reference.h"
#include "sketchcad/house_plan.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace sketchcad::house_ai {
namespace {

struct Segment {
  double x0 = 0.0;
  double y0 = 0.0;
  double x1 = 0.0;
  double y1 = 0.0;
};

const QStringList& plan_keys() {
  static const QStringList keys{
      QStringLiteral("wall_width"),   QStringLiteral("wall_height"),
      QStringLiteral("wall_thickness"), QStringLiteral("house_depth"),
      QStringLiteral("floor_count"),  QStringLiteral("floors"),
      QStringLiteral("roof_type"),    QStringLiteral("roof_height"),
      QStringLiteral("roof_overhang"), QStringLiteral("assumptions")};
  return keys;
}

void add_rectangle(std::vector<Segment>& walls, double width, double depth) {
  walls.push_back({0.0, 0.0, width, 0.0});
  walls.push_back({width, 0.0, width, depth});
  walls.push_back({width, depth, 0.0, depth});
  walls.push_back({0.0, depth, 0.0, 0.0});
}

}  // namespace

QJsonObject plan_only_json(const QJsonObject& arguments) {
  QJsonObject plan;
  for (const QString& key : plan_keys()) {
    if (arguments.contains(key)) plan.insert(key, arguments.value(key));
  }
  return plan;
}

QJsonObject house_script_object_tool() {
  QJsonObject properties;
  properties.insert(QStringLiteral("script"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                {QStringLiteral("description"),
                                 QStringLiteral("OpenSCAD-subset script; all produced solids become one object")}});
  properties.insert(
      QStringLiteral("placement"),
      QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                  {QStringLiteral("enum"),
                   QJsonArray{QStringLiteral("floor"), QStringLiteral("wall")}},
                  {QStringLiteral("description"),
                   QStringLiteral("floor/site object or object mounted on a wall")}});
  properties.insert(QStringLiteral("wall"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                {QStringLiteral("description"),
                                 QStringLiteral("wall index for placement=wall")}});
  properties.insert(QStringLiteral("offset"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("number")}});
  for (const QString& key : {QStringLiteral("x"), QStringLiteral("y"),
                             QStringLiteral("width"), QStringLiteral("depth"),
                             QStringLiteral("height"), QStringLiteral("sill")}) {
    properties.insert(key,
                      QJsonObject{{QStringLiteral("type"), QStringLiteral("number")}});
  }
  properties.insert(QStringLiteral("label"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}});
  QJsonObject parameters;
  parameters.insert(QStringLiteral("type"), QStringLiteral("object"));
  parameters.insert(QStringLiteral("properties"), properties);
  parameters.insert(
      QStringLiteral("required"),
      QJsonArray{QStringLiteral("script"), QStringLiteral("width"),
                 QStringLiteral("height")});
  parameters.insert(QStringLiteral("additionalProperties"), false);
  return QJsonObject{
      {QStringLiteral("name"), QString::fromLatin1(kHouseScriptObjectTool)},
      {QStringLiteral("parameters"), parameters}};
}

QJsonObject house_declaration_tool() {
  QJsonObject properties;
  properties.insert(
      QStringLiteral("declaration"),
      QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                  {QStringLiteral("description"),
                   QStringLiteral("Complete house-decl text; replaces the whole house. May include photo sky/light/grass/trees/fence/garden/environment commands for the scene.")}});
  QJsonObject parameters;
  parameters.insert(QStringLiteral("type"), QStringLiteral("object"));
  parameters.insert(QStringLiteral("properties"), properties);
  parameters.insert(QStringLiteral("required"),
                    QJsonArray{QStringLiteral("declaration")});
  parameters.insert(QStringLiteral("additionalProperties"), false);
  return QJsonObject{
      {QStringLiteral("name"),
       QString::fromLatin1(kHouseDeclarationTool)},
      {QStringLiteral("parameters"), parameters}};
}

QJsonObject house_measurements_tool() {
  const auto number = [] { return QJsonObject{{QStringLiteral("type"), QStringLiteral("number")}}; };
  const auto integer = [] { return QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}; };
  const auto string = [] { return QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}; };
  QJsonObject roof;
  roof.insert(QStringLiteral("type"), QStringLiteral("object"));
  roof.insert(QStringLiteral("additionalProperties"), false);
  roof.insert(QStringLiteral("properties"),
              QJsonObject{{QStringLiteral("kind"),
                           QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                       {QStringLiteral("enum"),
                                        QJsonArray{QStringLiteral("gable"), QStringLiteral("hip"),
                                                   QStringLiteral("shed"), QStringLiteral("flat"),
                                                   QStringLiteral("unknown")}}}},
                          {QStringLiteral("ridge"),
                           QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                       {QStringLiteral("enum"),
                                        QJsonArray{QStringLiteral("x"), QStringLiteral("y")}}}},
                          {QStringLiteral("rise"), number()},
                          {QStringLiteral("overhang"), number()}});
  roof.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("kind")});
  QJsonObject windows;
  windows.insert(QStringLiteral("type"), QStringLiteral("object"));
  windows.insert(QStringLiteral("additionalProperties"), false);
  windows.insert(QStringLiteral("properties"),
                 QJsonObject{{QStringLiteral("count"), integer()},
                             {QStringLiteral("width"), number()},
                             {QStringLiteral("height"), number()}});
  windows.insert(QStringLiteral("required"), QJsonArray{QStringLiteral("count")});
  QJsonObject doors = windows;
  QJsonObject properties;
  properties.insert(QStringLiteral("width"), number());
  properties.insert(QStringLiteral("depth"), number());
  properties.insert(QStringLiteral("storeys"), integer());
  properties.insert(QStringLiteral("wall_height"), number());
  properties.insert(QStringLiteral("wall_thickness"), number());
  properties.insert(QStringLiteral("roof"), roof);
  properties.insert(QStringLiteral("facade"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                {QStringLiteral("enum"),
                                 QJsonArray{QStringLiteral("plaster"), QStringLiteral("wood"),
                                            QStringLiteral("panels"), QStringLiteral("brick"),
                                            QStringLiteral("stone"), QStringLiteral("siding"),
                                            QStringLiteral("unknown")}}});
  properties.insert(QStringLiteral("windows"), windows);
  properties.insert(QStringLiteral("doors"), doors);
  properties.insert(QStringLiteral("assumptions"),
                    QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                {QStringLiteral("items"), string()}});
  properties.insert(QStringLiteral("confidence"), number());
  QJsonObject parameters;
  parameters.insert(QStringLiteral("type"), QStringLiteral("object"));
  parameters.insert(QStringLiteral("properties"), properties);
  parameters.insert(QStringLiteral("required"),
                    QJsonArray{QStringLiteral("width"), QStringLiteral("depth"),
                               QStringLiteral("storeys"), QStringLiteral("wall_height"),
                               QStringLiteral("roof")});
  parameters.insert(QStringLiteral("additionalProperties"), false);
  return QJsonObject{
      {QStringLiteral("name"), QString::fromLatin1(kHouseMeasurementsTool)},
      {QStringLiteral("parameters"), parameters}};
}

QJsonObject house_build_from_measurements_tool() {
  QJsonObject parameters;
  parameters.insert(QStringLiteral("type"), QStringLiteral("object"));
  parameters.insert(QStringLiteral("properties"), QJsonObject{});
  parameters.insert(QStringLiteral("additionalProperties"), false);
  return QJsonObject{
      {QStringLiteral("name"),
       QString::fromLatin1(kHouseBuildFromMeasurementsTool)},
      {QStringLiteral("parameters"), parameters}};
}

QJsonObject house_model_tool() {
  const auto number = [] { return QJsonObject{{QStringLiteral("type"), QStringLiteral("number")}}; };
  const auto integer = [] { return QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")}}; };
  const auto string = [] { return QJsonObject{{QStringLiteral("type"), QStringLiteral("string")}}; };
  const auto boolean = [] { return QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")}}; };
  QJsonObject footprint;
  footprint.insert(QStringLiteral("type"), QStringLiteral("object"));
  footprint.insert(QStringLiteral("description"),
                   QStringLiteral("Rectangle: {width,depth}. Polygon: {points:[[x,y],...]} (closed plan, rectilinear or angled, plan mm)."));
  QJsonObject footprint_props;
  footprint_props.insert(QStringLiteral("width"), number());
  footprint_props.insert(QStringLiteral("depth"), number());
  footprint_props.insert(QStringLiteral("points"),
                        QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                    {QStringLiteral("items"),
                                     QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                                 {QStringLiteral("items"), number()}}}});
  footprint.insert(QStringLiteral("properties"), footprint_props);
  footprint.insert(QStringLiteral("additionalProperties"), true);

  QJsonObject walls;
  walls.insert(QStringLiteral("type"), QStringLiteral("object"));
  walls.insert(QStringLiteral("properties"),
               QJsonObject{{QStringLiteral("height"), number()},
                           {QStringLiteral("thickness"), number()},
                           {QStringLiteral("finish"), string()}});
  walls.insert(QStringLiteral("additionalProperties"), false);

  QJsonObject opening_props;
  opening_props.insert(QStringLiteral("kind"),
                       QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                   {QStringLiteral("enum"), QJsonArray{QStringLiteral("window"), QStringLiteral("door")}}});
  opening_props.insert(QStringLiteral("side"), string());
  opening_props.insert(QStringLiteral("wall"), integer());
  for (const char* key : {"offset", "width", "height", "sill", "columns", "rows", "layers", "frame"})
    opening_props.insert(QString::fromLatin1(key), number());
  opening_props.insert(QStringLiteral("curtain"), boolean());
  QJsonObject opening;
  opening.insert(QStringLiteral("type"), QStringLiteral("object"));
  opening.insert(QStringLiteral("properties"), opening_props);
  opening.insert(QStringLiteral("additionalProperties"), false);

  QJsonObject stoop_props;
  stoop_props.insert(QStringLiteral("side"), string());
  stoop_props.insert(QStringLiteral("wall"), integer());
  for (const char* key : {"offset", "width", "depth", "top", "thickness", "steps"})
    stoop_props.insert(QString::fromLatin1(key), number());
  QJsonObject stoop;
  stoop.insert(QStringLiteral("type"), QStringLiteral("object"));
  stoop.insert(QStringLiteral("properties"), stoop_props);
  stoop.insert(QStringLiteral("additionalProperties"), false);

  QJsonObject roof;
  roof.insert(QStringLiteral("type"), QStringLiteral("object"));
  roof.insert(QStringLiteral("description"),
              QStringLiteral("Rectangle auto gable: {ridge,rise,overhang,center,thickness}."));
  roof.insert(QStringLiteral("properties"),
              QJsonObject{{QStringLiteral("ridge"), string()},
                          {QStringLiteral("rise"), number()},
                          {QStringLiteral("overhang"), number()},
                          {QStringLiteral("center"), number()},
                          {QStringLiteral("thickness"), number()}});
  roof.insert(QStringLiteral("additionalProperties"), false);

  QJsonObject segment_props;
  segment_props.insert(QStringLiteral("kind"),
                       QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                   {QStringLiteral("enum"), QJsonArray{QStringLiteral("hip"), QStringLiteral("gable"), QStringLiteral("lean-to")}}});
  segment_props.insert(QStringLiteral("ridge"), string());
  for (const char* key : {"x", "y", "width", "depth", "rise", "overhang", "thickness"})
    segment_props.insert(QString::fromLatin1(key), number());
  QJsonObject segment;
  segment.insert(QStringLiteral("type"), QStringLiteral("object"));
  segment.insert(QStringLiteral("properties"), segment_props);
  segment.insert(QStringLiteral("additionalProperties"), false);

  QJsonObject scene_props;
  scene_props.insert(QStringLiteral("kind"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                                 {QStringLiteral("enum"),
                                  QJsonArray{QStringLiteral("tree"), QStringLiteral("shrub"),
                                             QStringLiteral("boulder"), QStringLiteral("path"),
                                             QStringLiteral("fence"), QStringLiteral("garden")}}});
  for (const char* key : {"x", "y", "width", "depth", "scale", "rotation"})
    scene_props.insert(QString::fromLatin1(key), number());
  QJsonObject scene_item;
  scene_item.insert(QStringLiteral("type"), QStringLiteral("object"));
  scene_item.insert(QStringLiteral("properties"), scene_props);
  scene_item.insert(QStringLiteral("additionalProperties"), false);

  QJsonObject model_props;
  model_props.insert(QStringLiteral("house"), string());
  model_props.insert(QStringLiteral("footprint"), footprint);
  model_props.insert(QStringLiteral("walls"), walls);
  model_props.insert(QStringLiteral("openings"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                 {QStringLiteral("items"), opening}});
  model_props.insert(QStringLiteral("stoops"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                 {QStringLiteral("items"), stoop}});
  QJsonObject porch_props;
  porch_props.insert(QStringLiteral("side"), string());
  for (const char* key : {"offset", "width", "depth", "top", "thickness", "column_height", "steps"})
    porch_props.insert(QString::fromLatin1(key), number());
  porch_props.insert(QStringLiteral("railing"), boolean());
  model_props.insert(QStringLiteral("porch"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                 {QStringLiteral("description"), QStringLiteral("Rectangle only: covered front porch")},
                                 {QStringLiteral("properties"), porch_props},
                                 {QStringLiteral("additionalProperties"), false}});
  QJsonObject carport_props;
  for (const char* key : {"width", "depth", "centerY", "columns", "rise", "overhang", "thickness"})
    carport_props.insert(QString::fromLatin1(key), number());
  carport_props.insert(QStringLiteral("separate"), boolean());
  model_props.insert(QStringLiteral("carport"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                 {QStringLiteral("description"), QStringLiteral("Rectangle only: left-side carport/canopy with columns; requires roof")},
                                 {QStringLiteral("properties"), carport_props},
                                 {QStringLiteral("additionalProperties"), false}});
  model_props.insert(QStringLiteral("roof"), roof);
  model_props.insert(QStringLiteral("roof_segments"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                 {QStringLiteral("items"), segment}});
  model_props.insert(QStringLiteral("materials"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                 {QStringLiteral("description"),
                                  QStringLiteral("slot -> catalog material id: plaster_beige, brick_red, roof_gray, wood_honey, stone_beige, paving_gray, white_paint, glass_clear")},
                                 {QStringLiteral("additionalProperties"), string()}});
  model_props.insert(QStringLiteral("colors"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                 {QStringLiteral("additionalProperties"), string()}});
  model_props.insert(QStringLiteral("photo"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                 {QStringLiteral("description"),
                                  QStringLiteral("photo sky/light/grass/trees/fence/garden/environment presets")},
                                 {QStringLiteral("additionalProperties"), true}});
  model_props.insert(QStringLiteral("scene"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("array")},
                                 {QStringLiteral("items"), scene_item}});
  model_props.insert(QStringLiteral("quoins"), boolean());
  model_props.insert(QStringLiteral("plinth"), number());
  QJsonObject chimney_props;
  for (const char* key : {"x", "y", "width", "depth", "height", "capWidth", "capHeight"})
    chimney_props.insert(QString::fromLatin1(key), number());
  model_props.insert(QStringLiteral("chimney"),
                     QJsonObject{{QStringLiteral("type"), QStringLiteral("object")},
                                 {QStringLiteral("properties"), chimney_props},
                                 {QStringLiteral("additionalProperties"), false}});
  model_props.insert(QStringLiteral("view"), string());
  QJsonObject model_schema;
  model_schema.insert(QStringLiteral("type"), QStringLiteral("object"));
  model_schema.insert(QStringLiteral("properties"), model_props);
  model_schema.insert(QStringLiteral("additionalProperties"), false);
  QJsonObject parameters;
  parameters.insert(QStringLiteral("type"), QStringLiteral("object"));
  parameters.insert(QStringLiteral("properties"),
                    QJsonObject{{QStringLiteral("model"), model_schema}});
  parameters.insert(QStringLiteral("required"),
                    QJsonArray{QStringLiteral("model")});
  parameters.insert(QStringLiteral("additionalProperties"), false);
  return QJsonObject{
      {QStringLiteral("name"), QString::fromLatin1(kHouseModelTool)},
      {QStringLiteral("parameters"), parameters}};
}

QJsonObject house_reference_tool() {
  QJsonObject properties;
  properties.insert(
      QStringLiteral("section"),
      QJsonObject{{QStringLiteral("type"), QStringLiteral("string")},
                  {QStringLiteral("enum"),
                   QJsonArray{QStringLiteral("overview"), QStringLiteral("examples"),
                              QStringLiteral("roofs"),
                              QStringLiteral("openings"),
                              QStringLiteral("materials"),
                              QStringLiteral("limitations"),
                              QStringLiteral("scene"),
                              QStringLiteral("carport"),
                              QStringLiteral("gable_carport"),
                              QStringLiteral("compact_cottage"),
                              QStringLiteral("component_house"),
                              QStringLiteral("components"),
                              QStringLiteral("component_only"),
                              QStringLiteral("component_carport"),
                              QStringLiteral("component_l")}},
                  {QStringLiteral("description"),
                   QStringLiteral("Reference section to read. Default overview.")}});
  QJsonObject parameters;
  parameters.insert(QStringLiteral("type"), QStringLiteral("object"));
  parameters.insert(QStringLiteral("properties"), properties);
  parameters.insert(QStringLiteral("additionalProperties"), false);
  return QJsonObject{
      {QStringLiteral("name"), QString::fromLatin1(kHouseReferenceTool)},
      {QStringLiteral("parameters"), parameters}};
}

QJsonObject base_plan_schema_like_details() {
  QJsonParseError error;
  const QJsonDocument base = QJsonDocument::fromJson(
      QByteArray::fromStdString(house_plan_schema_json()), &error);
  if (error.error != QJsonParseError::NoError || !base.isObject())
    return {};
  return base.object();
}

std::string details_tool_schema_json() {
  QJsonObject root;
  QJsonArray tools;
  tools.append(house_measurements_tool());
  tools.append(house_build_from_measurements_tool());
  tools.append(house_declaration_tool());
  tools.append(house_reference_tool());
  root.insert(QStringLiteral("tools"), tools);
  return QJsonDocument(root).toJson(QJsonDocument::Compact).toStdString();
}

std::string house_plan_tool_schema_json() {
  QJsonObject root;
  QJsonArray tools;
  tools.append(house_measurements_tool());
  tools.append(house_build_from_measurements_tool());
  tools.append(house_declaration_tool());
  tools.append(house_reference_tool());
  root.insert(QStringLiteral("tools"), tools);
  return QJsonDocument(root).toJson(QJsonDocument::Compact).toStdString();
}

QJsonObject merge_detail_json(const QJsonObject& plan,
                              const QJsonObject& details) {
  QJsonObject merged = plan;
  for (auto it = details.begin(); it != details.end(); ++it)
    merged.insert(it.key(), it.value());
  return merged;
}

QImage render_plan_image(const QJsonObject& plan, int size) {
  size = std::clamp(size, 128, 2048);
  QImage image(size, size, QImage::Format_RGB32);
  image.fill(QColor(QStringLiteral("#f5f1e8")));
  QPainter painter(&image);
  painter.setRenderHint(QPainter::Antialiasing, true);

  std::vector<Segment> walls;
  double width = plan.value(QStringLiteral("wall_width")).toDouble();
  double depth = plan.value(QStringLiteral("house_depth")).toDouble();
  const QJsonArray floors = plan.value(QStringLiteral("floors")).toArray();
  if (!floors.isEmpty()) {
    const QJsonObject floor = floors.first().toObject();
    width = floor.value(QStringLiteral("width")).toDouble(width);
    depth = floor.value(QStringLiteral("depth")).toDouble(depth);
    for (const QJsonValue& value :
         floor.value(QStringLiteral("walls")).toArray()) {
      const QJsonObject wall = value.toObject();
      walls.push_back({wall.value(QStringLiteral("x0")).toDouble(),
                       wall.value(QStringLiteral("y0")).toDouble(),
                       wall.value(QStringLiteral("x1")).toDouble(),
                       wall.value(QStringLiteral("y1")).toDouble()});
    }
  }
  if (walls.empty() && width > 0.0 && depth > 0.0)
    add_rectangle(walls, width, depth);
  if (walls.empty() && width > 0.0)
    walls.push_back({0.0, 0.0, width, 0.0});

  double min_x = 0.0, max_x = width, min_y = 0.0, max_y = depth;
  if (!walls.empty()) {
    min_x = max_x = walls.front().x0;
    min_y = max_y = walls.front().y0;
    for (const Segment& wall : walls) {
      min_x = std::min({min_x, wall.x0, wall.x1});
      max_x = std::max({max_x, wall.x0, wall.x1});
      min_y = std::min({min_y, wall.y0, wall.y1});
      max_y = std::max({max_y, wall.y0, wall.y1});
    }
  }
  if (!(max_x > min_x) || !(max_y > min_y)) return image;

  const double margin = size * 0.14;
  const double scale = std::min((size - 2.0 * margin) / (max_x - min_x),
                                (size - 2.0 * margin) / (max_y - min_y));
  const double origin_x = margin + (size - 2.0 * margin -
                                    (max_x - min_x) * scale) / 2.0;
  const double origin_y = margin + (size - 2.0 * margin -
                                    (max_y - min_y) * scale) / 2.0;
  auto point = [&](double x, double y) {
    return QPointF(origin_x + (x - min_x) * scale,
                   size - origin_y - (y - min_y) * scale);
  };

  QFont title_font;
  title_font.setPixelSize(std::max(12, size / 26));
  title_font.setBold(true);
  painter.setFont(title_font);
  painter.setPen(QColor(QStringLiteral("#2d3138")));
  painter.drawText(QRectF(margin * 0.6, margin * 0.25, size - margin * 1.2,
                          margin * 0.7),
                   Qt::AlignLeft | Qt::AlignVCenter,
                   QStringLiteral("HOUSE PLAN"));

  QPen wall_pen(QColor(QStringLiteral("#343a40")));
  wall_pen.setWidthF(std::max(4.0, size / 110.0));
  wall_pen.setCapStyle(Qt::SquareCap);
  painter.setPen(wall_pen);
  for (const Segment& wall : walls)
    painter.drawLine(point(wall.x0, wall.y0), point(wall.x1, wall.y1));

  const QJsonArray plan_objects =
      plan.value(QStringLiteral("plan_objects")).toArray();
  for (const QJsonValue& value : plan_objects) {
    const QJsonObject object = value.toObject();
    if (object.value(QStringLiteral("wall")).toInt(-1) >= 0) continue;
    const double x = object.value(QStringLiteral("x")).toDouble();
    const double y = object.value(QStringLiteral("y")).toDouble();
    const double object_width = object.value(QStringLiteral("width")).toDouble();
    const double object_depth = object.value(QStringLiteral("depth")).toDouble();
    if (!(object_width > 0.0) || !(object_depth > 0.0)) continue;
    const QString type = object.value(QStringLiteral("type_id")).toString();
    if (type == QStringLiteral("roof")) continue;
    QColor color(QStringLiteral("#2f7d4b"));
    color.setAlpha(90);
    painter.setPen(QPen(QColor(QStringLiteral("#1f5c37")), 2.0));
    painter.setBrush(color);
    painter.drawRect(QRectF(point(x - object_width / 2.0, y - object_depth / 2.0),
                            point(x + object_width / 2.0, y + object_depth / 2.0))
                         .normalized());
  }
  painter.setBrush(Qt::NoBrush);
  QFont dimension_font;
  dimension_font.setPixelSize(std::max(10, size / 34));
  painter.setFont(dimension_font);
  painter.setPen(QColor(QStringLiteral("#505862")));
  const QString dimensions =
      QStringLiteral("%1 × %2 mm").arg(width, 0, 'f', 0).arg(depth, 0, 'f', 0);
  painter.drawText(QRectF(margin * 0.6, size - margin * 0.8, size - margin * 1.2,
                          margin * 0.6),
                   Qt::AlignHCenter | Qt::AlignVCenter, dimensions);
  painter.drawText(QRectF(margin * 0.6, size - margin * 0.45, size - margin * 1.2,
                          margin * 0.4),
                   Qt::AlignHCenter | Qt::AlignVCenter,
                   QStringLiteral("schematic plan, not a construction drawing"));
  return image;
}

QString plan_image_data_url(const QJsonObject& plan, int size) {
  const QImage image = render_plan_image(plan, size);
  QByteArray bytes;
  QBuffer buffer(&bytes);
  buffer.open(QIODevice::WriteOnly);
  if (!image.save(&buffer, "PNG")) return {};
  return QStringLiteral("data:image/png;base64,") +
         QString::fromLatin1(bytes.toBase64());
}

}  // namespace sketchcad::house_ai
