#include "galaxy_speaker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "font_outline.h"
#include "image_regions.h"
#include "sketchcad/assembly_geometry.h"
#include "sketchcad/part_definition.h"
#include "sketchcad/part_rebuild.h"
#include "sketchcad/project_io.h"
#include "sketchcad/script_rebuild.h"
#include "sketchcad/shape_export.h"
#include "sketchcad/sketch_fill.h"
#include "sketchcad/sketch_offset.h"
#include "sketchcad/sketch_profile.h"

namespace galaxy {
namespace {

using namespace sketchcad;

constexpr double kLeftX = -225.0;
constexpr double kRightX = 15.0;
constexpr double kSpeakerWidth = 210.0;
constexpr double kSpeakerHeight = 210.0;
constexpr double kSectionDepth = 150.0;
constexpr double kBaffleThickness = 12.0;
constexpr double kInlayDepth = 1.8;
constexpr double kInlayClearance = 0.2;
constexpr double kGalaxyWidth = 120.0;
constexpr double kStarWidth = 70.0;
constexpr double kGrilleBase = 210.0;
constexpr double kGrilleTop = 205.0;
constexpr double kGrilleThickness = 6.0;
constexpr double kGrilleSideInset = 10.0;
constexpr double kGrilleBottomInset = 10.0;
constexpr double kGrilleTopBand = 60.0;
constexpr double kGrilleRedesignSideInset = 3.0;
constexpr double kGrilleRedesignTopInset = 3.0;
constexpr double kGrilleRedesignBottomInset = 3.0;
constexpr double kGrilleRedesignNotchWidth = 80.0;
// Keep the wordmark at its previous low centre while the honeycomb gains the
// bottom corners around it.
constexpr double kGrilleWordmarkCenterY = -kGrilleTop / 2.0 + 15.0;
constexpr double kPlaqueWidth = 110.0;
constexpr double kPlaqueHeight = 28.0;
constexpr double kPlaqueCenterY = 80.0;
constexpr double kWordmarkHeight = 14.0;
constexpr double kHoneycombCell = 8.0;
constexpr double kHoneycombWall = 1.6;
constexpr double kHoneycombMargin = 3.0;
// Denser pattern for the final assembly; the historical one-part grille (#172)
// above keeps the original 8/1.6/3 parameters.
constexpr double kFinalHoneycombCell = 6.0;
constexpr double kFinalHoneycombWall = 1.2;
constexpr double kFinalHoneycombMargin = 2.0;
constexpr char kMainColor[] = "#E9E7E2FF";
constexpr char kDecorColor[] = "#18181BFF";

struct SpeakerBodies {
  FeatureId section1 = 0;
  FeatureId section2 = 0;
  FeatureId baffle = 0;
  FeatureId port = 0;
  double x = 0;
};

struct Builder {
  FeatureId next_id = 1;
  std::vector<PartFeature> features;
  std::vector<NamedBody> named;
  int inlay_bodies = 0;
  int pocket_count = 0;
  int honeycomb_cells = 0;
  int grille_bodies = 0;

  template <typename Operation>
  FeatureId add(Operation operation, std::string layer = "main") {
    const FeatureId id = next_id++;
    features.push_back({id, std::move(operation), std::move(layer)});
    return id;
  }

  void name_body(FeatureId id, const QString& name, const QString& layer) {
    named.push_back({id, name, layer});
  }
};

std::optional<QString> read_text(const QString& path) {
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) return std::nullopt;
  const QByteArray bytes = file.readAll();
  if (bytes.isEmpty()) return std::nullopt;
  return QString::fromUtf8(bytes);
}

std::optional<Sketch> region_sketch(const TraceContours& region) {
  Sketch sketch;
  if (!sketch.create_spline(region.outer, true)) return std::nullopt;
  for (const auto& hole : region.holes)
    if (!sketch.create_spline(hole, true)) return std::nullopt;
  return sketch;
}

std::optional<Sketch> combined_sketch(
    const std::vector<TraceContours>& regions) {
  Sketch sketch;
  for (const auto& region : regions) {
    if (!sketch.create_spline(region.outer, true)) return std::nullopt;
    for (const auto& hole : region.holes)
      if (!sketch.create_spline(hole, true)) return std::nullopt;
  }
  return sketch;
}

void translate_sketch(Sketch& sketch, double dx, double dy) {
  std::vector<std::pair<EntityId, Position>> updates;
  for (const auto& [id, entity] : sketch.entities()) {
    if (const auto* point = std::get_if<SketchPoint>(&entity))
      updates.push_back({id, {point->position.x + dx, point->position.y + dy}});
  }
  for (const auto& [id, position] : updates) sketch.update_point(id, position);
}

std::optional<std::array<double, 4>> sketch_bounds(const Sketch& sketch) {
  bool first = true;
  std::array<double, 4> bounds{};
  for (const auto& [id, entity] : sketch.entities()) {
    const auto* point = std::get_if<SketchPoint>(&entity);
    if (!point) continue;
    const auto& p = point->position;
    if (first) {
      bounds = {p.x, p.y, p.x, p.y};
      first = false;
    } else {
      bounds[0] = std::min(bounds[0], p.x);
      bounds[1] = std::min(bounds[1], p.y);
      bounds[2] = std::max(bounds[2], p.x);
      bounds[3] = std::max(bounds[3], p.y);
    }
  }
  if (first) return std::nullopt;
  return bounds;
}

FixedPlane side_plane(double x, double y_center, double z_center,
                      bool right_side) {
  FixedPlane plane;
  plane.origin = {x, y_center, z_center};
  plane.normal = right_side ? std::array<double, 3>{1, 0, 0}
                            : std::array<double, 3>{-1, 0, 0};
  plane.x_axis = right_side ? std::array<double, 3>{0, 0, -1}
                            : std::array<double, 3>{0, 0, 1};
  return plane;
}

FixedPlane grille_plane(const std::array<double, 3>& origin,
                        const std::array<double, 3>& normal,
                        const std::array<double, 3>& x_axis) {
  FixedPlane plane;
  plane.origin = origin;
  plane.normal = normal;
  plane.x_axis = x_axis;
  return plane;
}

Sketch rectangle_sketch(double center_x, double center_y, double width,
                        double height) {
  Sketch sketch;
  sketch.create_rectangle({center_x - width / 2.0, center_y - height / 2.0},
                          width, height);
  return sketch;
}

std::optional<Sketch> polygon_sketch(const std::vector<Position>& points) {
  if (points.size() < 3) return std::nullopt;
  Sketch sketch;
  std::vector<EntityId> ids;
  ids.reserve(points.size());
  for (const Position& point : points) {
    const auto id = sketch.create_point(point);
    if (!id) return std::nullopt;
    ids.push_back(*id);
  }
  for (std::size_t index = 0; index < ids.size(); ++index) {
    if (!sketch.create_line(ids[index], ids[(index + 1) % ids.size()]))
      return std::nullopt;
  }
  return sketch;
}

std::optional<QString> make_assembly_script(const QString& base,
                                            QString* out) {
  const QString marker = QStringLiteral(
      "// ------------------------------------------------------------\n"
      "// Печатная раскладка");
  const int split = base.indexOf(marker);
  if (split < 0)
    return QStringLiteral("В базовом скрипте не найден блок печатной раскладки.");
  QString script = base.left(split);
  script += QStringLiteral(
      "\n// ------------------------------------------------------------\n"
      "// Galaxy pair: две колонки в положении сборки.\n"
      "// Левая имеет x = -225..-15, правая x = 15..225.\n"
      "// ------------------------------------------------------------\n"
      "port_len = 120;\n"
      "translate([-225, 0, 0]) section1();\n"
      "translate([-15, 0, 300]) rotate([0, 180, 0]) section2();\n"
      "translate([-225, 210, 0]) rotate([180, 0, 0]) baffle();\n"
      "translate([-62, 47, 300]) rotate([180, 0, 0]) port_tube();\n"
      "translate([15, 0, 0]) section1();\n"
      "translate([225, 0, 300]) rotate([0, 180, 0]) section2();\n"
      "translate([15, 210, 0]) rotate([180, 0, 0]) baffle();\n"
      "translate([178, 47, 300]) rotate([180, 0, 0]) port_tube();\n");
  *out = script;
  return std::nullopt;
}

std::optional<QString> validate_script(const QString& script, int solids) {
  const auto parsed = parse_script(script.toStdString());
  if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
    return QStringLiteral("Скрипт, строка %1: %2")
        .arg(failure->line)
        .arg(QString::fromStdString(failure->message));
  const auto built = build_script_model(std::get<ScriptProgram>(parsed));
  if (const auto* failure = std::get_if<ScriptFailure>(&built))
    return QStringLiteral("Скрипт: %1")
        .arg(QString::fromStdString(failure->message));
  const int count = int(std::get<ScriptBuild>(built).solids.size());
  if (count != solids)
    return QStringLiteral("Ожидалось тел из скрипта: %1, получено %2.")
        .arg(solids)
        .arg(count);
  return std::nullopt;
}

std::optional<QString> add_panel(Builder& builder, FeatureId& target_body,
                                 const FixedPlane& plane,
                                 const std::vector<TraceContours>& regions,
                                 const QString& label,
                                 const QString& kind) {
  const SketchSupport support = SketchSupport::fixed_plane(plane);
  const auto combined = combined_sketch(regions);
  if (!combined)
    return QStringLiteral("%1: не удалось построить общий контур.").arg(label);
  const auto offset = offset_sketch(*combined, kInlayClearance,
                                    OffsetJoin::kRound);
  if (const auto* error = std::get_if<std::string>(&offset))
    return QStringLiteral("%1: смещение контура не построилось: %2")
        .arg(label, QString::fromStdString(*error));
  const FeatureId offset_sketch_id =
      builder.add(PartSketch{std::get<Sketch>(offset), support}, "main");
  int number = 0;
  for (const auto& region : regions) {
    ++number;
    const auto sketch = region_sketch(region);
    if (!sketch)
      return QStringLiteral("%1: контур %2 содержит слишком много точек.")
          .arg(label)
          .arg(number);
    const FeatureId sketch_id =
        builder.add(PartSketch{*sketch, support}, "decor");
    const FeatureId body_id = builder.add(
        PartExtrusion{sketch_id, Length{kInlayDepth}, true, true}, "decor");
    builder.name_body(body_id,
                      QStringLiteral("%1 %2 %3").arg(label, kind).arg(number),
                      QStringLiteral("decor"));
    ++builder.inlay_bodies;
  }
  const FeatureId cut_id = builder.add(
      PartBoundedCut{offset_sketch_id, target_body, Length{kInlayDepth}},
      "main");
  target_body = cut_id;
  ++builder.pocket_count;
  return std::nullopt;
}

struct GrilleFeatureIds {
  FeatureId grille = 0;
  FeatureId plaque = 0;
  int honeycomb_cells = 0;
  int pocket_count = 0;
};

std::optional<QString> add_grille_part(Builder& builder,
                                       const FixedPlane& base_plane,
                                       const FixedPlane& front_plane,
                                       const QString& grille_name,
                                       const QString& plaque_name,
                                       const QString& font_path,
                                       GrilleFeatureIds* out) {
  const SketchSupport base_support = SketchSupport::fixed_plane(base_plane);
  const SketchSupport front_support = SketchSupport::fixed_plane(front_plane);

  // Local origin: base square 210x210 in XY at z = 0, extruded along +Z to
  // 205x205 at z = 6. The side profile is the truncated pyramid.
  const Sketch base = rectangle_sketch(0.0, 0.0, kGrilleBase, kGrilleBase);
  const FeatureId base_id = builder.add(PartSketch{base, base_support}, "main");
  const FeatureId grille_id = builder.add(
      PartExtrusion{base_id, Length{kGrilleThickness}, false, true,
                    kGrilleTop / kGrilleBase},
      "main");

  // Honeycomb front zone: 10 mm side/bottom frame, 60 mm top band.
  const double half = kGrilleTop / 2.0 - kGrilleSideInset;
  const double bottom = -kGrilleTop / 2.0 + kGrilleBottomInset;
  const double top = kGrilleTop / 2.0 - kGrilleTopBand;
  const double zone_center_y = (bottom + top) / 2.0;
  const double zone_height = top - bottom;
  const Sketch perforation =
      rectangle_sketch(0.0, zone_center_y, 2.0 * half, zone_height);
  builder.add(PartSketch{perforation, front_support}, "main");
  const HoneycombFillParams honeycomb{kHoneycombCell, kHoneycombWall,
                                      kHoneycombMargin, false};
  const std::vector<EntityId> no_seeds;
  const auto filled = honeycomb_fill(perforation, no_seeds, honeycomb);
  if (!filled)
    return QStringLiteral("Соты не помещаются в область решётки.");
  const int cells = int(analyze_profiles(*filled).faces.size());
  builder.honeycomb_cells += cells;
  const FeatureId fill_id =
      builder.add(PartSketch{*filled, front_support}, "main");
  FeatureId current_grille =
      builder.add(PartThroughCut{fill_id, grille_id}, "main");

  // Flush plaque inlay on the 205x205 front face.
  const Sketch plaque = rectangle_sketch(0.0, kPlaqueCenterY, kPlaqueWidth,
                                         kPlaqueHeight);
  const FeatureId plaque_id =
      builder.add(PartSketch{plaque, front_support}, "decor");
  const auto plaque_offset =
      offset_sketch(plaque, kInlayClearance, OffsetJoin::kRound);
  if (const auto* error = std::get_if<std::string>(&plaque_offset))
    return QStringLiteral("Контур таблички не сместился: %1")
        .arg(QString::fromStdString(*error));
  const FeatureId pocket_id = builder.add(
      PartSketch{std::get<Sketch>(plaque_offset), front_support}, "main");
  current_grille = builder.add(
      PartBoundedCut{pocket_id, current_grille, Length{kInlayDepth}}, "main");
  const FeatureId plaque_body = builder.add(
      PartExtrusion{plaque_id, Length{kInlayDepth}, true, true}, "decor");

  auto wordmark = font_text_sketch(font_path, QStringLiteral("Galaxy"),
                                   kWordmarkHeight);
  if (!wordmark)
    return QStringLiteral("Шрифт %1 не прочитан или текст не построен.")
        .arg(font_path);
  translate_sketch(*wordmark, 0.0, kPlaqueCenterY);
  const auto wordmark_bounds = sketch_bounds(*wordmark);
  if (!wordmark_bounds ||
      (*wordmark_bounds)[0] < -kPlaqueWidth / 2.0 + 2.0 ||
      (*wordmark_bounds)[2] > kPlaqueWidth / 2.0 - 2.0 ||
      (*wordmark_bounds)[1] <
          kPlaqueCenterY - kPlaqueHeight / 2.0 + 2.0 ||
      (*wordmark_bounds)[3] >
          kPlaqueCenterY + kPlaqueHeight / 2.0 - 2.0)
    return QStringLiteral("Надпись Galaxy не помещается в табличку.");
  const FeatureId wordmark_id =
      builder.add(PartSketch{*wordmark, front_support}, "decor");
  const FeatureId final_plaque =
      builder.add(PartThroughCut{wordmark_id, plaque_body}, "decor");

  builder.name_body(current_grille, grille_name, QStringLiteral("main"));
  builder.name_body(final_plaque, plaque_name, QStringLiteral("decor"));
  ++builder.grille_bodies;
  ++builder.inlay_bodies;
  ++builder.pocket_count;
  if (out) {
    out->grille = current_grille;
    out->plaque = final_plaque;
    out->honeycomb_cells = cells;
    out->pocket_count = 1;
  }
  return std::nullopt;
}

std::optional<QString> add_base_names(Builder& builder,
                                      const SpeakerBodies& left,
                                      const SpeakerBodies& right) {
  builder.name_body(left.section1, QStringLiteral("L Section 1"),
                    QStringLiteral("main"));
  builder.name_body(left.section2, QStringLiteral("L Section 2"),
                    QStringLiteral("main"));
  builder.name_body(left.baffle, QStringLiteral("L Baffle"),
                    QStringLiteral("main"));
  builder.name_body(left.port, QStringLiteral("L Port 120"),
                    QStringLiteral("main"));
  builder.name_body(right.section1, QStringLiteral("R Section 1"),
                    QStringLiteral("main"));
  builder.name_body(right.section2, QStringLiteral("R Section 2"),
                    QStringLiteral("main"));
  builder.name_body(right.baffle, QStringLiteral("R Baffle"),
                    QStringLiteral("main"));
  builder.name_body(right.port, QStringLiteral("R Port 120"),
                    QStringLiteral("main"));
  return std::nullopt;
}

QString safe_name(QString name) {
  for (QChar& c : name) {
    if (!(c.isLetterOrNumber() || c == QLatin1Char('-'))) c = QLatin1Char('_');
  }
  while (name.contains(QStringLiteral("__")))
    name.replace(QStringLiteral("__"), QStringLiteral("_"));
  return name;
}

const PartLayer* layer_for(const PartDefinition& definition,
                           const std::string& name) {
  for (const auto& layer : definition.layers)
    if (layer.name == name) return &layer;
  return nullptr;
}


std::optional<QString> base_script_definitions(const QString& base) {
  const QString marker = QStringLiteral(
      "// ------------------------------------------------------------\n"
      "// Печатная раскладка");
  const int split = base.indexOf(marker);
  if (split < 0) return std::nullopt;
  return base.left(split);
}

std::array<QString, 8> base_assembly_calls() {
  return {
      QStringLiteral("translate([-225, 0, 0]) section1();"),
      QStringLiteral(
          "translate([-15, 0, 300]) rotate([0, 180, 0]) section2();"),
      QStringLiteral(
          "translate([-225, 210, 0]) rotate([180, 0, 0]) baffle();"),
      QStringLiteral(
          "translate([-62, 47, 300]) rotate([180, 0, 0]) port_tube();"),
      QStringLiteral("translate([15, 0, 0]) section1();"),
      QStringLiteral(
          "translate([225, 0, 300]) rotate([0, 180, 0]) section2();"),
      QStringLiteral(
          "translate([15, 210, 0]) rotate([180, 0, 0]) baffle();"),
      QStringLiteral(
          "translate([178, 47, 300]) rotate([180, 0, 0]) port_tube();")};
}

QString assembly_script_from_definitions(const QString& definitions) {
  QString script = definitions;
  if (!script.endsWith(QLatin1Char('\n'))) script += QLatin1Char('\n');
  script += QStringLiteral("\nport_len = 120;\n");
  for (const QString& call : base_assembly_calls())
    script += call + QLatin1Char('\n');
  return script;
}

QString local_base_script(const QString& definitions, const QString& call,
                          const std::array<double, 3>& center) {
  const auto number = [](double value) {
    return QString::number(value, 'g', 15);
  };
  QString script = definitions;
  if (!script.endsWith(QLatin1Char('\n'))) script += QLatin1Char('\n');
  script += QStringLiteral("\nport_len = 120;\n");
  script += QStringLiteral("translate([%1, %2, %3]) %4\n")
                .arg(number(-center[0]))
                .arg(number(-center[1]))
                .arg(number(-center[2]))
                .arg(call);
  return script;
}

std::variant<std::vector<std::array<double, 3>>, QString> base_part_centers(
    const QString& assembly_script) {
  const auto parsed = parse_script(assembly_script.toStdString());
  if (const auto* failure = std::get_if<ScriptFailure>(&parsed))
    return QStringLiteral("Скрипт корпуса, строка %1: %2")
        .arg(failure->line)
        .arg(QString::fromStdString(failure->message));
  const auto built = build_script_model(std::get<ScriptProgram>(parsed));
  if (const auto* failure = std::get_if<ScriptFailure>(&built))
    return QStringLiteral("Скрипт корпуса: %1")
        .arg(QString::fromStdString(failure->message));
  const auto& build = std::get<ScriptBuild>(built);
  if (build.solids.size() != 8)
    return QStringLiteral("Ожидалось 8 базовых тел, получено %1.")
        .arg(build.solids.size());
  std::vector<std::array<double, 3>> centers;
  centers.reserve(build.solids.size());
  for (const auto& solid : build.solids) {
    const auto bounds = shape_bounds(solid);
    if (!bounds)
      return QStringLiteral("Не удалось получить габариты базового тела.");
    centers.push_back({((*bounds)[0] + (*bounds)[3]) / 2.0,
                       ((*bounds)[1] + (*bounds)[4]) / 2.0,
                       ((*bounds)[2] + (*bounds)[5]) / 2.0});
  }
  return centers;
}

FixedPlane shifted_plane(const FixedPlane& plane,
                         const std::array<double, 3>& center) {
  FixedPlane shifted = plane;
  for (std::size_t index = 0; index < 3; ++index)
    shifted.origin[index] -= center[index];
  return shifted;
}

std::array<double, 3> cross3(const std::array<double, 3>& a,
                             const std::array<double, 3>& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2],
          a[0] * b[1] - a[1] * b[0]};
}

std::array<double, 3> add3(const std::array<double, 3>& a,
                           const std::array<double, 3>& b) {
  return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
}

std::array<double, 3> sub3(const std::array<double, 3>& a,
                           const std::array<double, 3>& b) {
  return {a[0] - b[0], a[1] - b[1], a[2] - b[2]};
}

std::array<double, 3> rotate_y_vector(const std::array<double, 3>& point,
                                      double degrees) {
  const double radians = degrees * std::numbers::pi_v<double> / 180.0;
  const double c = std::cos(radians);
  const double s = std::sin(radians);
  return {point[0] * c + point[2] * s, point[1],
          -point[0] * s + point[2] * c};
}

using Matrix3 = std::array<std::array<double, 3>, 3>;

Matrix3 rotation_y_matrix(double degrees) {
  const double radians = degrees * std::numbers::pi_v<double> / 180.0;
  const double c = std::cos(radians);
  const double s = std::sin(radians);
  return {{{c, 0, s}, {0, 1, 0}, {-s, 0, c}}};
}

Matrix3 rotation_z_matrix(double degrees) {
  const double radians = degrees * std::numbers::pi_v<double> / 180.0;
  const double c = std::cos(radians);
  const double s = std::sin(radians);
  return {{{c, -s, 0}, {s, c, 0}, {0, 0, 1}}};
}

Matrix3 multiply_matrix(const Matrix3& a, const Matrix3& b) {
  Matrix3 result{};
  for (std::size_t row = 0; row < 3; ++row)
    for (std::size_t column = 0; column < 3; ++column)
      for (std::size_t index = 0; index < 3; ++index)
        result[row][column] += a[row][index] * b[index][column];
  return result;
}

std::array<double, 3> apply_matrix(const Matrix3& matrix,
                                   const std::array<double, 3>& point) {
  std::array<double, 3> result{};
  for (std::size_t row = 0; row < 3; ++row)
    for (std::size_t column = 0; column < 3; ++column)
      result[row] += matrix[row][column] * point[column];
  return result;
}

std::array<double, 3> euler_zyx_degrees(const Matrix3& rotation) {
  const double sine_y = std::clamp(-rotation[2][0], -1.0, 1.0);
  constexpr double kGimbal = 1.0 - 1e-9;
  double x = 0.0;
  double y = 0.0;
  double z = 0.0;
  if (sine_y >= kGimbal) {
    y = std::numbers::pi_v<double> / 2.0;
    z = std::atan2(-rotation[0][1], rotation[0][2]);
  } else if (sine_y <= -kGimbal) {
    y = -std::numbers::pi_v<double> / 2.0;
    z = std::atan2(-rotation[0][1], -rotation[0][2]);
  } else {
    x = std::atan2(rotation[2][1], rotation[2][2]);
    y = std::asin(sine_y);
    z = std::atan2(rotation[1][0], rotation[0][0]);
  }
  const double degrees = 180.0 / std::numbers::pi_v<double>;
  return {x * degrees, y * degrees, z * degrees};
}

struct InlayPlacement {
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
};

InlayPlacement place_inlay(const FixedPlane& plane,
                           const std::array<double, 2>& target_center,
                           double angle_degrees,
                           const std::array<double, 3>& model_center) {
  const double side_angle = plane.normal[0] > 0.0 ? 90.0 : -90.0;
  const Matrix3 rotation = multiply_matrix(
      rotation_y_matrix(side_angle), rotation_z_matrix(angle_degrees));
  const std::array<double, 3> v_axis = cross3(plane.normal, plane.x_axis);
  std::array<double, 3> desired = plane.origin;
  for (std::size_t axis = 0; axis < 3; ++axis)
    desired[axis] += target_center[0] * plane.x_axis[axis] +
                     target_center[1] * v_axis[axis] -
                     (kInlayDepth / 2.0) * plane.normal[axis];
  const auto rotated_center = apply_matrix(rotation, model_center);
  InlayPlacement placement;
  placement.translation = add3(desired, sub3(rotated_center, model_center));
  placement.rotation = euler_zyx_degrees(rotation);
  return placement;
}

TraceContours scale_contours(const TraceContours& region, double scale) {
  const auto scaled_points = [scale](const std::vector<Position>& points) {
    std::vector<Position> result;
    result.reserve(points.size());
    for (const auto& point : points)
      result.push_back(Position{point.x * scale, point.y * scale});
    return result;
  };
  TraceContours result;
  result.outer = scaled_points(region.outer);
  result.holes.reserve(region.holes.size());
  for (const auto& hole : region.holes)
    result.holes.push_back(scaled_points(hole));
  return result;
}

std::vector<Position> transform_points(
    const std::vector<Position>& points, const std::array<double, 2>& center,
    double angle_degrees, const std::array<double, 2>& target) {
  const double radians = angle_degrees * std::numbers::pi_v<double> / 180.0;
  const double c = std::cos(radians);
  const double s = std::sin(radians);
  std::vector<Position> result;
  result.reserve(points.size());
  for (const auto& point : points) {
    const double x = point.x - center[0];
    const double y = point.y - center[1];
    result.push_back(Position{target[0] + x * c - y * s,
                              target[1] + x * s + y * c});
  }
  return result;
}

TraceContours transformed_contours(const TraceContours& region,
                                   const std::array<double, 2>& center,
                                   double angle_degrees,
                                   const std::array<double, 2>& target) {
  TraceContours result;
  result.outer = transform_points(region.outer, center, angle_degrees, target);
  result.holes.reserve(region.holes.size());
  for (const auto& hole : region.holes)
    result.holes.push_back(
        transform_points(hole, center, angle_degrees, target));
  return result;
}

double polygon_area(const std::vector<Position>& points) {
  double sum = 0.0;
  for (std::size_t index = 0; index < points.size(); ++index) {
    const auto& current = points[index];
    const auto& next = points[(index + 1) % points.size()];
    sum += current.x * next.y - next.x * current.y;
  }
  return std::abs(sum) / 2.0;
}

double contour_area(const TraceContours& region) {
  return polygon_area(region.outer);
}

std::optional<QString> add_section_pocket(
    Builder& builder, FeatureId& target, const FixedPlane& plane,
    const std::vector<TraceContours>& regions, const QString& label) {
  const auto combined = combined_sketch(regions);
  if (!combined)
    return QStringLiteral("%1: не удалось построить общий контур.").arg(label);
  const auto offset = offset_sketch(*combined, kInlayClearance,
                                    OffsetJoin::kRound);
  if (const auto* error = std::get_if<std::string>(&offset))
    return QStringLiteral("%1: смещение контура не построилось: %2")
        .arg(label, QString::fromStdString(*error));
  const FeatureId sketch_id = builder.add(
      PartSketch{std::get<Sketch>(offset),
                 SketchSupport::fixed_plane(plane)},
      "main");
  const FeatureId cut_id =
      builder.add(PartBoundedCut{sketch_id, target, Length{kInlayDepth}},
                  "main");
  target = cut_id;
  ++builder.pocket_count;
  return std::nullopt;
}

std::variant<GalaxyModel, QString> finish_galaxy_model(Builder& builder,
                                                       const QString& key) {
  PartDefinition definition;
  definition.features = std::move(builder.features);
  definition.layers = {{"main", kMainColor, true, ""},
                       {"decor", kDecorColor, true, ""}};
  if (!valid_part_definition(definition))
    return QStringLiteral("Модель %1 не прошла валидацию.").arg(key);
  auto rebuilt = rebuild_part(definition);
  if (const auto* failure = std::get_if<PartFailure>(&rebuilt))
    return QStringLiteral("Модель %1: фича %2, код %3.")
        .arg(key)
        .arg(failure->feature)
        .arg(int(failure->reason));
  GalaxyModel model;
  model.key = key;
  model.file_name = key + QStringLiteral(".sketchcad");
  model.definition = std::move(definition);
  model.build = std::get<PartBuild>(std::move(rebuilt));
  std::sort(builder.named.begin(), builder.named.end(),
            [](const NamedBody& a, const NamedBody& b) { return a.id < b.id; });
  model.bodies = std::move(builder.named);
  return model;
}

std::optional<QString> add_inlay_body(Builder& builder,
                                      const TraceContours& region, double dx,
                                      double dy, const QString& name) {
  auto sketch = region_sketch(region);
  if (!sketch) return QStringLiteral("В контуре вставки слишком много точек.");
  translate_sketch(*sketch, dx, dy);
  const FixedPlane plane = grille_plane(
      {0, 0, kInlayDepth / 2.0}, {0, 0, 1}, {1, 0, 0});
  const FeatureId sketch_id = builder.add(
      PartSketch{*sketch, SketchSupport::fixed_plane(plane)}, "decor");
  const FeatureId body_id =
      builder.add(PartExtrusion{sketch_id, Length{kInlayDepth}, true, true},
                  "decor");
  builder.name_body(body_id, name, "decor");
  return std::nullopt;
}

struct InlayModelResult {
  GalaxyModel model;
  std::array<double, 2> region_center{0, 0};
};

std::variant<InlayModelResult, QString> build_inlay_model(
    const TraceContours& region, const QString& key) {
  Builder temporary;
  if (const auto error =
          add_inlay_body(temporary, region, 0.0, 0.0, QStringLiteral("Temp")))
    return *error;
  auto temporary_model = finish_galaxy_model(temporary, QStringLiteral("Temp"));
  if (const auto* error = std::get_if<QString>(&temporary_model))
    return *error;
  const auto& bounds =
      std::get<GalaxyModel>(temporary_model).build.body.bounds;
  const std::array<double, 2> center{
      (bounds[0] + bounds[3]) / 2.0, (bounds[1] + bounds[4]) / 2.0};

  Builder builder;
  if (const auto error = add_inlay_body(builder, region, -center[0],
                                        -center[1], key))
    return *error;
  auto built = finish_galaxy_model(builder, key);
  if (const auto* error = std::get_if<QString>(&built)) return *error;
  InlayModelResult result;
  result.model = std::get<GalaxyModel>(std::move(built));
  result.region_center = center;
  return result;
}

struct StarModelVariant {
  GalaxyModel model;
  TraceContours scaled_region;
  std::array<double, 2> region_center{0, 0};
  double scale = 1.0;
};

std::variant<StarModelVariant, QString> build_star_model_variant(
    const TraceContours& region, double scale, const QString& key) {
  const TraceContours scaled = scale_contours(region, scale);
  auto built = build_inlay_model(scaled, key);
  if (const auto* error = std::get_if<QString>(&built)) return *error;
  auto value = std::get<InlayModelResult>(std::move(built));
  StarModelVariant result;
  result.model = std::move(value.model);
  result.scaled_region = scaled;
  result.region_center = value.region_center;
  result.scale = scale;
  return result;
}

std::variant<GalaxyModel, QString> build_grille_model(const QString& font_path,
                                                      int* honeycomb_cells) {
  Builder builder;
  const FixedPlane base_plane =
      grille_plane({0, 0, 0}, {0, 0, 1}, {1, 0, 0});
  const FixedPlane front_plane =
      grille_plane({0, 0, kGrilleThickness}, {0, 0, 1}, {1, 0, 0});
  const SketchSupport base_support = SketchSupport::fixed_plane(base_plane);
  const SketchSupport front_support = SketchSupport::fixed_plane(front_plane);

  const Sketch base = rectangle_sketch(0.0, 0.0, kGrilleBase, kGrilleBase);
  const FeatureId base_id = builder.add(PartSketch{base, base_support}, "main");
  const FeatureId grille_id = builder.add(
      PartExtrusion{base_id, Length{kGrilleThickness}, false, true,
                    kGrilleTop / kGrilleBase},
      "main");

  // Honeycomb fills almost the whole front face and reaches the lower corners
  // around a local, centred notch reserved for the wordmark. There is no
  // full-width bottom band.
  const double half = kGrilleTop / 2.0 - kGrilleRedesignSideInset;
  const double bottom = -kGrilleTop / 2.0 + kGrilleRedesignBottomInset;
  const double top = kGrilleTop / 2.0 - kGrilleRedesignTopInset;
  const double notch_half = kGrilleRedesignNotchWidth / 2.0;
  const double notch_top =
      kGrilleWordmarkCenterY + kWordmarkHeight / 2.0 + 3.0;
  const std::vector<Position> boundary{
      {-half, bottom},          {-notch_half, bottom},
      {-notch_half, notch_top}, {notch_half, notch_top},
      {notch_half, bottom},     {half, bottom},
      {half, top},              {-half, top}};
  const auto perforation = polygon_sketch(boundary);
  if (!perforation)
    return QStringLiteral("Не удалось построить область сот.");
  builder.add(PartSketch{*perforation, front_support}, "main");
  const HoneycombFillParams honeycomb{kFinalHoneycombCell,
                                      kFinalHoneycombWall,
                                      kFinalHoneycombMargin, false};
  const std::vector<EntityId> no_seeds;
  const auto filled = honeycomb_fill(*perforation, no_seeds, honeycomb);
  if (!filled)
    return QStringLiteral("Соты не помещаются в область решётки.");
  const int cells = int(analyze_profiles(*filled).faces.size());
  builder.honeycomb_cells += cells;
  const FeatureId fill_id =
      builder.add(PartSketch{*filled, front_support}, "main");
  FeatureId current_grille =
      builder.add(PartThroughCut{fill_id, grille_id}, "main");

  // The wordmark is a through-cut directly in the grille. There is no separate
  // plaque body and no pocket.
  auto wordmark = font_text_sketch(font_path, QStringLiteral("Galaxy"),
                                   kWordmarkHeight);
  if (!wordmark)
    return QStringLiteral("Шрифт %1 не прочитан или текст не построен.")
        .arg(font_path);
  translate_sketch(*wordmark, 0.0, kGrilleWordmarkCenterY);
  const auto wordmark_bounds = sketch_bounds(*wordmark);
  const double notch_bottom = -kGrilleTop / 2.0 + kGrilleRedesignBottomInset;
  if (!wordmark_bounds ||
      (*wordmark_bounds)[0] < -notch_half + 2.0 ||
      (*wordmark_bounds)[2] > notch_half - 2.0 ||
      (*wordmark_bounds)[1] < notch_bottom + 2.0 ||
      (*wordmark_bounds)[3] > notch_top - 2.0)
    return QStringLiteral("Надпись Galaxy не помещается в локальный вырез.");
  const FeatureId wordmark_id =
      builder.add(PartSketch{*wordmark, front_support}, "main");
  current_grille =
      builder.add(PartThroughCut{wordmark_id, current_grille}, "main");
  builder.name_body(current_grille, QStringLiteral("Grille"), "main");
  if (honeycomb_cells) *honeycomb_cells = cells;
  return finish_galaxy_model(builder, QStringLiteral("Grille"));
}

enum class SectionSlot {
  kLeftFront,
  kLeftBack,
  kRightFront,
  kRightBack,
};

struct PanelInlay {
  std::size_t model_index = 0;
  QString name;
  std::array<double, 2> center{0, 0};
  double angle_degrees = 0.0;
};

struct PanelSpec {
  QString label;
  SectionSlot slot;
  FixedPlane plane;
  std::vector<TraceContours> pocket_regions;
  std::vector<PanelInlay> inlays;
};

std::variant<GalaxyModel, QString> build_section_model(
    const QString& key, const QString& definitions, const QString& call,
    const std::array<double, 3>& center, const std::vector<PanelSpec>& panels,
    SectionSlot slot) {
  const QString script = local_base_script(definitions, call, center);
  Builder builder;
  FeatureId target =
      builder.add(PartScriptBody{script.toStdString(), 0}, "main");
  for (const auto& panel : panels) {
    if (panel.slot != slot) continue;
    if (const auto error = add_section_pocket(
            builder, target, shifted_plane(panel.plane, center),
            panel.pocket_regions, panel.label + QStringLiteral(" pocket")))
      return *error;
  }
  builder.name_body(target, key, "main");
  return finish_galaxy_model(builder, key);
}

std::variant<GalaxyModel, QString> build_base_solid_model(
    const QString& key, const QString& definitions, const QString& call,
    const std::array<double, 3>& center) {
  const QString script = local_base_script(definitions, call, center);
  Builder builder;
  const FeatureId body =
      builder.add(PartScriptBody{script.toStdString(), 0}, "main");
  builder.name_body(body, key, "main");
  return finish_galaxy_model(builder, key);
}

}  // namespace

std::variant<SpeakerPair, QString> build_galaxy_speaker_pair(
    const SpeakerBuildOptions& options) {
  for (const QString& path : {options.base_script_path,
                              options.galaxy_image_path,
                              options.star_image_path, options.font_path})
    if (!QFileInfo::exists(path))
      return QStringLiteral("Нет входного файла: %1").arg(path);

  const auto base = read_text(options.base_script_path);
  if (!base) return QStringLiteral("Не удалось прочитать базовый скрипт.");
  QString assembly_script;
  if (const auto error = make_assembly_script(*base, &assembly_script))
    return *error;
  if (const auto error = validate_script(assembly_script, 8)) return *error;

  const auto galaxy_regions = trace_image_regions(
      options.galaxy_image_path,
      ImageRegionTraceOptions{kGalaxyWidth, true, false, true});
  const auto star_regions = trace_image_regions(
      options.star_image_path,
      ImageRegionTraceOptions{kStarWidth, true, false, true});
  if (galaxy_regions.empty())
    return QStringLiteral("Не удалось трассировать галактику.");
  if (star_regions.empty())
    return QStringLiteral("Не удалось трассировать звезду.");

  Builder builder;
  SpeakerBodies left;
  SpeakerBodies right;
  left.x = kLeftX;
  right.x = kRightX;
  // The base script emits four solids per speaker: section 1, section 2,
  // baffle and port, in that order.
  left.section1 = builder.add(PartScriptBody{assembly_script.toStdString(), 0},
                              "main");
  left.section2 = builder.add(PartScriptBody{assembly_script.toStdString(), 1},
                              "main");
  left.baffle = builder.add(PartScriptBody{assembly_script.toStdString(), 2},
                            "main");
  left.port = builder.add(PartScriptBody{assembly_script.toStdString(), 3},
                          "main");
  right.section1 = builder.add(PartScriptBody{assembly_script.toStdString(), 4},
                               "main");
  right.section2 = builder.add(PartScriptBody{assembly_script.toStdString(), 5},
                               "main");
  right.baffle = builder.add(PartScriptBody{assembly_script.toStdString(), 6},
                             "main");
  right.port = builder.add(PartScriptBody{assembly_script.toStdString(), 7},
                           "main");

  const double speaker_centers_y = kSpeakerHeight / 2.0;
  const double front_center_z = kSectionDepth / 2.0;
  const double back_center_z = kSectionDepth + kSectionDepth / 2.0;

  struct PanelRequest {
    const char* label;
    FeatureId* target;
    FixedPlane plane;
    const std::vector<TraceContours>* regions;
    const char* kind;
  };
  // Left speaker: the galaxy side is the left side of the front section.
  // The opposite (right) side and the whole back section carry stars.
  // The right speaker swaps the galaxy side.
  std::vector<PanelRequest> panels;
  auto push_panel = [&](const char* label, FeatureId* target,
                        const FixedPlane& plane,
                        const std::vector<TraceContours>& regions,
                        const char* kind) {
    panels.push_back({label, target, plane, &regions, kind});
  };
  // Left speaker: x = -225..-15.
  push_panel("L S1 left", &left.section1,
             side_plane(kLeftX, speaker_centers_y, front_center_z, false),
             galaxy_regions, "galaxy");
  push_panel("L S1 right", &left.section1,
             side_plane(kLeftX + kSpeakerWidth, speaker_centers_y,
                        front_center_z, true),
             star_regions, "star");
  push_panel("L S2 left", &left.section2,
             side_plane(kLeftX, speaker_centers_y, back_center_z, false),
             star_regions, "star");
  push_panel("L S2 right", &left.section2,
             side_plane(kLeftX + kSpeakerWidth, speaker_centers_y,
                        back_center_z, true),
             star_regions, "star");
  // Right speaker: x = 15..225.
  push_panel("R S1 left", &right.section1,
             side_plane(kRightX, speaker_centers_y, front_center_z, false),
             star_regions, "star");
  push_panel("R S1 right", &right.section1,
             side_plane(kRightX + kSpeakerWidth, speaker_centers_y,
                        front_center_z, true),
             galaxy_regions, "galaxy");
  push_panel("R S2 left", &right.section2,
             side_plane(kRightX, speaker_centers_y, back_center_z, false),
             star_regions, "star");
  push_panel("R S2 right", &right.section2,
             side_plane(kRightX + kSpeakerWidth, speaker_centers_y,
                        back_center_z, true),
             star_regions, "star");
  for (const auto& panel : panels) {
    if (const auto error = add_panel(builder, *panel.target, panel.plane,
                                     *panel.regions,
                                     QString::fromLatin1(panel.label),
                                     QString::fromLatin1(panel.kind)))
      return *error;
  }

  // Separate grille details placed on the two baffles for assembly checks.
  const std::array<double, 3> grille_normal{0, 0, -1};
  const std::array<double, 3> grille_x_axis{-1, 0, 0};
  for (const SpeakerBodies* speaker : {&left, &right}) {
    const std::array<double, 3> base_origin{
        speaker->x + kSpeakerWidth / 2.0, kSpeakerHeight / 2.0,
        -kBaffleThickness};
    const std::array<double, 3> front_origin{
        base_origin[0], base_origin[1], base_origin[2] - kGrilleThickness};
    const FixedPlane base_plane =
        grille_plane(base_origin, grille_normal, grille_x_axis);
    const FixedPlane front_plane =
        grille_plane(front_origin, grille_normal, grille_x_axis);
    const QString prefix =
        speaker == &left ? QStringLiteral("L") : QStringLiteral("R");
    if (const auto error = add_grille_part(
            builder, base_plane, front_plane, prefix + QStringLiteral(" Grille"),
            prefix + QStringLiteral(" Galaxy plaque"), options.font_path, nullptr))
      return *error;
  }

  if (const auto error = add_base_names(builder, left, right)) return *error;

  PartDefinition definition;
  definition.features = std::move(builder.features);
  definition.layers = {{"main", kMainColor, true, ""},
                       {"decor", kDecorColor, true, ""}};
  if (!valid_part_definition(definition))
    return QStringLiteral("Определение детали не прошло валидацию.");
  auto built = rebuild_part(definition);
  if (const auto* failure = std::get_if<PartFailure>(&built))
    return QStringLiteral("Пересборка не удалась у фичи %1 (код %2).")
        .arg(failure->feature)
        .arg(int(failure->reason));
  SpeakerPair pair;
  pair.definition = std::move(definition);
  pair.build = std::get<PartBuild>(std::move(built));
  pair.assembly_script = assembly_script;
  std::sort(builder.named.begin(), builder.named.end(),
            [](const NamedBody& a, const NamedBody& b) { return a.id < b.id; });
  pair.bodies = std::move(builder.named);
  pair.base_bodies = 8;
  pair.inlay_bodies = builder.inlay_bodies;
  pair.grille_bodies = builder.grille_bodies;
  pair.pocket_count = builder.pocket_count;
  pair.honeycomb_cells = builder.honeycomb_cells;
  return pair;
}

std::variant<GalaxyAssembly, QString> build_galaxy_assembly(
    const SpeakerBuildOptions& options) {
  for (const QString& path : {options.base_script_path,
                              options.galaxy_image_path,
                              options.star_image_path, options.font_path})
    if (!QFileInfo::exists(path))
      return QStringLiteral("Нет входного файла: %1").arg(path);
  const auto base = read_text(options.base_script_path);
  if (!base) return QStringLiteral("Не удалось прочитать базовый скрипт.");
  const auto definitions = base_script_definitions(*base);
  if (!definitions)
    return QStringLiteral("В базовом скрипте не найден блок печатной раскладки.");
  const QString assembly_script = assembly_script_from_definitions(*definitions);
  const auto centers_result = base_part_centers(assembly_script);
  if (const auto* error = std::get_if<QString>(&centers_result))
    return *error;
  const auto& centers =
      std::get<std::vector<std::array<double, 3>>>(centers_result);

  const auto galaxy_regions = trace_image_regions(
      options.galaxy_image_path,
      ImageRegionTraceOptions{kGalaxyWidth, true, false, true});
  const auto star_regions = trace_image_regions(
      options.star_image_path,
      ImageRegionTraceOptions{kStarWidth, true, false, true});
  if (galaxy_regions.size() != 7 || star_regions.size() != 2)
    return QStringLiteral("Ожидалось 7 компонентов галактики и 2 звезды.");
  std::vector<TraceContours> star_sources = star_regions;
  std::sort(star_sources.begin(), star_sources.end(),
            [](const TraceContours& a, const TraceContours& b) {
              return contour_area(a) > contour_area(b);
            });

  std::vector<GalaxyModel> galaxy_models;
  std::vector<std::array<double, 2>> galaxy_centers;
  for (std::size_t index = 0; index < galaxy_regions.size(); ++index) {
    auto built = build_inlay_model(
        galaxy_regions[index],
        QStringLiteral("GalaxyInlay%1").arg(index + 1));
    if (const auto* error = std::get_if<QString>(&built)) return *error;
    auto value = std::get<InlayModelResult>(std::move(built));
    galaxy_centers.push_back(value.region_center);
    galaxy_models.push_back(std::move(value.model));
  }
  const std::array<double, 6> star_scales{0.80, 0.60, 0.45,
                                          1.60, 1.20, 0.90};
  const std::array<std::size_t, 6> star_components{0, 0, 0, 1, 1, 1};
  std::vector<StarModelVariant> star_variants;
  for (std::size_t index = 0; index < star_scales.size(); ++index) {
    auto built = build_star_model_variant(
        star_sources[star_components[index]], star_scales[index],
        QStringLiteral("StarInlay%1").arg(index + 1));
    if (const auto* error = std::get_if<QString>(&built)) return *error;
    star_variants.push_back(std::get<StarModelVariant>(std::move(built)));
  }

  const double speaker_centers_y = kSpeakerHeight / 2.0;
  const double front_center_z = kSectionDepth / 2.0;
  const double back_center_z = kSectionDepth + kSectionDepth / 2.0;
  std::vector<PanelSpec> panels;
  panels.reserve(8);
  const auto push_galaxy_panel = [&](const char* label, SectionSlot slot,
                                     const FixedPlane& plane) {
    PanelSpec panel;
    panel.label = QString::fromLatin1(label);
    panel.slot = slot;
    panel.plane = plane;
    panel.pocket_regions = galaxy_regions;
    for (std::size_t index = 0; index < galaxy_regions.size(); ++index) {
      PanelInlay inlay;
      inlay.model_index = 6 + index;
      inlay.name = QStringLiteral("%1 galaxy %2").arg(panel.label).arg(index + 1);
      inlay.center = galaxy_centers[index];
      inlay.angle_degrees = 0.0;
      panel.inlays.push_back(std::move(inlay));
    }
    panels.push_back(std::move(panel));
  };
  const std::array<std::array<double, 2>, 6> star_cells{{
      {-36.0, 68.0}, {36.0, 68.0}, {-36.0, 0.0},
      {36.0, 0.0},   {-36.0, -68.0}, {36.0, -68.0}}};
  const std::array<double, 6> star_angles{13.0, -27.0, 41.0,
                                          -58.0, 73.0, -39.0};
  int star_panel_index = 0;
  const auto push_star_panel = [&](const char* label, SectionSlot slot,
                                   const FixedPlane& plane, int layout) {
    PanelSpec panel;
    panel.label = QString::fromLatin1(label);
    panel.slot = slot;
    panel.plane = plane;
    for (std::size_t cell = 0; cell < 6; ++cell) {
      const std::size_t star_model = (cell + std::size_t(layout)) % 6;
      const double angle =
          star_angles[(cell + 2 * std::size_t(layout)) % 6];
      const double phase = double(layout * 6 + int(cell));
      const std::array<double, 2> target{
          star_cells[cell][0] + 2.5 * std::sin(0.7 * phase + 0.4),
          star_cells[cell][1] + 2.0 * std::cos(0.9 * phase + 1.1)};
      const auto& variant = star_variants[star_model];
      panel.pocket_regions.push_back(transformed_contours(
          variant.scaled_region, variant.region_center, angle, target));
      PanelInlay inlay;
      inlay.model_index = 13 + star_model;
      inlay.name = QStringLiteral("%1 star %2").arg(panel.label).arg(cell + 1);
      inlay.center = target;
      inlay.angle_degrees = angle;
      panel.inlays.push_back(std::move(inlay));
    }
    ++star_panel_index;
    panels.push_back(std::move(panel));
  };
  push_galaxy_panel("L S1 left", SectionSlot::kLeftFront,
                    side_plane(kLeftX, speaker_centers_y, front_center_z,
                               false));
  push_star_panel("L S1 right", SectionSlot::kLeftFront,
                  side_plane(kLeftX + kSpeakerWidth, speaker_centers_y,
                             front_center_z, true),
                  1);
  push_star_panel("L S2 left", SectionSlot::kLeftBack,
                  side_plane(kLeftX, speaker_centers_y, back_center_z, false),
                  0);
  push_star_panel("L S2 right", SectionSlot::kLeftBack,
                  side_plane(kLeftX + kSpeakerWidth, speaker_centers_y,
                             back_center_z, true),
                  0);
  push_star_panel("R S1 left", SectionSlot::kRightFront,
                  side_plane(kRightX, speaker_centers_y, front_center_z,
                             false),
                  2);
  push_galaxy_panel("R S1 right", SectionSlot::kRightFront,
                    side_plane(kRightX + kSpeakerWidth, speaker_centers_y,
                               front_center_z, true));
  push_star_panel("R S2 left", SectionSlot::kRightBack,
                  side_plane(kRightX, speaker_centers_y, back_center_z, false),
                  0);
  push_star_panel("R S2 right", SectionSlot::kRightBack,
                  side_plane(kRightX + kSpeakerWidth, speaker_centers_y,
                             back_center_z, true),
                  0);
  if (star_panel_index != 6)
    return QStringLiteral("Ожидалось 6 звёздных панелей.");

  const auto calls = base_assembly_calls();
  const auto require_model =
      [](std::variant<GalaxyModel, QString>&& built,
         GalaxyModel& model) -> std::optional<QString> {
    if (const auto* error = std::get_if<QString>(&built)) return *error;
    model = std::get<GalaxyModel>(std::move(built));
    return std::nullopt;
  };
  GalaxyModel section1_left;
  GalaxyModel section1_right;
  GalaxyModel section2;
  GalaxyModel baffle;
  GalaxyModel port;
  GalaxyModel grille;
  if (const auto error = require_model(
          build_section_model(QStringLiteral("Section1_GalaxyLeft"),
                              *definitions, calls[0], centers[0], panels,
                              SectionSlot::kLeftFront),
          section1_left))
    return *error;
  if (const auto error = require_model(
          build_section_model(QStringLiteral("Section1_GalaxyRight"),
                              *definitions, calls[4], centers[4], panels,
                              SectionSlot::kRightFront),
          section1_right))
    return *error;
  if (const auto error = require_model(
          build_section_model(QStringLiteral("Section2"), *definitions,
                              calls[1], centers[1], panels,
                              SectionSlot::kLeftBack),
          section2))
    return *error;
  if (const auto error = require_model(
          build_base_solid_model(QStringLiteral("Baffle"), *definitions,
                                 calls[2], centers[2]),
          baffle))
    return *error;
  if (const auto error = require_model(
          build_base_solid_model(QStringLiteral("Port"), *definitions,
                                 calls[3], centers[3]),
          port))
    return *error;
  int honeycomb_cells = 0;
  if (const auto error = require_model(
          build_grille_model(options.font_path, &honeycomb_cells), grille))
    return *error;

  GalaxyAssembly result;
  result.models.reserve(19);
  result.models.push_back(std::move(section1_left));
  result.models.push_back(std::move(section1_right));
  result.models.push_back(std::move(section2));
  result.models.push_back(std::move(baffle));
  result.models.push_back(std::move(port));
  result.models.push_back(std::move(grille));
  for (auto& model : galaxy_models)
    result.models.push_back(std::move(model));
  for (auto& variant : star_variants)
    result.models.push_back(std::move(variant.model));
  if (result.models.size() != 19)
    return QStringLiteral("Ожидалось 19 уникальных моделей, получено %1.")
        .arg(result.models.size());

  const std::array<double, 3> zero{0, 0, 0};
  const auto add_component = [&](std::size_t model_index, const QString& name,
                                 const std::array<double, 3>& translation,
                                 const std::array<double, 3>& rotation) {
    GalaxyAssemblyComponent component;
    component.model_index = model_index;
    component.name = name;
    component.translation = translation;
    component.rotation = rotation;
    result.components.push_back(std::move(component));
  };
  add_component(0, QStringLiteral("L Section1 GalaxyLeft"), centers[0], zero);
  add_component(2, QStringLiteral("L Section2"), centers[1], zero);
  add_component(1, QStringLiteral("R Section1 GalaxyRight"), centers[4], zero);
  add_component(2, QStringLiteral("R Section2"), centers[5], zero);
  add_component(3, QStringLiteral("L Baffle"), centers[2], zero);
  add_component(3, QStringLiteral("R Baffle"), centers[6], zero);
  add_component(4, QStringLiteral("L Port"), centers[3], zero);
  add_component(4, QStringLiteral("R Port"), centers[7], zero);

  const auto model_center = [](const std::array<double, 6>& bounds) {
    return std::array<double, 3>{(bounds[0] + bounds[3]) / 2.0,
                                 (bounds[1] + bounds[4]) / 2.0,
                                 (bounds[2] + bounds[5]) / 2.0};
  };
  const auto grille_center = model_center(result.models[5].build.body.bounds);
  const std::array<double, 3> grille_rotation{0, 180, 0};
  for (const bool left : {true, false}) {
    const double speaker_x =
        (left ? kLeftX : kRightX) + kSpeakerWidth / 2.0;
    const std::array<double, 3> grille_desired{
        speaker_x, speaker_centers_y, -kBaffleThickness};
    const auto grille_translation =
        add3(grille_desired,
             sub3(rotate_y_vector(grille_center, 180.0), grille_center));
    add_component(5, left ? QStringLiteral("L Grille")
                          : QStringLiteral("R Grille"),
                  grille_translation, grille_rotation);
  }
  for (const auto& panel : panels) {
    for (const auto& inlay : panel.inlays) {
      const auto local_center =
          model_center(result.models[inlay.model_index].build.body.bounds);
      const auto placement = place_inlay(panel.plane, inlay.center,
                                         inlay.angle_degrees, local_center);
      add_component(inlay.model_index, inlay.name, placement.translation,
                    placement.rotation);
    }
  }
  if (result.components.size() != 60)
    return QStringLiteral("Ожидалось 60 компонентов сборки, получено %1.")
        .arg(result.components.size());
  for (const auto& component : result.components) {
    if (component.model_index >= result.models.size())
      return QStringLiteral("Компонент ссылается на неизвестную модель.");
    ++result.models[component.model_index].instances;
  }

  PartDefinition definition;
  std::uint64_t next_model_id = 1;
  for (const auto& component : result.components) {
    AssemblyModel entry;
    entry.id = next_model_id++;
    entry.name = component.name.toStdString();
    entry.path = (QStringLiteral("galaxy_models/") +
                  result.models[component.model_index].file_name)
                     .toStdString();
    entry.translation = component.translation;
    entry.rotation = component.rotation;
    definition.assembly.models.push_back(std::move(entry));
  }
  definition.assembly.next_model_id = next_model_id;
  if (!valid_part_definition(definition))
    return QStringLiteral("Сборка Galaxy не прошла валидацию.");
  result.definition = std::move(definition);
  result.honeycomb_cells = honeycomb_cells;
  result.base_instances = 8;
  result.inlay_instances = 50;
  result.grille_instances = 2;
  return result;
}

std::variant<GrillePart, QString> build_galaxy_grille(
    const SpeakerBuildOptions& options) {
  if (!QFileInfo::exists(options.font_path))
    return QStringLiteral("Нет входного файла: %1").arg(options.font_path);
  Builder builder;
  GrilleFeatureIds ids;
  const FixedPlane base_plane = grille_plane(
      {0, 0, 0}, {0, 0, 1}, {1, 0, 0});
  const FixedPlane front_plane = grille_plane(
      {0, 0, kGrilleThickness}, {0, 0, 1}, {1, 0, 0});
  if (const auto error = add_grille_part(
          builder, base_plane, front_plane, QStringLiteral("Galaxy Grille"),
          QStringLiteral("Galaxy Plaque"), options.font_path, &ids))
    return *error;
  PartDefinition definition;
  definition.features = std::move(builder.features);
  definition.layers = {{"main", kMainColor, true, ""},
                       {"decor", kDecorColor, true, ""}};
  if (!valid_part_definition(definition))
    return QStringLiteral("Определение решётки не прошло валидацию.");
  auto built = rebuild_part(definition);
  if (const auto* failure = std::get_if<PartFailure>(&built))
    return QStringLiteral("Пересборка решётки не удалась у фичи %1 (код %2).")
        .arg(failure->feature)
        .arg(int(failure->reason));
  GrillePart grille;
  grille.definition = std::move(definition);
  grille.build = std::get<PartBuild>(std::move(built));
  std::sort(builder.named.begin(), builder.named.end(),
            [](const NamedBody& a, const NamedBody& b) { return a.id < b.id; });
  grille.bodies = std::move(builder.named);
  grille.grille_bodies = builder.grille_bodies;
  grille.inlay_bodies = builder.inlay_bodies;
  grille.honeycomb_cells = builder.honeycomb_cells;
  grille.pocket_count = builder.pocket_count;
  return grille;
}

namespace {

bool write_part_artifacts(const PartDefinition& definition,
                          const PartBuild& build,
                          const std::vector<NamedBody>& body_names,
                          const QString& base_name,
                          const QString& assembly_script,
                          const QString& output_dir, QString* error) {
  const auto fail = [&](const QString& message) {
    if (error) *error = message;
    return false;
  };
  if (!QDir().mkpath(output_dir))
    return fail(QStringLiteral("Не удалось создать каталог %1.").arg(output_dir));

  ProjectData project;
  project.part = definition;
  FeatureId max_id = 0;
  for (const auto& feature : definition.features)
    max_id = std::max(max_id, feature.id);
  project.next_feature_id = max_id + 1;
  const auto encoded = encode_project(project);
  if (!encoded) return fail(QStringLiteral("Не удалось закодировать проект."));
  const QString project_path =
      QDir(output_dir).filePath(base_name + QStringLiteral(".sketchcad"));
  QSaveFile project_file(project_path);
  if (!project_file.open(QIODevice::WriteOnly) ||
      project_file.write(encoded->data(), qint64(encoded->size())) !=
          qint64(encoded->size()) ||
      !project_file.commit())
    return fail(QStringLiteral("Не удалось записать %1.").arg(project_path));

  if (!assembly_script.isEmpty()) {
    QFile script_file(QDir(output_dir).filePath(
        base_name + QStringLiteral("_assembly.scad")));
    if (!script_file.open(QIODevice::WriteOnly) ||
        script_file.write(assembly_script.toUtf8()) !=
            assembly_script.toUtf8().size())
      return fail(QStringLiteral("Не удалось записать скрипт сборки."));
  }

  std::map<FeatureId, NamedBody> named;
  for (const auto& body : body_names) named.emplace(body.id, body);
  std::vector<TopoDS_Shape> shapes;
  std::vector<ThreeMfStyle> styles;
  for (std::size_t index = 0; index < build.bodies.size(); ++index) {
    shapes.push_back(build.bodies[index].shape);
    const FeatureId body_id =
        index < build.body_ids.size() ? build.body_ids[index] : 0;
    auto found = named.find(body_id);
    ThreeMfStyle style;
    style.name = found != named.end()
                     ? found->second.name.toStdString()
                     : ("Body " + std::to_string(index + 1));
    std::string layer_name = found != named.end()
                                 ? found->second.layer.toStdString()
                                 : std::string("main");
    style.material = layer_name;
    if (const PartLayer* layer = layer_for(definition, layer_name)) {
      style.color = layer->color;
    } else {
      style.color = kMainColor;
    }
    styles.push_back(std::move(style));
  }
  const QString three_mf_path =
      QDir(output_dir).filePath(base_name + QStringLiteral(".3mf"));
  if (!write_3mf_styles(shapes, styles, three_mf_path.toStdString()))
    return fail(QStringLiteral("Не удалось записать 3MF."));

  const QString stl_dir =
      QDir(output_dir).filePath(base_name + QStringLiteral("_stl"));
  if (!QDir().mkpath(stl_dir))
    return fail(QStringLiteral("Не удалось создать каталог STL."));
  for (const QString& old :
       QDir(stl_dir).entryList({QStringLiteral("*.stl")}, QDir::Files)) {
    QFile::remove(QDir(stl_dir).filePath(old));
  }
  QString manifest;
  QTextStream stream(&manifest);
  stream << "index,file,feature_id,layer,volume_mm3,name\n";
  for (std::size_t index = 0; index < build.bodies.size(); ++index) {
    const FeatureId body_id =
        index < build.body_ids.size() ? build.body_ids[index] : 0;
    auto found = named.find(body_id);
    const QString name = found != named.end()
                             ? found->second.name
                             : QStringLiteral("Body %1").arg(index + 1);
    const QString layer = found != named.end()
                              ? found->second.layer
                              : QStringLiteral("main");
    const QString file =
        QStringLiteral("%1_%2.stl")
            .arg(index + 1, 2, 10, QLatin1Char('0'))
            .arg(safe_name(name));
    if (!write_stl(build.bodies[index].shape,
                   QDir(stl_dir).filePath(file).toStdString()))
      return fail(QStringLiteral("Не удалось записать %1.").arg(file));
    stream << index + 1 << ',' << file << ',' << body_id << ',' << layer
           << ',' << build.bodies[index].volume << ',' << '"' << name
           << "\"\n";
  }
  QFile manifest_file(
      QDir(output_dir).filePath(base_name + QStringLiteral("_stl/manifest.csv")));
  if (!manifest_file.open(QIODevice::WriteOnly) ||
      manifest_file.write(manifest.toUtf8()) != manifest.toUtf8().size())
    return fail(QStringLiteral("Не удалось записать manifest.csv."));

  const QString combined_path =
      QDir(output_dir).filePath(base_name + QStringLiteral("_all.stl"));
  if (!write_stl(build.body.shape, combined_path.toStdString()))
    return fail(QStringLiteral("Не удалось записать общий STL."));
  if (error) error->clear();
  return true;
}

constexpr double kPrintBedWidth = 256.0;
constexpr double kPrintBedDepth = 256.0;
constexpr double kPrintBedHeight = 250.0;

std::array<double, 3> rotate_xyz(
    const std::array<double, 3>& point,
    const std::array<double, 3>& rotation) {
  const double radians = std::numbers::pi_v<double> / 180.0;
  const double rx = rotation[0] * radians;
  const double ry = rotation[1] * radians;
  const double rz = rotation[2] * radians;
  const double x1 = point[0];
  const double y1 = point[1] * std::cos(rx) - point[2] * std::sin(rx);
  const double z1 = point[1] * std::sin(rx) + point[2] * std::cos(rx);
  const double x2 = x1 * std::cos(ry) + z1 * std::sin(ry);
  const double z2 = -x1 * std::sin(ry) + z1 * std::cos(ry);
  const double x3 = x2 * std::cos(rz) - y1 * std::sin(rz);
  const double y3 = x2 * std::sin(rz) + y1 * std::cos(rz);
  return {x3, y3, z2};
}

std::array<double, 3> bounds_center(const std::array<double, 6>& bounds) {
  return {(bounds[0] + bounds[3]) / 2.0, (bounds[1] + bounds[4]) / 2.0,
          (bounds[2] + bounds[5]) / 2.0};
}

std::array<double, 6> placed_bounds(
    const std::array<double, 6>& bounds,
    const std::array<double, 3>& translation,
    const std::array<double, 3>& rotation) {
  const std::array<double, 3> center = bounds_center(bounds);
  std::array<double, 6> result{std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::infinity(),
                               std::numeric_limits<double>::infinity(),
                               -std::numeric_limits<double>::infinity(),
                               -std::numeric_limits<double>::infinity(),
                               -std::numeric_limits<double>::infinity()};
  for (const double x : {bounds[0], bounds[3]}) {
    for (const double y : {bounds[1], bounds[4]}) {
      for (const double z : {bounds[2], bounds[5]}) {
        const auto rotated = rotate_xyz(
            {x - center[0], y - center[1], z - center[2]}, rotation);
        const std::array<double, 3> placed{rotated[0] + center[0] + translation[0],
                                          rotated[1] + center[1] + translation[1],
                                          rotated[2] + center[2] + translation[2]};
        result[0] = std::min(result[0], placed[0]);
        result[1] = std::min(result[1], placed[1]);
        result[2] = std::min(result[2], placed[2]);
        result[3] = std::max(result[3], placed[0]);
        result[4] = std::max(result[4], placed[1]);
        result[5] = std::max(result[5], placed[2]);
      }
    }
  }
  return result;
}

int print_filament_for(const GalaxyModel& model) {
  if (!model.bodies.empty() &&
      model.bodies.front().layer == QStringLiteral("decor"))
    return 2;
  return 1;
}

int print_rank_for(const GalaxyModel& model) {
  if (model.key.startsWith(QStringLiteral("Section1"))) return 0;
  if (model.key.startsWith(QStringLiteral("Section2"))) return 1;
  if (model.key.startsWith(QStringLiteral("Baffle"))) return 2;
  if (model.key.startsWith(QStringLiteral("Port"))) return 3;
  if (model.key.startsWith(QStringLiteral("Grille"))) return 4;
  return 5;
}

bool print_is_section(const GalaxyModel& model) {
  return model.key.startsWith(QStringLiteral("Section1")) ||
         model.key.startsWith(QStringLiteral("Section2"));
}

bool print_is_inlay(const GalaxyModel& model) {
  return model.key.startsWith(QStringLiteral("GalaxyInlay")) ||
         model.key.startsWith(QStringLiteral("StarInlay"));
}

struct PrintUnit {
  int rank = 0;
  std::size_t base = 0;
  std::vector<std::size_t> members;
};

std::vector<ThreeMfPrintPlate> galaxy_print_plates(
    const GalaxyAssembly& assembly) {
  const auto& components = assembly.components;
  std::vector<std::array<double, 6>> bounds(components.size());
  for (std::size_t index = 0; index < components.size(); ++index) {
    const auto& component = components[index];
    const auto& model = assembly.models[component.model_index];
    bounds[index] = placed_bounds(model.build.body.bounds,
                                 component.translation,
                                 component.rotation);
  }

  std::vector<PrintUnit> units;
  std::vector<std::size_t> section_units;
  for (std::size_t index = 0; index < components.size(); ++index) {
    const auto& model = assembly.models[components[index].model_index];
    if (!print_is_section(model)) continue;
    PrintUnit unit;
    unit.rank = print_rank_for(model);
    unit.base = index;
    unit.members.push_back(index);
    section_units.push_back(index);
    units.push_back(std::move(unit));
  }
  const std::size_t section_count = units.size();
  for (std::size_t index = 0; index < components.size(); ++index) {
    const auto& component = components[index];
    const auto& model = assembly.models[component.model_index];
    if (print_is_section(model)) continue;
    bool attached = false;
    if (print_is_inlay(model)) {
      const std::array<double, 6>& inlay = bounds[index];
      const std::array<double, 3> center{(inlay[0] + inlay[3]) / 2.0,
                                         (inlay[1] + inlay[4]) / 2.0,
                                         (inlay[2] + inlay[5]) / 2.0};
      for (std::size_t unit_index = 0; unit_index < section_count;
           ++unit_index) {
        const std::array<double, 6>& section = bounds[units[unit_index].base];
        if (center[0] >= section[0] - 1e-6 && center[0] <= section[3] + 1e-6 &&
            center[1] >= section[1] - 1e-6 && center[1] <= section[4] + 1e-6 &&
            center[2] >= section[2] - 1e-6 && center[2] <= section[5] + 1e-6) {
          units[unit_index].members.push_back(index);
          attached = true;
          break;
        }
      }
    }
    if (attached) continue;
    PrintUnit unit;
    unit.rank = print_rank_for(model);
    unit.base = index;
    unit.members.push_back(index);
    units.push_back(std::move(unit));
  }
  std::sort(units.begin(), units.end(),
            [](const PrintUnit& a, const PrintUnit& b) {
              if (a.rank != b.rank) return a.rank < b.rank;
              return a.base < b.base;
            });

  std::vector<ThreeMfPrintPlate> plates;
  plates.reserve(units.size());
  for (const PrintUnit& unit : units) {
    std::array<double, 6> total = bounds[unit.base];
    for (const std::size_t member : unit.members) {
      for (int side = 0; side < 3; ++side) {
        total[side] = std::min(total[side], bounds[member][side]);
        total[side + 3] = std::max(total[side + 3], bounds[member][side + 3]);
      }
    }
    const std::array<double, 3> delta{
        kPrintBedWidth / 2.0 - (total[0] + total[3]) / 2.0,
        kPrintBedDepth / 2.0 - (total[1] + total[4]) / 2.0, -total[2]};
    ThreeMfPrintPlate plate;
    const auto& base_component = components[unit.base];
    const auto& base_model = assembly.models[base_component.model_index];
    plate.name = base_component.name.toStdString();
    plate.filament = print_filament_for(base_model);
    plate.parts.reserve(unit.members.size());
    for (const std::size_t member : unit.members) {
      const auto& component = components[member];
      const auto& model = assembly.models[component.model_index];
      ThreeMfPrintPart part;
      part.shape = component.model_index;
      part.translation = {component.translation[0] + delta[0],
                          component.translation[1] + delta[1],
                          component.translation[2] + delta[2]};
      part.rotation = component.rotation;
      part.name = component.name.toStdString();
      part.filament = print_filament_for(model);
      plate.parts.push_back(std::move(part));
    }
    plates.push_back(std::move(plate));
  }
  return plates;
}

}  // namespace

bool write_speaker_pair_artifacts(const SpeakerPair& pair,
                                  const QString& output_dir, QString* error) {
  return write_part_artifacts(pair.definition, pair.build, pair.bodies,
                              QStringLiteral("galaxy_pair"),
                              pair.assembly_script, output_dir, error);
}

bool write_grille_artifacts(const GrillePart& part, const QString& output_dir,
                            QString* error) {
  return write_part_artifacts(part.definition, part.build, part.bodies,
                              QStringLiteral("galaxy_grille"), QString(),
                              output_dir, error);
}


bool write_galaxy_assembly_artifacts(const GalaxyAssembly& assembly,
                                     const QString& output_dir,
                                     const QString& print_profile_path,
                                     QString* error) {
  const auto fail = [&](const QString& message) {
    if (error) *error = message;
    return false;
  };
  if (!QDir().mkpath(output_dir))
    return fail(QStringLiteral("Не удалось создать каталог %1.").arg(output_dir));
  const QString models_dir = QDir(output_dir).filePath(QStringLiteral("galaxy_models"));
  if (!QDir().mkpath(models_dir))
    return fail(QStringLiteral("Не удалось создать каталог %1.").arg(models_dir));
  for (const QString& old :
       QDir(models_dir).entryList({QStringLiteral("*.sketchcad")}, QDir::Files))
    QFile::remove(QDir(models_dir).filePath(old));

  const auto write_project = [&](const QString& path,
                                 const PartDefinition& definition) {
    ProjectData project;
    project.part = definition;
    FeatureId max_id = 0;
    for (const auto& feature : definition.features)
      max_id = std::max(max_id, feature.id);
    project.next_feature_id = max_id + 1;
    const auto encoded = encode_project(project);
    if (!encoded) {
      fail(QStringLiteral("Не удалось закодировать %1.").arg(path));
      return false;
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(encoded->data(), qint64(encoded->size())) !=
            qint64(encoded->size()) ||
        !file.commit()) {
      fail(QStringLiteral("Не удалось записать %1.").arg(path));
      return false;
    }
    return true;
  };

  for (const auto& model : assembly.models)
    if (!write_project(QDir(models_dir).filePath(model.file_name),
                       model.definition))
      return false;
  if (!write_project(
          QDir(output_dir).filePath(QStringLiteral("galaxy_assembly.sketchcad")),
          assembly.definition))
    return false;

  std::vector<TopoDS_Shape> shapes;
  std::vector<ThreeMfStyle> styles;
  shapes.reserve(assembly.models.size());
  styles.reserve(assembly.models.size());
  for (const auto& model : assembly.models) {
    shapes.push_back(model.build.body.shape);
    ThreeMfStyle style;
    const NamedBody* named = model.bodies.empty() ? nullptr : &model.bodies.front();
    const std::string body_name =
        named ? named->name.toStdString() : model.key.toStdString();
    const std::string layer =
        named ? named->layer.toStdString() : std::string("main");
    style.name = body_name;
    style.material = layer;
    if (const PartLayer* found = layer_for(model.definition, layer))
      style.color = found->color;
    else
      style.color = kMainColor;
    styles.push_back(std::move(style));
  }
  if (!write_3mf_styles(
          shapes, styles,
          QDir(output_dir).filePath(QStringLiteral("galaxy_models.3mf")).toStdString()))
    return fail(QStringLiteral("Не удалось записать 3MF уникальных моделей."));

  QFile profile_file(print_profile_path);
  if (!profile_file.open(QIODevice::ReadOnly))
    return fail(QStringLiteral("Не удалось открыть профиль печати %1.")
                    .arg(print_profile_path));
  const QByteArray profile = profile_file.readAll();
  const std::vector<ThreeMfPrintPlate> plates = galaxy_print_plates(assembly);
  QFile::remove(QDir(output_dir).filePath(QStringLiteral("galaxy_assembly.3mf")));
  if (!write_3mf_print_project(
          shapes, plates, 2, kPrintBedWidth, kPrintBedDepth, kPrintBedHeight,
          std::string_view(profile.constData(), profile.size()),
          QDir(output_dir)
              .filePath(QStringLiteral("galaxy_print.3mf"))
              .toStdString()))
    return fail(QStringLiteral("Не удалось записать печатный 3MF."));

  const QString stl_dir =
      QDir(output_dir).filePath(QStringLiteral("galaxy_models_stl"));
  if (!QDir().mkpath(stl_dir))
    return fail(QStringLiteral("Не удалось создать каталог %1.").arg(stl_dir));
  for (const QString& old :
       QDir(stl_dir).entryList({QStringLiteral("*.stl")}, QDir::Files))
    QFile::remove(QDir(stl_dir).filePath(old));
  QString manifest;
  QTextStream stream(&manifest);
  stream << "model,file,body,layer,volume_mm3,instances\n";
  for (const auto& model : assembly.models) {
    const NamedBody* named = model.bodies.empty() ? nullptr : &model.bodies.front();
    const std::string body_name =
        named ? named->name.toStdString() : model.key.toStdString();
    const std::string layer =
        named ? named->layer.toStdString() : std::string("main");
    const QString file = model.key + QStringLiteral(".stl");
    if (!write_stl(model.build.body.shape,
                   QDir(stl_dir).filePath(file).toStdString()))
      return fail(QStringLiteral("Не удалось записать %1.").arg(file));
    stream << model.key << ',' << file << ',' << '"'
           << QString::fromStdString(body_name) << '"' << ','
           << QString::fromStdString(layer) << ',' << model.build.body.volume
           << ',' << model.instances << '\n';
  }
  for (const QString& path :
       {QDir(stl_dir).filePath(QStringLiteral("manifest.csv")),
        QDir(output_dir).filePath(QStringLiteral("galaxy_models_manifest.csv"))}) {
    QFile manifest_file(path);
    if (!manifest_file.open(QIODevice::WriteOnly) ||
        manifest_file.write(manifest.toUtf8()) != manifest.toUtf8().size())
      return fail(QStringLiteral("Не удалось записать %1.").arg(path));
  }
  if (error) error->clear();
  return true;
}

}  // namespace galaxy
