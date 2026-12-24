#include "house/house_measurement.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QString>

#include <cmath>
#include <iomanip>
#include <set>
#include <sstream>

namespace sketchcad::house_ai {
namespace {

bool finite_number(const QJsonValue& value, double* result) {
  if (!value.isDouble()) return false;
  const double number = value.toDouble();
  if (!std::isfinite(number)) return false;
  *result = number;
  return true;
}

bool positive_number(const QJsonValue& value, double* result) {
  return finite_number(value, result) && *result > 0.0;
}

bool integer_value(const QJsonValue& value, int* result) {
  if (!value.isDouble()) return false;
  const double number = value.toDouble();
  if (!std::isfinite(number) || std::floor(number) != number) return false;
  if (number < -2147483648.0 || number > 2147483647.0) return false;
  *result = static_cast<int>(number);
  return true;
}

bool known_keys(const QJsonObject& object,
                std::initializer_list<const char*> allowed, std::string* error) {
  std::set<QString> valid;
  for (const char* key : allowed) valid.insert(QString::fromLatin1(key));
  for (auto it = object.begin(); it != object.end(); ++it) {
    if (!valid.contains(it.key())) {
      *error = "unknown measurement field '" + it.key().toStdString() + "'";
      return false;
    }
  }
  return true;
}

bool parse_count_object(const QJsonObject& object, int* count,
                        std::optional<double>* width,
                        std::optional<double>* height, std::string* error,
                        const char* name) {
  if (!known_keys(object, {"count", "width", "height"}, error)) return false;
  if (!object.contains(QStringLiteral("count")) ||
      !integer_value(object.value(QStringLiteral("count")), count) ||
      *count < 0) {
    *error = std::string(name) + ".count must be a non-negative integer";
    return false;
  }
  if (object.contains(QStringLiteral("width"))) {
    double value = 0.0;
    if (!positive_number(object.value(QStringLiteral("width")), &value)) {
      *error = std::string(name) + ".width must be positive";
      return false;
    }
    *width = value;
  }
  if (object.contains(QStringLiteral("height"))) {
    double value = 0.0;
    if (!positive_number(object.value(QStringLiteral("height")), &value)) {
      *error = std::string(name) + ".height must be positive";
      return false;
    }
    *height = value;
  }
  return true;
}

}  // namespace

bool parse_house_measurements(const QJsonObject& object,
                              HouseMeasurementBrief* brief,
                              std::string* error) {
  if (brief == nullptr || error == nullptr) return false;
  error->clear();
  if (!known_keys(object,
                  {"width", "depth", "storeys", "wall_height",
                   "wall_thickness", "roof", "facade", "windows", "doors",
                   "assumptions", "confidence"},
                  error))
    return false;
  HouseMeasurementBrief parsed;
  double width = 0.0;
  double depth = 0.0;
  double wall_height = 0.0;
  int storeys = 0;
  if (!positive_number(object.value(QStringLiteral("width")), &width) ||
      !positive_number(object.value(QStringLiteral("depth")), &depth) ||
      !positive_number(object.value(QStringLiteral("wall_height")), &wall_height)) {
    *error = "width, depth and wall_height must be positive finite millimetres";
    return false;
  }
  if (!object.contains(QStringLiteral("storeys")) ||
      !integer_value(object.value(QStringLiteral("storeys")), &storeys) ||
      storeys < 1 || storeys > 10) {
    *error = "storeys must be an integer 1..10";
    return false;
  }
  parsed.width = width;
  parsed.depth = depth;
  parsed.wall_height = wall_height;
  parsed.storeys = storeys;
  if (object.contains(QStringLiteral("wall_thickness"))) {
    double thickness = 0.0;
    if (!positive_number(object.value(QStringLiteral("wall_thickness")),
                         &thickness)) {
      *error = "wall_thickness must be positive";
      return false;
    }
    parsed.wall_thickness = thickness;
  }

  const QJsonValue roof_value = object.value(QStringLiteral("roof"));
  if (!roof_value.isObject()) {
    *error = "roof must be an object";
    return false;
  }
  const QJsonObject roof = roof_value.toObject();
  if (!known_keys(roof, {"kind", "ridge", "rise", "overhang"}, error))
    return false;
  const QString kind = roof.value(QStringLiteral("kind")).toString();
  if (kind != QStringLiteral("gable") && kind != QStringLiteral("hip") &&
      kind != QStringLiteral("shed") && kind != QStringLiteral("flat") &&
      kind != QStringLiteral("unknown")) {
    *error = "roof.kind must be gable|hip|shed|flat|unknown";
    return false;
  }
  parsed.roof_kind = kind.toStdString();
  if (roof.contains(QStringLiteral("ridge"))) {
    const QString ridge = roof.value(QStringLiteral("ridge")).toString();
    if (ridge != QStringLiteral("x") && ridge != QStringLiteral("y")) {
      *error = "roof.ridge must be x|y";
      return false;
    }
    parsed.roof_ridge = ridge.toStdString();
  }
  if (roof.contains(QStringLiteral("rise"))) {
    double rise = 0.0;
    if (!finite_number(roof.value(QStringLiteral("rise")), &rise) ||
        rise < 0.0) {
      *error = "roof.rise must be non-negative";
      return false;
    }
    parsed.roof_rise = rise;
  }
  if (roof.contains(QStringLiteral("overhang"))) {
    double overhang = 0.0;
    if (!finite_number(roof.value(QStringLiteral("overhang")), &overhang) ||
        overhang < 0.0) {
      *error = "roof.overhang must be non-negative";
      return false;
    }
    parsed.roof_overhang = overhang;
  }

  if (object.contains(QStringLiteral("facade"))) {
    const QString facade = object.value(QStringLiteral("facade")).toString();
    if (facade != QStringLiteral("plaster") && facade != QStringLiteral("wood") &&
        facade != QStringLiteral("panels") && facade != QStringLiteral("brick") &&
        facade != QStringLiteral("stone") && facade != QStringLiteral("siding") &&
        facade != QStringLiteral("unknown")) {
      *error = "facade must be plaster|wood|panels|brick|stone|siding|unknown";
      return false;
    }
    parsed.facade = facade.toStdString();
  }

  if (object.contains(QStringLiteral("windows"))) {
    const QJsonValue value = object.value(QStringLiteral("windows"));
    if (!value.isObject() ||
        !parse_count_object(value.toObject(), &parsed.window_count,
                            &parsed.window_width, &parsed.window_height, error,
                            "windows"))
      return false;
  }
  if (object.contains(QStringLiteral("doors"))) {
    const QJsonValue value = object.value(QStringLiteral("doors"));
    if (!value.isObject() ||
        !parse_count_object(value.toObject(), &parsed.door_count,
                            &parsed.door_width, &parsed.door_height, error,
                            "doors"))
      return false;
  }
  if (object.contains(QStringLiteral("assumptions"))) {
    const QJsonValue value = object.value(QStringLiteral("assumptions"));
    if (!value.isArray() || value.toArray().size() > 20) {
      *error = "assumptions must be an array of at most 20 strings";
      return false;
    }
    for (const QJsonValue& item : value.toArray()) {
      if (!item.isString() || item.toString().size() > 200) {
        *error = "each assumption must be a non-empty string up to 200 characters";
        return false;
      }
      parsed.assumptions.push_back(item.toString().toStdString());
    }
  }
  if (object.contains(QStringLiteral("confidence"))) {
    double confidence = 0.0;
    if (!finite_number(object.value(QStringLiteral("confidence")), &confidence) ||
        confidence < 0.0 || confidence > 1.0) {
      *error = "confidence must be in [0,1]";
      return false;
    }
    parsed.confidence = confidence;
    parsed.has_confidence = true;
  }
  *brief = std::move(parsed);
  return true;
}

std::string house_declaration_from_measurements(
    const HouseMeasurementBrief& brief) {
  if (!std::isfinite(brief.width) || !std::isfinite(brief.depth) ||
      !std::isfinite(brief.wall_height) || brief.width <= 0.0 ||
      brief.depth <= 0.0 || brief.wall_height <= 0.0 || brief.storeys < 1 ||
      brief.storeys > 10 || brief.roof_rise < 0.0 || brief.roof_overhang < 0.0)
    return {};
  const std::string roof_kind = brief.roof_kind.empty() ? "unknown"
                                                         : brief.roof_kind;
  if (roof_kind != "gable" && roof_kind != "hip" && roof_kind != "shed" &&
      roof_kind != "flat" && roof_kind != "unknown")
    return {};
  const std::string facade = brief.facade.empty() ? "plaster" : brief.facade;
  std::string finish = "plaster";
  if (facade == "plaster" || facade == "wood" || facade == "brick" ||
      facade == "stone" || facade == "siding") {
    finish = facade;
  } else if (facade == "panels") {
    finish = "panel";
  } else if (facade != "unknown") {
    return {};
  }
  const double thickness = brief.wall_thickness.value_or(250.0);
  if (!(thickness > 0.0)) return {};
  const double rise = brief.roof_rise > 0.0 ? brief.roof_rise : 1400.0;
  const double overhang = brief.roof_overhang > 0.0 ? brief.roof_overhang : 500.0;
  const double roof_z = brief.wall_height * brief.storeys;
  const std::string wall_material =
      finish == "plaster" ? "plaster_beige"
      : finish == "brick" ? "brick_red"
      : finish == "stone" ? "stone_beige"
                          : "wood_honey";
  auto number = [](double value) {
    std::ostringstream out;
    out << std::setprecision(15) << value;
    return out.str();
  };
  const std::string roof_component =
      roof_kind == "hip" ? "roof.hip"
      : roof_kind == "shed" ? "roof.lean_to"
                            : "roof.gable_y";
  std::ostringstream declaration;
  declaration << "house \"measured-house\"\n"
              << "units mm\n"
              << "view photo_left\n"
              << "param width = " << number(brief.width) << "\n"
              << "param depth = " << number(brief.depth) << "\n"
              << "param wall_height = " << number(brief.wall_height) << "\n"
              << "component house.shell 1.0.0 as shell"
              << " set width width set depth depth set height "
              << number(roof_z) << " set wall_thickness " << number(thickness)
              << " material wall " << wall_material << "\n";
  declaration << "component " << roof_component
              << " 1.0.0 as main_roof anchor roof_support"
              << " set width width set depth depth";
  if (roof_kind == "hip")
    declaration << " set height " << number(rise);
  else if (roof_kind == "shed")
    declaration << " set rise " << number(rise) << " set overhang "
                << number(overhang) << " set thickness 180";
  else
    declaration << " set height " << number(rise) << " set overhang "
                << number(overhang) << " set thickness 180";
  declaration << "\n";
  const double window_width =
      brief.window_width.value_or(1300.0);
  const double window_height =
      brief.window_height.value_or(1200.0);
  if (brief.window_count > 0 && window_width > 0.0 && window_height > 0.0) {
    const double sill = brief.wall_height >= window_height + 900.0 ? 900.0 : 0.0;
    const double spacing =
        (brief.width - brief.window_count * window_width) /
        (brief.window_count + 1);
    if (spacing >= 0.0) {
      for (int index = 0; index < brief.window_count; ++index) {
        const double offset = spacing + index * (window_width + spacing);
        declaration << "component window.standard 1.0.0 as window_"
                    << index << " at " << number(offset + window_width / 2.0)
                    << " 0 " << number(sill + window_height / 2.0)
                    << " rot 90 0 0 set width " << number(window_width)
                    << " set height " << number(window_height)
                    << " set depth 80 set frame_width 110"
                    << " set columns 2 set rows 1"
                    << " material frame white_paint material glass glass_clear\n";
      }
    }
  }
  const double door_width = brief.door_width.value_or(950.0);
  const double door_height = brief.door_height.value_or(2050.0);
  if (brief.door_count > 0 && door_width > 0.0 && door_height > 0.0) {
    const double spacing =
        (brief.width - brief.door_count * door_width) /
        (brief.door_count + 1);
    if (spacing >= 0.0) {
      for (int index = 0; index < brief.door_count; ++index) {
        const double offset = spacing + index * (door_width + spacing);
        declaration << "component door.standard 1.0.0 as door_" << index
                    << " at " << number(offset) << " 0 0 rot 90 0 0"
                    << " set width " << number(door_width)
                    << " set height " << number(door_height)
                    << " set thickness 80"
                    << " material door wood_honey material frame white_paint\n";
      }
    }
  }
  return declaration.str();
}
}  // namespace sketchcad::house_ai
