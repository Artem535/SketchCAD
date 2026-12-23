#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <filesystem>
#include <string>
#include <variant>

#include "house/house_component_audit.h"
#include "sketchcad/house_component.h"
#include "sketchcad/house_declarative.h"

namespace sketchcad {
namespace {

const std::filesystem::path kLibraryRoot =
    std::filesystem::path(SKETCHCAD_SOURCE_DIR) / "house-components";

HouseComponentLibrary load_library() {
  const auto loaded = load_house_component_library(kLibraryRoot);
  EXPECT_TRUE(std::holds_alternative<HouseComponentLibrary>(loaded))
      << std::get<HouseComponentError>(loaded).message;
  if (const auto* library = std::get_if<HouseComponentLibrary>(&loaded))
    return *library;
  return {};
}

TEST(HouseComponentAuditTest, AuditsValidComponentProject) {
  const auto compiled = compile_house_declaration(R"(
house "audit"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_trimmed 1.0.0 as main_roof at 0 0 3000
component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim anchor trim
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseComponentAudit audit =
      audit_house_components(compiled.house, load_library());
  ASSERT_TRUE(audit.ok) << audit.error;
  EXPECT_EQ(audit.instances, 2);
  EXPECT_EQ(audit.anchored_instances, 1);
  EXPECT_EQ(audit.unique_components, 2);
  EXPECT_TRUE(audit.has_bounds);
  for (const double value : audit.min) EXPECT_TRUE(std::isfinite(value));
  for (const double value : audit.max) EXPECT_TRUE(std::isfinite(value));
}

TEST(HouseComponentAuditTest, ReportsUnknownComponent) {
  const auto compiled = compile_house_declaration(R"(
house "audit-missing"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.missing 1.0.0 as main_roof
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseComponentAudit audit =
      audit_house_components(compiled.house, load_library());
  EXPECT_FALSE(audit.ok);
  EXPECT_NE(audit.error.find("unknown component"), std::string::npos);
}

TEST(HouseComponentAuditTest, ReportsUnknownAnchor) {
  const auto compiled = compile_house_declaration(R"(
house "audit-anchor"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_trimmed 1.0.0 as main_roof
component roof.trim_gable_y 1.0.0 as main_trim in main_roof use trim anchor missing
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseComponentAudit audit =
      audit_house_components(compiled.house, load_library());
  EXPECT_FALSE(audit.ok);
  EXPECT_NE(audit.error.find("unknown anchor"), std::string::npos);
}

TEST(HouseComponentAuditTest, LegacyProjectIsValidWithoutComponents) {
  const auto compiled = compile_house_declaration(R"(
house "audit-legacy"
units mm
footprint 5000 6000
walls height 3000 thickness 250 finish plaster
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseComponentAudit audit =
      audit_house_components(compiled.house, load_library());
  EXPECT_TRUE(audit.ok);
  EXPECT_EQ(audit.instances, 0);
  EXPECT_FALSE(audit.has_bounds);
  ASSERT_EQ(audit.warnings.size(), 1u);
  EXPECT_EQ(audit.warnings.front(), "no_components");
}

TEST(HouseComponentAuditTest, IsDeterministic) {
  const auto compiled = compile_house_declaration(R"(
house "audit-deterministic"
units mm
footprint 6000 8000
walls height 3000 thickness 250 finish plaster
component roof.gable_y 1.0.0 as main_roof at 0 0 3000 set width 6000
)");
  ASSERT_TRUE(compiled.ok) << compiled.error;
  const HouseComponentLibrary library = load_library();
  const HouseComponentAudit first = audit_house_components(compiled.house, library);
  const HouseComponentAudit second =
      audit_house_components(compiled.house, library);
  EXPECT_EQ(first.ok, second.ok);
  EXPECT_EQ(first.instances, second.instances);
  EXPECT_EQ(first.unique_components, second.unique_components);
  EXPECT_EQ(first.min, second.min);
  EXPECT_EQ(first.max, second.max);
}

TEST(HouseComponentAuditTest, BuildsHundredRepeatedInstances) {
  HouseComponentInstance root;
  root.id = "house";
  for (int index = 0; index < 100; ++index) {
    HouseComponentInstance child;
    child.id = "roof_" + std::to_string(index);
    child.use = child.id;
    child.component_id = "roof.gable_y";
    child.version = "1.0.0";
    child.translation = {index * 100.0, 0.0, 3000.0};
    root.children.push_back(child);
  }
  HouseProject project;
  HouseLevel level;
  level.height = 3000.0;
  level.wall_thickness = 250.0;
  project.levels.push_back(level);
  project.component_root = root;
  const HouseComponentLibrary library = load_library();
  const auto start = std::chrono::steady_clock::now();
  const HouseComponentAudit audit = audit_house_components(project, library);
  const auto elapsed = std::chrono::duration<double>(
                           std::chrono::steady_clock::now() - start)
                           .count();
  ASSERT_TRUE(audit.ok) << audit.error;
  EXPECT_EQ(audit.instances, 100);
  EXPECT_LT(elapsed, 15.0);
}

}  // namespace
}  // namespace sketchcad
