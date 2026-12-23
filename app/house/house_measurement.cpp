#include "house/house_measurement.h"

#include <QJsonArray>
#include <QJsonValue>
#include <QString>

#include <cmath>
#include <set>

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

}  // namespace sketchcad::house_ai
