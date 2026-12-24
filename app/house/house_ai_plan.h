#pragma once

#include <QImage>
#include <QJsonObject>
#include <QString>

#include <string>

namespace sketchcad::house_ai {

constexpr const char* kHousePlanObjectTool = "place_house_object";
constexpr const char* kHouseDeclarationTool = "set_house_declaration";
constexpr const char* kHouseModelTool = "set_house_model";
constexpr const char* kHouseScriptObjectTool = "place_house_script_object";
constexpr const char* kHouseMeasurementsTool = "set_house_measurements";
constexpr const char* kHouseBuildFromMeasurementsTool = "build_house_from_measurements";

// Keeps only plan geometry/roof fields. Details are requested in later steps.
QJsonObject plan_only_json(const QJsonObject& arguments);

// Plan-stage schema: set_facade_parameters plus the complete house-decl tool.
std::string house_plan_tool_schema_json();

// Details schema: set_facade_parameters, typed library objects and house-decl.
std::string details_tool_schema_json();

// Overwrites provided fields in the current plan and keeps fields that are not
// present, so later tool calls may change any plan or detail field.
QJsonObject merge_detail_json(const QJsonObject& plan,
                              const QJsonObject& details);

// Schematic top-down plan, used as the image sent back to the model.
QImage render_plan_image(const QJsonObject& plan, int size = 768);
QString plan_image_data_url(const QJsonObject& plan, int size = 768);

}  // namespace sketchcad::house_ai
