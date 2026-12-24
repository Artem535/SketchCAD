#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>

#include <iostream>
#include <optional>
#include <string>

#include "house/house_component_eval.h"
#include "house/house_measurement.h"

namespace {

std::optional<QString> read_text(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
  const QByteArray data = file.readAll();
  if (data.isEmpty() && file.error() != QFileDevice::NoError)
    return std::nullopt;
  return QString::fromUtf8(data);
}

}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  QString measurements_path;
  QString declaration_path;
  for (int i = 1; i < argc; ++i) {
    const QString argument = QString::fromLocal8Bit(argv[i]);
    if (argument == QStringLiteral("--measurements") && i + 1 < argc) {
      measurements_path = QString::fromLocal8Bit(argv[++i]);
    } else if (argument == QStringLiteral("--declaration") &&
               i + 1 < argc) {
      declaration_path = QString::fromLocal8Bit(argv[++i]);
    } else {
      std::cerr << "usage: house_component_eval --measurements FILE "
                   "[--declaration FILE]\n";
      return 2;
    }
  }
  if (measurements_path.isEmpty()) {
    std::cerr << "--measurements is required\n";
    return 2;
  }
  const auto measurements_text = read_text(measurements_path);
  if (!measurements_text) {
    std::cerr << "cannot read measurements\n";
    return 2;
  }
  const QJsonDocument measurements_json =
      QJsonDocument::fromJson(measurements_text->toUtf8());
  if (!measurements_json.isObject()) {
    std::cerr << "measurements must be a JSON object\n";
    return 2;
  }
  sketchcad::house_ai::HouseMeasurementBrief brief;
  std::string error;
  if (!sketchcad::house_ai::parse_house_measurements(
          measurements_json.object(), &brief, &error)) {
    std::cerr << "invalid measurements: " << error << "\n";
    return 2;
  }
  std::string declaration;
  if (!declaration_path.isEmpty()) {
    const auto text = read_text(declaration_path);
    if (!text) {
      std::cerr << "cannot read declaration\n";
      return 2;
    }
    declaration = text->toStdString();
  } else {
    declaration =
        sketchcad::house_ai::house_declaration_from_measurements(brief);
    if (declaration.empty()) {
      std::cerr << "cannot build baseline from measurements\n";
      return 2;
    }
  }
  const sketchcad::house_ai::HouseComponentEval eval =
      sketchcad::house_ai::evaluate_component_declaration(declaration, brief);
  QJsonObject out;
  out.insert(QStringLiteral("compiles"), eval.compiles);
  out.insert(QStringLiteral("error"), QString::fromStdString(eval.error));
  out.insert(QStringLiteral("component_instances"), eval.component_instances);
  out.insert(QStringLiteral("component_roofs"), eval.component_roofs);
  out.insert(QStringLiteral("legacy_roof_objects"), eval.legacy_roof_objects);
  out.insert(QStringLiteral("windows"), eval.windows);
  out.insert(QStringLiteral("doors"), eval.doors);
  out.insert(QStringLiteral("dimensions_checked"), eval.dimensions_checked);
  out.insert(QStringLiteral("dimensions_match"), eval.dimensions_match);
  out.insert(QStringLiteral("component_score"), eval.component_score);
  QJsonArray issues;
  for (const std::string& issue : eval.issues)
    issues.append(QString::fromStdString(issue));
  out.insert(QStringLiteral("issues"), issues);
  std::cout << QJsonDocument(out).toJson(QJsonDocument::Indented).toStdString();
  return eval.compiles && eval.dimensions_checked && eval.dimensions_match
             ? 0
             : 1;
}
