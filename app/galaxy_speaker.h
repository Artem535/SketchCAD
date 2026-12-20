#pragma once

#include <QString>

#include <array>
#include <cstddef>
#include <variant>
#include <vector>

#include "sketchcad/part_definition.h"
#include "sketchcad/part_rebuild.h"

namespace galaxy {

struct SpeakerBuildOptions {
  QString base_script_path;
  QString galaxy_image_path;
  QString star_image_path;
  QString font_path;
};

struct NamedBody {
  sketchcad::FeatureId id = 0;
  QString name;
  QString layer;
};

struct SpeakerPair {
  sketchcad::PartDefinition definition;
  sketchcad::PartBuild build;
  std::vector<NamedBody> bodies;
  std::vector<sketchcad::FeatureId> left_feature_ids;
  std::vector<sketchcad::FeatureId> right_feature_ids;
  QString assembly_script;
  int base_bodies = 0;
  int inlay_bodies = 0;
  int grille_bodies = 0;
  int pocket_count = 0;
  int honeycomb_cells = 0;
};

// Builds the assembled left/right Galaxy pair at the v3 outer dimensions.
// Returns a readable error instead of a partial definition.
std::variant<SpeakerPair, QString> build_galaxy_speaker_pair(
    const SpeakerBuildOptions& options);

// One unique part model of the Galaxy set. Every model is a standalone
// .sketchcad project in its own local coordinates.
struct GalaxyModel {
  QString key;
  QString file_name;
  sketchcad::PartDefinition definition;
  sketchcad::PartBuild build;
  std::vector<NamedBody> bodies;
  int instances = 0;
};

// One placed instance of a unique model in the top-level assembly.
struct GalaxyAssemblyComponent {
  std::size_t model_index = 0;
  QString name;
  std::array<double, 3> translation{0, 0, 0};
  std::array<double, 3> rotation{0, 0, 0};
};

struct GalaxyAssembly {
  std::vector<GalaxyModel> models;
  std::vector<GalaxyAssemblyComponent> components;
  sketchcad::PartDefinition definition;
  int honeycomb_cells = 0;
  int base_instances = 0;
  int inlay_instances = 0;
  int grille_instances = 0;
};

// Builds the 19 standalone models and the v33 assembly that references them.
std::variant<GalaxyAssembly, QString> build_galaxy_assembly(
    const SpeakerBuildOptions& options);

// Writes galaxy_assembly.sketchcad, galaxy_models/*.sketchcad, the
// galaxy_models.3mf unique-model set, galaxy_models_stl/ with its manifest and
// galaxy_print.3mf: a Bambu/Orca project with one plate per print object
// (Section1, Section2, baffle, port, grille), inlays as parts of their
// section. `print_profile_path` is the project_settings.config JSON used for
// the print project (bed and filament presets).
bool write_galaxy_assembly_artifacts(const GalaxyAssembly& assembly,
                                     const QString& output_dir,
                                     const QString& print_profile_path,
                                     QString* error);

struct GrillePart {
  sketchcad::PartDefinition definition;
  sketchcad::PartBuild build;
  std::vector<NamedBody> bodies;
  int grille_bodies = 0;
  int inlay_bodies = 0;
  int honeycomb_cells = 0;
  int pocket_count = 0;
};

// Builds the historical separate grille detail at the origin: base 210x210 in
// XY at z=0, tapered along +Z to 205x205 at z=6, with honeycomb and the Galaxy
// plaque. The final assembly uses the redesigned grille from
// build_galaxy_assembly.
std::variant<GrillePart, QString> build_galaxy_grille(
    const SpeakerBuildOptions& options);

// Writes the grille project, 3MF and STL set.
bool write_grille_artifacts(const GrillePart& part, const QString& output_dir,
                            QString* error);

// Writes the project, 3MF, STL set, manifest and assembly script. Returns
// false and sets `error` if any artifact cannot be written.
bool write_speaker_pair_artifacts(const SpeakerPair& pair, const QString& output_dir,
                                  QString* error);

}  // namespace galaxy
