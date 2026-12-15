#pragma once

#include <QString>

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

struct GrillePart {
  sketchcad::PartDefinition definition;
  sketchcad::PartBuild build;
  std::vector<NamedBody> bodies;
  int grille_bodies = 0;
  int inlay_bodies = 0;
  int honeycomb_cells = 0;
  int pocket_count = 0;
};

// Builds the separate grille detail at the origin: base 210x210 in XY at z=0,
// tapered along +Z to 205x205 at z=6, with honeycomb and the Galaxy plaque.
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
