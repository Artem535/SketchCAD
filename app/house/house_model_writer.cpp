#include "house/house_model_writer.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QString>

#include <cmath>
#include <sstream>
#include <string>
#include <utility>

namespace sketchcad::house_ai {
namespace {

std::string number(double value) {
  std::ostringstream out;
  out.precision(15);
  out << value;
  return out.str();
}

bool finite_number(const QJsonValue& value, double* out) {
  if (!value.isDouble()) return false;
  const double number = value.toDouble();
  if (!std::isfinite(number)) return false;
  *out = number;
  return true;
}

bool read_number(const QJsonObject& object, const char* key, double* out,
                 bool required, double fallback, std::string* error) {
  if (!object.contains(QLatin1String(key))) {
    if (required) {
      *error = std::string("missing numeric field '") + key + "'";
      return false;
    }
    *out = fallback;
    return true;
  }
  if (!finite_number(object.value(QLatin1String(key)), out)) {
    *error = std::string("field '") + key + "' must be a finite number";
    return false;
  }
  return true;
}

bool read_string(const QJsonObject& object, const char* key, std::string* out,
                 bool required, const char* fallback, std::string* error) {
  if (!object.contains(QLatin1String(key))) {
    if (required) {
      *error = std::string("missing string field '") + key + "'";
      return false;
    }
    *out = fallback;
    return true;
  }
  const QJsonValue value = object.value(QLatin1String(key));
  if (!value.isString()) {
    *error = std::string("field '") + key + "' must be a string";
    return false;
  }
  *out = value.toString().toStdString();
  return true;
}

bool read_wall_index(const QJsonObject& object, int* wall, std::string* error) {
  if (!object.contains(QStringLiteral("wall"))) return false;
  const QJsonValue value = object.value(QStringLiteral("wall"));
  if (!value.isDouble()) {
    *error = "field 'wall' must be an integer";
    return false;
  }
  const double raw = value.toDouble();
  if (!std::isfinite(raw) || raw < 0 || std::floor(raw) != raw) {
    *error = "field 'wall' must be a non-negative integer";
    return false;
  }
  *wall = static_cast<int>(raw);
  return true;
}

bool read_side(const QJsonObject& object, std::string* side, std::string* error) {
  if (!object.contains(QStringLiteral("side"))) return false;
  const QJsonValue value = object.value(QStringLiteral("side"));
  if (!value.isString()) {
    *error = "field 'side' must be a string";
    return false;
  }
  *side = value.toString().toStdString();
  return true;
}

}  // namespace

bool house_model_to_declaration(const QJsonObject& model,
                                std::string* declaration,
                                std::string* error) {
  if (declaration) declaration->clear();
  if (error) error->clear();
  if (!declaration) {
    if (error) *error = "missing declaration output";
    return false;
  }
  const auto fail = [error](const std::string& message) {
    if (error) *error = message;
    return false;
  };
  if (!model.contains(QStringLiteral("footprint"))) {
    return fail("missing object 'footprint'");
  }
  const QJsonObject footprint = model.value(QStringLiteral("footprint")).toObject();
  std::ostringstream out;
  std::string house_name = "ai-house";
  if (model.contains(QStringLiteral("house"))) {
    if (!read_string(model, "house", &house_name, false, "ai-house", error))
      return false;
    if (house_name.find('"') != std::string::npos ||
        house_name.find('\n') != std::string::npos)
      return fail("house name cannot contain quotes or newlines");
  }
  out << "house \"" << house_name << "\"\nunits mm\n";

  bool polygon = false;
  if (footprint.contains(QStringLiteral("points"))) {
    polygon = true;
    const QJsonValue points_value = footprint.value(QStringLiteral("points"));
    if (!points_value.isArray()) return fail("footprint.points must be an array");
    const QJsonArray points = points_value.toArray();
    if (points.size() < 3)
      return fail("footprint.points needs at least 3 [x,y] points");
    out << "footprint polygon";
    for (const QJsonValue& point_value : points) {
      if (!point_value.isArray()) return fail("footprint point must be [x,y]");
      const QJsonArray point = point_value.toArray();
      if (point.size() != 2) return fail("footprint point must be [x,y]");
      double x = 0.0, y = 0.0;
      if (!finite_number(point[0], &x) || !finite_number(point[1], &y))
        return fail("footprint point coordinates must be finite numbers");
      out << ' ' << number(x) << ' ' << number(y);
    }
    out << '\n';
  } else {
    double width = 0.0, depth = 0.0;
    std::string number_error;
    if (!read_number(footprint, "width", &width, true, 0.0, &number_error) ||
        !read_number(footprint, "depth", &depth, true, 0.0, &number_error))
      return fail("footprint." + number_error);
    if (!(width > 0.0) || !(depth > 0.0))
      return fail("footprint width/depth must be positive");
    out << "footprint " << number(width) << ' ' << number(depth) << '\n';
  }

  if (model.contains(QStringLiteral("walls"))) {
    const QJsonObject walls = model.value(QStringLiteral("walls")).toObject();
    double height = 3000.0, thickness = 200.0;
    std::string finish = "plaster", string_error;
    if (!read_number(walls, "height", &height, false, 3000.0, &string_error) ||
        !read_number(walls, "thickness", &thickness, false, 200.0, &string_error) ||
        !read_string(walls, "finish", &finish, false, "plaster", &string_error))
      return fail("walls." + string_error);
    if (!(height > 0.0) || !(thickness > 0.0))
      return fail("walls height/thickness must be positive");
    out << "walls height " << number(height) << " thickness " << number(thickness)
        << " finish " << finish << '\n';
  }

  const auto emit_opening = [&](const QJsonValue& value, bool is_door) -> bool {
    if (!value.isObject()) return fail("openings entries must be objects");
    const QJsonObject object = value.toObject();
    double offset = 0.0, width = 0.0, height = 0.0, sill = 0.0;
    if (!read_number(object, "offset", &offset, true, 0.0, error) ||
        !read_number(object, "width", &width, true, 0.0, error) ||
        !read_number(object, "height", &height, true, 0.0, error) ||
        !read_number(object, "sill", &sill, false, 0.0, error))
      return false;
    if (offset < 0.0 || !(width > 0.0) || !(height > 0.0) || sill < 0.0)
      return fail("opening offset/sill cannot be negative and width/height must be positive");
    int wall = -1;
    std::string side;
    std::string read_error;
    const bool has_wall = read_wall_index(object, &wall, &read_error);
    const bool has_side = read_side(object, &side, &read_error);
    if (read_error.size()) return fail(read_error);
    if (polygon && !has_wall)
      return fail("polygon openings require a non-negative wall index");
    if (!has_wall && !has_side) return fail("opening requires 'wall' or 'side'");
    out << (is_door ? "door " : "window ");
    if (has_wall)
      out << "wall " << wall << ' ' << number(offset) << ' ' << number(width)
          << ' ' << number(height) << ' ' << number(sill);
    else
      out << side << ' ' << number(offset) << ' ' << number(width) << ' '
          << number(height) << ' ' << number(sill);
    if (!is_door) {
      for (const auto& [key, fallback] :
           {std::pair<const char*, double>{"columns", 2.0},
            {"rows", 2.0}, {"layers", 2.0}, {"frame", 50.0}}) {
        if (!object.contains(QLatin1String(key))) continue;
        double number_value = 0.0;
        if (!read_number(object, key, &number_value, true, fallback, error))
          return false;
        out << ' ' << key << ' ' << number(number_value);
      }
      if (object.value(QStringLiteral("curtain")).toBool(false))
        out << " curtain";
    }
    out << '\n';
    return true;
  };

  if (model.contains(QStringLiteral("openings"))) {
    const QJsonValue openings_value = model.value(QStringLiteral("openings"));
    if (!openings_value.isArray()) return fail("openings must be an array");
    for (const QJsonValue& opening : openings_value.toArray()) {
      const QString kind =
          opening.toObject().value(QStringLiteral("kind")).toString("window");
      if (kind != QStringLiteral("window") && kind != QStringLiteral("door"))
        return fail("opening kind must be window or door");
      if (!emit_opening(opening, kind == QStringLiteral("door"))) return false;
    }
  }

  const auto emit_stoop = [&](const QJsonValue& value) -> bool {
    if (!value.isObject()) return fail("stoops entries must be objects");
    const QJsonObject object = value.toObject();
    double offset = 0.0, width = 0.0, depth = 0.0, top = 0.0, thickness = 0.0;
    int steps = 0;
    if (!read_number(object, "offset", &offset, true, 0.0, error) ||
        !read_number(object, "width", &width, true, 0.0, error) ||
        !read_number(object, "depth", &depth, true, 0.0, error) ||
        !read_number(object, "top", &top, true, 0.0, error) ||
        !read_number(object, "thickness", &thickness, true, 0.0, error))
      return false;
    if (!object.contains(QStringLiteral("steps")) ||
        !object.value(QStringLiteral("steps")).isDouble())
      return fail("stoop requires integer 'steps'");
    steps = object.value(QStringLiteral("steps")).toInt();
    if (offset < 0.0 || !(width > 0.0) || !(depth > 0.0) || !(thickness > 0.0) ||
        steps < 0 || steps > 10)
      return fail("invalid stoop dimensions or steps");
    int wall = -1;
    std::string side, read_error;
    const bool has_wall = read_wall_index(object, &wall, &read_error);
    const bool has_side = read_side(object, &side, &read_error);
    if (read_error.size()) return fail(read_error);
    if (polygon && !has_wall)
      return fail("polygon stoops require a non-negative wall index");
    if (!has_wall && !has_side) return fail("stoop requires 'wall' or 'side'");
    if (has_wall)
      out << "stoop wall " << wall << " offset " << number(offset)
          << " width " << number(width) << " depth " << number(depth)
          << " top " << number(top) << " thickness " << number(thickness)
          << " steps " << steps << '\n';
    else
      out << "stoop " << side << " offset " << number(offset) << " width "
          << number(width) << " depth " << number(depth) << " top "
          << number(top) << " thickness " << number(thickness) << " steps "
          << steps << '\n';
    return true;
  };
  if (model.contains(QStringLiteral("stoops"))) {
    const QJsonValue stoops_value = model.value(QStringLiteral("stoops"));
    if (!stoops_value.isArray()) return fail("stoops must be an array");
    for (const QJsonValue& stoop : stoops_value.toArray())
      if (!emit_stoop(stoop)) return false;
  }

  if (model.contains(QStringLiteral("carport"))) {
    if (polygon) return fail("carport is only supported for a rectangle plan");
    const QJsonValue carport_value = model.value(QStringLiteral("carport"));
    if (!carport_value.isObject()) return fail("carport must be an object");
    const QJsonObject carport = carport_value.toObject();
    double width = 0.0, depth = 0.0, center_y = 0.0, columns = 0.0;
    if (!read_number(carport, "width", &width, true, 0.0, error) ||
        !read_number(carport, "depth", &depth, true, 0.0, error) ||
        !read_number(carport, "centerY", &center_y, true, 0.0, error) ||
        !read_number(carport, "columns", &columns, true, 0.0, error))
      return false;
    if (!(width > 0.0) || !(depth > 0.0) || columns < 1.0 ||
        std::floor(columns) != columns)
      return fail("invalid carport width/depth/columns");
    out << "carport left " << number(width) << ' ' << number(depth) << ' '
        << number(center_y) << ' ' << static_cast<int>(columns);
    if (carport.value(QStringLiteral("separate")).toBool(false))
      out << " separate";
    for (const char* key : {"rise", "overhang", "thickness"}) {
      if (!carport.contains(QLatin1String(key))) continue;
      double value = 0.0;
      if (!read_number(carport, key, &value, true, 0.0, error)) return false;
      if (value <= 0.0) return fail("carport dimensions must be positive");
      out << ' ' << key << ' ' << number(value);
    }
    out << '\n';
  }
  if (model.contains(QStringLiteral("porch"))) {
    if (polygon) return fail("porch is only supported for a rectangle plan");
    const QJsonValue porch_value = model.value(QStringLiteral("porch"));
    if (!porch_value.isObject()) return fail("porch must be an object");
    const QJsonObject porch = porch_value.toObject();
    std::string side = "front";
    std::string side_error;
    if (!read_string(porch, "side", &side, false, "front", &side_error))
      return false;
    if (side != "front") return fail("porch side must be front");
    double offset = 0.0, width = 0.0, depth = 0.0, top = 0.0, thickness = 0.0,
           column_height = 0.0;
    int steps = 0;
    if (!read_number(porch, "offset", &offset, true, 0.0, error) ||
        !read_number(porch, "width", &width, true, 0.0, error) ||
        !read_number(porch, "depth", &depth, true, 0.0, error) ||
        !read_number(porch, "top", &top, true, 0.0, error) ||
        !read_number(porch, "thickness", &thickness, true, 0.0, error) ||
        !read_number(porch, "column_height", &column_height, true, 0.0, error) ||
        porch.value(QStringLiteral("steps")).isDouble() == false)
      return false;
    steps = porch.value(QStringLiteral("steps")).toInt();
    if (offset < 0.0 || !(width > 0.0) || !(depth > 0.0) || !(thickness > 0.0) ||
        !(column_height > 0.0) || steps < 0 || steps > 10)
      return fail("invalid porch dimensions or steps");
    out << "porch front offset " << number(offset) << " width " << number(width)
        << " depth " << number(depth) << " top " << number(top) << " thickness "
        << number(thickness) << " column_height " << number(column_height)
        << " steps " << steps;
    if (porch.value(QStringLiteral("railing")).toBool(false)) out << " railing";
    out << '\n';
  }
  if (model.contains(QStringLiteral("roof")) &&
      model.contains(QStringLiteral("roof_segments")))
    return fail("use either roof or roof_segments, not both");
  if (model.contains(QStringLiteral("roof"))) {
    if (polygon) return fail("use roof_segments for a polygon plan");
    const QJsonObject roof = model.value(QStringLiteral("roof")).toObject();
    std::string ridge = "y", string_error;
    double rise = 0.0, overhang = 0.0, center = 0.0, thickness = 180.0;
    if (!read_string(roof, "ridge", &ridge, false, "y", &string_error) ||
        !read_number(roof, "rise", &rise, true, 0.0, error) ||
        !read_number(roof, "overhang", &overhang, false, 0.0, error) ||
        !read_number(roof, "center", &center, false, 0.0, error) ||
        !read_number(roof, "thickness", &thickness, false, 180.0, error))
      return false;
    if ((ridge != "x" && ridge != "y") || !(rise > 0.0) || overhang < 0.0 ||
        !(thickness > 0.0))
      return fail("invalid roof fields");
    out << "roof gable ridge " << ridge << " rise " << number(rise)
        << " overhang " << number(overhang) << " center " << number(center)
        << " thickness " << number(thickness) << '\n';
  }
  if (model.contains(QStringLiteral("roof_segments"))) {
    const QJsonValue segments = model.value(QStringLiteral("roof_segments"));
    if (!segments.isArray()) return fail("roof_segments must be an array");
    for (const QJsonValue& segment_value : segments.toArray()) {
      if (!segment_value.isObject())
        return fail("roof_segments entries must be objects");
      const QJsonObject segment = segment_value.toObject();
      std::string kind = "hip", ridge = "y", string_error;
      double x = 0.0, y = 0.0, width = 0.0, depth = 0.0, rise = 0.0,
             overhang = 0.0, thickness = 180.0;
      if (!read_string(segment, "kind", &kind, true, "hip", &string_error) ||
          !read_string(segment, "ridge", &ridge, false, "y", &string_error) ||
          !read_number(segment, "x", &x, true, 0.0, error) ||
          !read_number(segment, "y", &y, true, 0.0, error) ||
          !read_number(segment, "width", &width, true, 0.0, error) ||
          !read_number(segment, "depth", &depth, true, 0.0, error) ||
          !read_number(segment, "rise", &rise, true, 0.0, error) ||
          !read_number(segment, "overhang", &overhang, true, 0.0, error) ||
          !read_number(segment, "thickness", &thickness, false, 180.0, error))
        return false;
      if ((kind != "hip" && kind != "gable" && kind != "lean-to") ||
          (ridge != "x" && ridge != "y") || !(width > 0.0) || !(depth > 0.0) ||
          !(rise > 0.0) || overhang < 0.0 || !(thickness > 0.0))
        return fail("invalid roof_segment fields");
      out << "roof_segment " << kind;
      if (kind == "gable") out << " ridge " << ridge;
      out << " x " << number(x) << " y " << number(y) << " width "
          << number(width) << " depth " << number(depth) << " rise "
          << number(rise) << " overhang " << number(overhang);
      if (kind != "hip") out << " thickness " << number(thickness);
      out << '\n';
    }
  }

  if (model.contains(QStringLiteral("materials"))) {
    const QJsonValue materials = model.value(QStringLiteral("materials"));
    if (!materials.isObject()) return fail("materials must be an object");
    const QJsonObject material_map = materials.toObject();
    for (auto it = material_map.begin(); it != material_map.end(); ++it) {
      if (!it.value().isString())
        return fail("materials values must be material ids");
      out << "material " << it.key().toStdString() << ' '
          << it.value().toString().toStdString() << '\n';
    }
  }
  if (model.contains(QStringLiteral("colors"))) {
    const QJsonValue colors = model.value(QStringLiteral("colors"));
    if (!colors.isObject()) return fail("colors must be an object");
    const QJsonObject color_map = colors.toObject();
    out << "colors";
    for (auto it = color_map.begin(); it != color_map.end(); ++it) {
      if (!it.value().isString())
        return fail("colors values must be hex strings");
      out << ' ' << it.key().toStdString() << ' '
          << it.value().toString().toStdString();
    }
    out << '\n';
  }
  if (model.contains(QStringLiteral("photo"))) {
    const QJsonValue photo = model.value(QStringLiteral("photo"));
    if (!photo.isObject()) return fail("photo must be an object");
    const QJsonObject photo_map = photo.toObject();
    for (auto it = photo_map.begin(); it != photo_map.end(); ++it) {
      out << "photo " << it.key().toStdString() << ' ';
      if (it.value().isBool())
        out << (it.value().toBool() ? "on" : "off");
      else if (it.value().isDouble())
        out << number(it.value().toDouble());
      else if (it.value().isString())
        out << it.value().toString().toStdString();
      else
        return fail("photo values must be string, number or boolean");
      out << '\n';
    }
  }
  if (model.contains(QStringLiteral("scene"))) {
    const QJsonValue scene = model.value(QStringLiteral("scene"));
    if (!scene.isArray()) return fail("scene must be an array");
    for (const QJsonValue& item_value : scene.toArray()) {
      if (!item_value.isObject()) return fail("scene entries must be objects");
      const QJsonObject item = item_value.toObject();
      std::string kind, string_error;
      if (!read_string(item, "kind", &kind, true, "", &string_error))
        return false;
      double x = 0.0, y = 0.0;
      if (!read_number(item, "x", &x, true, 0.0, error) ||
          !read_number(item, "y", &y, true, 0.0, error))
        return false;
      out << "scene " << kind << " x " << number(x) << " y " << number(y);
      for (const char* key : {"width", "depth", "scale", "rotation"}) {
        if (!item.contains(QLatin1String(key))) continue;
        double value = 0.0;
        if (!read_number(item, key, &value, true, 0.0, error)) return false;
        out << ' ' << key << ' ' << number(value);
      }
      out << '\n';
    }
  }
  if (model.contains(QStringLiteral("chimney"))) {
    const QJsonValue chimney_value = model.value(QStringLiteral("chimney"));
    if (!chimney_value.isObject()) return fail("chimney must be an object");
    const QJsonObject chimney = chimney_value.toObject();
    double x = 0, y = 0, width = 0, depth = 0, height = 0, cap_width = 0,
           cap_height = 0;
    if (!read_number(chimney, "x", &x, true, 0.0, error) ||
        !read_number(chimney, "y", &y, true, 0.0, error) ||
        !read_number(chimney, "width", &width, true, 0.0, error) ||
        !read_number(chimney, "depth", &depth, true, 0.0, error) ||
        !read_number(chimney, "height", &height, true, 0.0, error) ||
        !read_number(chimney, "capWidth", &cap_width, true, 0.0, error) ||
        !read_number(chimney, "capHeight", &cap_height, true, 0.0, error))
      return false;
    if (!(width > 0.0) || !(depth > 0.0) || !(height > 0.0) ||
        !(cap_width > 0.0) || !(cap_height > 0.0))
      return fail("chimney dimensions must be positive");
    out << "chimney " << number(x) << ' ' << number(y) << ' ' << number(width)
        << ' ' << number(depth) << ' ' << number(height) << ' '
        << number(cap_width) << ' ' << number(cap_height) << '\n';
  }
  if (model.value(QStringLiteral("quoins")).toBool(false)) out << "quoins\n";
  if (model.contains(QStringLiteral("plinth"))) {
    double plinth = 0.0;
    if (!read_number(model, "plinth", &plinth, true, 0.0, error) ||
        !(plinth > 0.0))
      return fail("plinth must be positive");
    out << "plinth " << number(plinth) << '\n';
  }
  if (model.contains(QStringLiteral("view"))) {
    std::string view, view_error;
    if (!read_string(model, "view", &view, true, "", &view_error))
      return false;
    out << "view " << view << '\n';
  }
  *declaration = out.str();
  return true;
}

}  // namespace sketchcad::house_ai
