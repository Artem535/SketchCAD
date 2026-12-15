#include "galaxy_speaker.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "font_outline.h"
#include "image_regions.h"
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
constexpr double kPlaqueWidth = 110.0;
constexpr double kPlaqueHeight = 28.0;
constexpr double kPlaqueCenterY = 80.0;
constexpr double kWordmarkHeight = 14.0;
constexpr double kHoneycombCell = 8.0;
constexpr double kHoneycombWall = 1.6;
constexpr double kHoneycombMargin = 3.0;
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

}  // namespace galaxy
