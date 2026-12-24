#include "house/house_ai_plan.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QFile>
#include <QJsonObject>
#include <QtTest>

#include "house/house_ai_reference.h"
#include "house/house_component_eval.h"
#include "house/house_measurement.h"
#include "sketchcad/house_declarative.h"

class HouseAiPlanTest : public QObject {
  Q_OBJECT
 private slots:
  void filtersPlanOnlyFields() {
    QJsonObject raw;
    raw[QStringLiteral("wall_width")] = 12000.0;
    raw[QStringLiteral("house_depth")] = 8000.0;
    raw[QStringLiteral("roof_type")] = QStringLiteral("hip");
    raw[QStringLiteral("openings")] = QJsonArray();
    raw[QStringLiteral("terrace")] = QJsonObject();
    const QJsonObject plan = sketchcad::house_ai::plan_only_json(raw);
    QCOMPARE(plan.value(QStringLiteral("wall_width")).toDouble(), 12000.0);
    QCOMPARE(plan.value(QStringLiteral("roof_type")).toString(),
             QStringLiteral("hip"));
    QVERIFY(!plan.contains(QStringLiteral("openings")));
    QVERIFY(!plan.contains(QStringLiteral("terrace")));
  }

  void mergeOverwritesProvidedFields() {
    QJsonObject plan;
    plan[QStringLiteral("wall_width")] = 12000.0;
    plan[QStringLiteral("house_depth")] = 8000.0;
    QJsonObject details;
    details[QStringLiteral("wall_width")] = 9000.0;
    details[QStringLiteral("openings")] =
        QJsonArray{QJsonObject{{QStringLiteral("x"), 1000.0}}};
    details[QStringLiteral("wall_color")] = QStringLiteral("#efe2c9");
    const QJsonObject merged =
        sketchcad::house_ai::merge_detail_json(plan, details);
    QCOMPARE(merged.value(QStringLiteral("wall_width")).toDouble(), 9000.0);
    QCOMPARE(merged.value(QStringLiteral("house_depth")).toDouble(), 8000.0);
    QVERIFY(merged.contains(QStringLiteral("openings")));
    QCOMPARE(merged.value(QStringLiteral("wall_color")).toString(),
             QStringLiteral("#efe2c9"));
  }

  void rendersExplicitPlanObjects() {
    QJsonObject plan;
    plan[QStringLiteral("wall_width")] = 6000.0;
    plan[QStringLiteral("house_depth")] = 8000.0;
    QJsonObject column;
    column[QStringLiteral("type_id")] = QStringLiteral("column");
    column[QStringLiteral("wall")] = -1;
    column[QStringLiteral("x")] = 1000.0;
    column[QStringLiteral("y")] = 300.0;
    column[QStringLiteral("width")] = 250.0;
    column[QStringLiteral("depth")] = 250.0;
    plan[QStringLiteral("plan_objects")] = QJsonArray{column};
    const QImage with_object =
        sketchcad::house_ai::render_plan_image(plan, 256);
    plan.remove(QStringLiteral("plan_objects"));
    const QImage without_object =
        sketchcad::house_ai::render_plan_image(plan, 256);
    QVERIFY(with_object != without_object);
  }

  void detailsSchemaOffersOnlyHouseDeclaration() {
    const QString schema =
        QString::fromStdString(sketchcad::house_ai::details_tool_schema_json());
    QVERIFY(schema.contains(QStringLiteral("set_house_declaration")));
    QVERIFY(schema.contains(QStringLiteral("house_decl_reference")));
    QVERIFY(!schema.contains(QStringLiteral("set_house_model")));
    QVERIFY(!schema.contains(QStringLiteral("place_house_object")));
    QVERIFY(!schema.contains(QStringLiteral("place_house_script_object")));
    QVERIFY(!schema.contains(QStringLiteral("set_facade_parameters")));
  }

  void planSchemaOffersOnlyHouseDeclaration() {
    const QString schema = QString::fromStdString(
        sketchcad::house_ai::house_plan_tool_schema_json());
    QVERIFY(schema.contains(QStringLiteral("set_house_declaration")));
    QVERIFY(schema.contains(QStringLiteral("house_decl_reference")));
    QVERIFY(!schema.contains(QStringLiteral("set_house_model")));
    QVERIFY(!schema.contains(QStringLiteral("set_facade_parameters")));
  }

  void referenceListsComponentCatalog() {
    QVERIFY(
        sketchcad::house_ai::valid_house_decl_reference_section("components"));
    const QString catalog = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("components"));
    QVERIFY(catalog.contains(QStringLiteral("roof.gable_y")));
    QVERIFY(catalog.contains(QStringLiteral("roof.hip")));
    QVERIFY(catalog.contains(QStringLiteral("window.standard")));
    QVERIFY(catalog.contains(QStringLiteral("trim.fascia")));
    QVERIFY(catalog.contains(QStringLiteral("width")));
    QVERIFY(catalog.contains(QStringLiteral("component ID VERSION as ALIAS")));
    QVERIFY(catalog.contains(QStringLiteral("in PARENT use SLOT")));
    QVERIFY(catalog.contains(QStringLiteral("anchor ANCHOR")));
    QVERIFY(catalog.contains(QStringLiteral("bind NAME EXPR")));
    QVERIFY(catalog.contains(QStringLiteral("material SLOT MATERIAL")));
  }

  void referenceDocumentsContinuousGableCarport() {
    QVERIFY(sketchcad::house_ai::valid_house_decl_reference_section("carport"));
    QVERIFY(sketchcad::house_ai::valid_house_decl_reference_section(
        "gable_carport"));
    QVERIFY(
        !sketchcad::house_ai::valid_house_decl_reference_section("model_json"));
    const QString carport = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("carport"));
    QVERIFY(carport.contains(QStringLiteral("separate")));
    QVERIFY(carport.contains(QStringLiteral("continuation")) ||
            carport.contains(QStringLiteral("продолж")));
    const QString example = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("gable_carport"));
    QVERIFY(example.contains(QStringLiteral("gable front")));
    QVERIFY(example.contains(QStringLiteral("gable back")));
    QVERIFY(example.contains(QStringLiteral("roof_trim")));
    QVERIFY(example.contains(QStringLiteral("gutters")));
    QVERIFY(example.contains(QStringLiteral("carport left 3600 10000 5000 4")));
    QVERIFY(example.contains(QStringLiteral("view photo_left")));
  }

  void referenceShowsCompactCottage() {
    QVERIFY(sketchcad::house_ai::valid_house_decl_reference_section(
        "compact_cottage"));
    const QString example = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("compact_cottage"));
    QVERIFY(example.contains(QStringLiteral("view photo_left")));
    QVERIFY(example.contains(QStringLiteral("finish siding")));
    QVERIFY(example.contains(QStringLiteral("gable wall front")));
    QVERIFY(example.contains(QStringLiteral("gable back")));
    QVERIFY(example.contains(QStringLiteral("top 400")));
    QVERIFY(example.contains(QStringLiteral("sill 400")));
    QVERIFY(example.contains(QStringLiteral("overhang 300")));
    const auto compiled =
        sketchcad::compile_house_declaration(example.toStdString());
    QVERIFY2(compiled.ok, compiled.error.c_str());
    const QString overview = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("overview"));
    QVERIFY(overview.contains(
        QStringLiteral("gable wall front closes a plain wall gable")));
    QVERIFY(overview.contains(QStringLiteral("a door behind a raised porch")));
    QVERIFY(overview.contains(QStringLiteral("compact cottages 250-400")));
    QVERIFY(overview.contains(QStringLiteral("not a default 600/180")));
    QVERIFY(overview.contains(QStringLiteral("view photo_left")));
    QVERIFY(
        overview.contains(QStringLiteral("Horizontal boards = finish siding")));
    QVERIFY(overview.contains(QStringLiteral("compact_cottage")));
    QVERIFY(overview.contains(QStringLiteral("param NAME = EXPRESSION")));
    QVERIFY(overview.contains(QStringLiteral("numeric argument")));
  }

  void referenceShowsChamferedPolygon() {
    const QString examples = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("examples"));
    QVERIFY(examples.contains(QStringLiteral("non-rectilinear")) ||
            examples.contains(QStringLiteral("chamfer")));
    QVERIFY(examples.contains(QStringLiteral(
        "footprint polygon 0 0 6000 0 6000 4000 5000 5000 0 5000")));
  }

  void referenceShowsRectangleHipWithPorch() {
    const QString examples = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("examples"));
    QVERIFY(
        examples.contains(QStringLiteral("Rectangle with hip roof and porch")));
    QVERIFY(examples.contains(QStringLiteral("roof_segment hip")));
    QVERIFY(examples.contains(QStringLiteral("porch front")));
    const QString overview = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("overview"));
    QVERIFY(
        overview.contains(QStringLiteral("Repeat porch, stoop and balcony")));
    QVERIFY(overview.contains(QStringLiteral(
        "treat the house as attic even if the title says two-storey")));
    QVERIFY(overview.contains(QStringLiteral("A hip attic keeps storeys 1")));
    QVERIFY(overview.contains(QStringLiteral("roof_rise + 200..500")));
    QVERIFY(overview.contains(QStringLiteral(
        "An attached carport or porch is not part of the enclosed footprint")));
    QVERIFY(overview.contains(
        QStringLiteral("carport continuation (no separate)")));
    QVERIFY(
        overview.contains(QStringLiteral("an unmentioned gable end is open")));
  }

  void referenceShowsTwoStoreyHouse() {
    const QString examples = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("examples"));
    QVERIFY(examples.contains(QStringLiteral("Two-storey house")));
    QVERIFY(examples.contains(QStringLiteral("storeys 2")));
    QVERIFY(examples.contains(QStringLiteral("sill 3900")));
  }

  void referenceShowsOneStoreyHouseWithAttic() {
    const QString examples = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("examples"));
    QVERIFY(examples.contains(QStringLiteral("One-storey house with attic")));
    QVERIFY(examples.contains(QStringLiteral("gable wall left")));
    QVERIFY(examples.contains(QStringLiteral("sill 3300")));
  }

  void referenceAllowsPolygonPorchFront() {
    const QString examples = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("examples"));
    QVERIFY(examples.contains(QStringLiteral("polygon may use porch front")));
  }

  void referenceShowsUpperBalcony() {
    const QString examples = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("examples"));
    QVERIFY(examples.contains(QStringLiteral("balcony front")));
  }

  void referenceShowsWallFinishChoices() {
    const QString examples = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("examples"));
    QVERIFY(examples.contains(QStringLiteral("finish brick")));
    QVERIFY(examples.contains(QStringLiteral("finish siding")));
  }

  void referenceExplainsWindowMaterialsAndPolygonPorch() {
    const QString materials = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("materials"));
    QVERIFY(materials.contains(QStringLiteral("roof_gray")));
    QVERIFY(materials.contains(QStringLiteral("window_frame")));
    QVERIFY(materials.contains(QStringLiteral("brick_brown")));
    QVERIFY(materials.contains(QStringLiteral("roof_brown")));
    const QString limitations = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("limitations"));
    QVERIFY(limitations.contains(QStringLiteral("porch front")));
    QVERIFY(
        !limitations.contains(QStringLiteral("covered front porch is only")));
  }

  void referenceShowsComponentHouse() {
    QVERIFY(sketchcad::house_ai::valid_house_decl_reference_section(
        "component_house"));
    const QString text = QString::fromStdString(
        sketchcad::house_ai::house_decl_reference_text("component_house"));
    QVERIFY(text.contains(QStringLiteral("component roof.gable_y")));
    const auto compiled = sketchcad::compile_house_declaration(
        text.toStdString());
    QVERIFY2(compiled.ok, compiled.error.c_str());
    QVERIFY(compiled.house.component_root.has_value());
  }

  void componentBaselineBeatsLegacy() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/house-measurements/brown-cottage.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    sketchcad::house_ai::HouseMeasurementBrief brief;
    std::string error;
    QVERIFY2(sketchcad::house_ai::parse_house_measurements(object, &brief,
                                                            &error),
             error.c_str());
    const std::string declaration =
        sketchcad::house_ai::house_declaration_from_measurements(brief);
    const sketchcad::house_ai::HouseComponentEval baseline =
        sketchcad::house_ai::evaluate_component_declaration(declaration, brief);
    QVERIFY2(baseline.compiles, baseline.error.c_str());
    QVERIFY(baseline.component_instances > 0);
    QVERIFY(baseline.component_roofs > 0);
    QVERIFY(baseline.dimensions_checked);
    QVERIFY(baseline.dimensions_match);
    const std::string legacy =
        sketchcad::house_ai::house_decl_reference_text("gable_carport");
    const sketchcad::house_ai::HouseComponentEval legacy_eval =
        sketchcad::house_ai::evaluate_component_declaration(legacy, brief);
    QVERIFY2(legacy_eval.compiles, legacy_eval.error.c_str());
    QVERIFY(legacy_eval.component_instances == 0);
    QVERIFY(legacy_eval.component_roofs == 0);
    QVERIFY(legacy_eval.legacy_roof_objects > 0);
    QVERIFY(baseline.component_score > legacy_eval.component_score);
  }

  void componentEvalCountsLegacyRoof() {
    const sketchcad::house_ai::HouseComponentEval eval =
        sketchcad::house_ai::evaluate_component_declaration(
            sketchcad::house_ai::house_decl_reference_text("gable_carport"));
    QVERIFY2(eval.compiles, eval.error.c_str());
    QVERIFY(eval.component_instances == 0);
    QVERIFY(eval.component_roofs == 0);
    QVERIFY(eval.legacy_roof_objects > 0);
    QVERIFY(eval.component_score == 0.2);
  }

  void componentEvalDimensions() {
    sketchcad::house_ai::HouseMeasurementBrief brief;
    brief.width = 5000.0;
    brief.depth = 6000.0;
    brief.wall_height = 3000.0;
    brief.storeys = 1;
    brief.roof_kind = "hip";
    brief.roof_rise = 1400.0;
    const std::string declaration =
        sketchcad::house_ai::house_declaration_from_measurements(brief);
    const sketchcad::house_ai::HouseComponentEval eval =
        sketchcad::house_ai::evaluate_component_declaration(declaration, brief);
    QVERIFY2(eval.compiles, eval.error.c_str());
    QVERIFY(eval.dimensions_checked);
    QVERIFY(eval.dimensions_match);
    QVERIFY(eval.component_roofs > 0);
    QVERIFY(eval.legacy_roof_objects == 0);
  }

  void componentOnlyBaselineFromMeasurements() {
    sketchcad::house_ai::HouseMeasurementBrief brief;
    brief.width = 6000.0;
    brief.depth = 8000.0;
    brief.wall_height = 3000.0;
    brief.storeys = 1;
    brief.roof_kind = "gable";
    brief.roof_rise = 1400.0;
    brief.roof_overhang = 400.0;
    brief.facade = "siding";
    brief.window_count = 2;
    brief.window_width = 1300.0;
    brief.window_height = 1200.0;
    brief.door_count = 1;
    brief.door_width = 950.0;
    brief.door_height = 2050.0;
    const std::string declaration =
        sketchcad::house_ai::house_declaration_from_measurements(brief);
    QVERIFY(declaration.find("footprint") == std::string::npos);
    QVERIFY(declaration.find("walls height") == std::string::npos);
    QVERIFY(declaration.find("window front") == std::string::npos);
    QVERIFY(declaration.find("component house.shell") != std::string::npos);
    QVERIFY(declaration.find("component window.standard") != std::string::npos);
    QVERIFY(declaration.find("component door.standard") != std::string::npos);
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
    QVERIFY(compiled.house.levels.empty());
    const auto eval = sketchcad::house_ai::evaluate_component_declaration(
        declaration, brief);
    QVERIFY2(eval.compiles, eval.error.c_str());
    QVERIFY(eval.dimensions_checked);
    QVERIFY(eval.dimensions_match);
    QVERIFY(eval.component_roofs > 0);
    QVERIFY(eval.legacy_roof_objects == 0);
    QCOMPARE(eval.windows, 2);
    QCOMPARE(eval.doors, 1);
  }

  void generatesComponentHouseFromMeasurements() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/house-measurements/brown-cottage.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    sketchcad::house_ai::HouseMeasurementBrief brief;
    std::string error;
    QVERIFY2(sketchcad::house_ai::parse_house_measurements(object, &brief,
                                                            &error),
             error.c_str());
    const std::string declaration =
        sketchcad::house_ai::house_declaration_from_measurements(brief);
    QVERIFY(declaration.find("component roof.gable_y") != std::string::npos);
    QVERIFY(declaration.find("component house.shell") != std::string::npos);
    QVERIFY(declaration.find("material wall wood_honey") != std::string::npos);
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
    QVERIFY(compiled.house.component_root.has_value());
  }

  void generatesHipHouseFromMeasurements() {
    QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
               QStringLiteral("/examples/house-measurements/photo-house-reference.json"));
    QVERIFY(file.open(QIODevice::ReadOnly));
    const QJsonObject object = QJsonDocument::fromJson(file.readAll()).object();
    sketchcad::house_ai::HouseMeasurementBrief brief;
    std::string error;
    QVERIFY2(sketchcad::house_ai::parse_house_measurements(object, &brief,
                                                            &error),
             error.c_str());
    const std::string declaration =
        sketchcad::house_ai::house_declaration_from_measurements(brief);
    QVERIFY(declaration.find("component roof.hip") != std::string::npos);
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
  }

  void rejectsUnsupportedMeasurement() {
    sketchcad::house_ai::HouseMeasurementBrief brief;
    brief.width = 0.0;
    QVERIFY(
        sketchcad::house_ai::house_declaration_from_measurements(brief).empty());
  }

  void measurementToolSchema() {
    for (const std::string& schema_text :
         {sketchcad::house_ai::details_tool_schema_json(),
          sketchcad::house_ai::house_plan_tool_schema_json()}) {
      const QJsonObject root =
          QJsonDocument::fromJson(
              QByteArray::fromStdString(schema_text))
              .object();
      const QJsonArray tools = root.value(QStringLiteral("tools")).toArray();
      bool found = false;
      for (const QJsonValue& tool : tools) {
        const QJsonObject tool_object = tool.toObject();
        if (tool_object.value(QStringLiteral("name")).toString() !=
            QStringLiteral("set_house_measurements"))
          continue;
        found = true;
        const QJsonObject parameters =
            tool_object.value(QStringLiteral("parameters")).toObject();
        const QJsonArray required =
            parameters.value(QStringLiteral("required")).toArray();
        for (const QString& field :
             {QStringLiteral("width"), QStringLiteral("depth"),
              QStringLiteral("storeys"), QStringLiteral("wall_height")}) {
          QVERIFY(required.contains(field));
        }
      }
      QVERIFY(found);
      QVERIFY(schema_text.find("build_house_from_measurements") !=
              std::string::npos);
    }
  }

  void parsesMeasurementFixtures() {
    for (const char* name : {"photo-house-reference.json", "brown-cottage.json"}) {
      QFile file(QStringLiteral(SKETCHCAD_SOURCE_DIR) +
                 QStringLiteral("/examples/house-measurements/") +
                 QString::fromLatin1(name));
      QVERIFY2(file.open(QIODevice::ReadOnly), name);
      const QJsonObject object =
          QJsonDocument::fromJson(file.readAll()).object();
      sketchcad::house_ai::HouseMeasurementBrief brief;
      std::string error;
      QVERIFY2(sketchcad::house_ai::parse_house_measurements(
                   object, &brief, &error),
               qPrintable(QString::fromStdString(error)));
      QVERIFY(brief.width > 0.0);
      QVERIFY(brief.depth > 0.0);
      QVERIFY(brief.wall_height > 0.0);
      QVERIFY(brief.storeys >= 1);
      QVERIFY(!brief.roof_kind.empty());
    }
  }

  void rejectsInvalidMeasurements() {
    auto valid = [] {
      QJsonObject roof;
      roof[QStringLiteral("kind")] = QStringLiteral("gable");
      QJsonObject object;
      object[QStringLiteral("width")] = 5000.0;
      object[QStringLiteral("depth")] = 6000.0;
      object[QStringLiteral("storeys")] = 1.0;
      object[QStringLiteral("wall_height")] = 3000.0;
      object[QStringLiteral("roof")] = roof;
      return object;
    };
    auto rejects = [&](const QJsonObject& object) {
      sketchcad::house_ai::HouseMeasurementBrief brief;
      std::string error;
      return !sketchcad::house_ai::parse_house_measurements(object, &brief,
                                                             &error);
    };
    QJsonObject negative = valid();
    negative[QStringLiteral("width")] = -1.0;
    QVERIFY(rejects(negative));
    QJsonObject bad_storeys = valid();
    bad_storeys[QStringLiteral("storeys")] = 0.0;
    QVERIFY(rejects(bad_storeys));
    QJsonObject bad_roof = valid();
    QJsonObject roof = bad_roof.value(QStringLiteral("roof")).toObject();
    roof[QStringLiteral("kind")] = QStringLiteral("dome");
    bad_roof[QStringLiteral("roof")] = roof;
    QVERIFY(rejects(bad_roof));
    QJsonObject bad_facade = valid();
    bad_facade[QStringLiteral("facade")] = QStringLiteral("glass");
    QVERIFY(rejects(bad_facade));
    QJsonObject bad_confidence = valid();
    bad_confidence[QStringLiteral("confidence")] = 2.0;
    QVERIFY(rejects(bad_confidence));
    QJsonObject extra = valid();
    extra[QStringLiteral("unknown")] = 1.0;
    QVERIFY(rejects(extra));
  }

  void rendersTopDownPlanWithWalls() {
    QJsonObject floor;
    floor[QStringLiteral("width")] = 12000.0;
    floor[QStringLiteral("depth")] = 8000.0;
    floor[QStringLiteral("height")] = 3000.0;
    QJsonArray walls;
    for (const QJsonObject& wall :
         {QJsonObject{{QStringLiteral("x0"), 0.0},
                      {QStringLiteral("y0"), 2500.0},
                      {QStringLiteral("x1"), 0.0},
                      {QStringLiteral("y1"), 8000.0}},
          QJsonObject{{QStringLiteral("x0"), 0.0},
                      {QStringLiteral("y0"), 8000.0},
                      {QStringLiteral("x1"), 12000.0},
                      {QStringLiteral("y1"), 8000.0}},
          QJsonObject{{QStringLiteral("x0"), 12000.0},
                      {QStringLiteral("y0"), 8000.0},
                      {QStringLiteral("x1"), 12000.0},
                      {QStringLiteral("y1"), 0.0}},
          QJsonObject{{QStringLiteral("x0"), 12000.0},
                      {QStringLiteral("y0"), 0.0},
                      {QStringLiteral("x1"), 4500.0},
                      {QStringLiteral("y1"), 0.0}},
          QJsonObject{{QStringLiteral("x0"), 4500.0},
                      {QStringLiteral("y0"), 0.0},
                      {QStringLiteral("x1"), 4500.0},
                      {QStringLiteral("y1"), 2500.0}},
          QJsonObject{{QStringLiteral("x0"), 4500.0},
                      {QStringLiteral("y0"), 2500.0},
                      {QStringLiteral("x1"), 0.0},
                      {QStringLiteral("y1"), 2500.0}}}) {
      walls.append(wall);
    }
    floor[QStringLiteral("walls")] = walls;
    QJsonObject plan;
    plan[QStringLiteral("floors")] = QJsonArray{floor};
    const QImage image = sketchcad::house_ai::render_plan_image(plan, 512);
    QVERIFY(!image.isNull());
    QCOMPARE(image.size(), QSize(512, 512));
    int dark = 0;
    for (int y = 0; y < image.height(); ++y) {
      for (int x = 0; x < image.width(); ++x) {
        if (qGray(image.pixel(x, y)) < 90) ++dark;
      }
    }
    QVERIFY(dark > 100);
    QVERIFY(sketchcad::house_ai::plan_image_data_url(plan, 256).startsWith(
        QStringLiteral("data:image/png;base64,")));
  }


  void componentCarportReferenceCompiles() {
    const std::string declaration =
        sketchcad::house_ai::house_decl_reference_text("component_carport");
    QVERIFY(declaration.find("component roof.gable_carport") !=
            std::string::npos);
    QVERIFY(declaration.find("component glazing.panel") != std::string::npos);
    QVERIFY(declaration.find("component scene.") == std::string::npos);
    QVERIFY(declaration.find("component site.paving") != std::string::npos);
    QVERIFY(declaration.find("front_path") == std::string::npos);
    QVERIFY(sketchcad::house_ai::house_decl_reference_text("materials")
                .find("grass_green") != std::string::npos);
    QVERIFY(declaration.find("footprint") == std::string::npos);
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
    QVERIFY(compiled.house.levels.empty());
    bool carport = false;
    for (const auto& child : compiled.house.component_root->children)
      carport = carport || child.component_id == "roof.gable_carport";
    QVERIFY(carport);
  }

  void componentLReferenceCompiles() {
    const std::string declaration =
        sketchcad::house_ai::house_decl_reference_text("component_l");
    QVERIFY(declaration.find("component house.shell_l") != std::string::npos);
    QVERIFY(declaration.find("notch_width") != std::string::npos);
    QVERIFY(declaration.find("footprint") == std::string::npos);
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
    QVERIFY(compiled.house.levels.empty());
  }

  void componentOnlyReferenceCompiles() {
    const std::string declaration =
        sketchcad::house_ai::house_decl_reference_text("component_only");
    const auto compiled = sketchcad::compile_house_declaration(declaration);
    QVERIFY2(compiled.ok, compiled.error.c_str());
    QVERIFY(compiled.house.levels.empty());
    QVERIFY(compiled.house.component_root.has_value());
    bool anchored = false;
    for (const auto& child : compiled.house.component_root->children)
      anchored = anchored || child.anchor == "roof_support";
    QVERIFY(anchored);
  }

  void referenceSchemaListsComponentSections() {
    const QString schema = QString::fromStdString(
        sketchcad::house_ai::house_plan_tool_schema_json());
    QVERIFY(schema.contains(QStringLiteral("component_only")));
    QVERIFY(schema.contains(QStringLiteral("component_house")));
    QVERIFY(schema.contains(QStringLiteral("component_carport")));
    QVERIFY(schema.contains(QStringLiteral("component_l")));
    QVERIFY(schema.contains(QStringLiteral("components")));
  }
};

QTEST_MAIN(HouseAiPlanTest)
#include "house_ai_plan_test.moc"
