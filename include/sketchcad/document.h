#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "sketchcad/sketch.h"
#include "sketchcad/part_definition.h"

namespace sketchcad {
// Mutates a working copy; returning false rejects the whole command.
using Edit = std::function<bool(Sketch&)>;
using ModelValidator = std::function<bool(const Sketch&, std::optional<double>)>;

// Single boundary for sketch changes: atomic commands, linear Undo/Redo
// history, grouped gestures and dirty state relative to the saved revision.
class Document {
 public:
  explicit Document(Sketch initial = {});

  const Sketch& sketch() const { return live_; }
  const Sketch& base_sketch() const;
  const std::optional<PartDefinition>& part_definition() const { return part_; }
  std::optional<PartDefinition> committed_part() const;
  FeatureId active_sketch() const { return active_sketch_; }
  FeatureId next_feature_id() const { return next_feature_id_; }
  std::optional<FeatureId> allocate_feature_id();
  bool select_sketch(FeatureId id);
  bool set_part(PartDefinition definition, std::string label);
  void set_part_validator(std::function<bool(const PartDefinition&)> validator);

  // `saved = false` installs a document that has never been saved, e.g. a
  // recovered checkpoint: it stays dirty until mark_saved().
  bool replace(Sketch initial, std::uint64_t revision, bool saved = true,
               std::optional<double> extrusion_height = std::nullopt,
               std::optional<PartDefinition> part = std::nullopt,
               FeatureId next_feature_id = 3);
  std::optional<double> extrusion_height() const { return extrusion_height_; }
  bool set_extrusion_height(std::optional<double> height);
  void set_model_validator(ModelValidator validator);
  bool validate_model(const Sketch& source, std::optional<double> height) const;
  std::optional<Document> prepare_replacement(
      Sketch initial, std::uint64_t revision, bool saved = true,
      std::optional<double> height = std::nullopt,
      std::optional<PartDefinition> part = std::nullopt,
      FeatureId next_feature_id = 3) const;
  void swap(Document& other) noexcept;
  // The current history state without an active gesture, carrying the live
  // allocator watermark so consumed IDs are not issued again (autosave).
  Sketch committed() const;
  // Dirty state of committed(): ignores an active gesture.
  bool committed_dirty() const;

  bool execute(std::string label, const Edit& edit);
  // Runs after every edit and gesture step; the solver hook for S01.
  void set_commit_step(Edit step);

  bool can_undo() const;
  bool can_redo() const;
  bool undo();
  bool redo();
  std::optional<std::string> undo_label() const;
  std::optional<std::string> redo_label() const;

  bool begin_gesture(std::string label);
  bool gesture_step(const Edit& edit);
  bool end_gesture();
  bool cancel_gesture();
  bool gesture_active() const { return gesture_label_.has_value(); }

  std::uint64_t revision() const;
  bool mark_saved();
  bool dirty() const;

 private:
  struct State {
    std::string label;  // Label of the command that produced this state.
    Sketch sketch;
    std::uint64_t revision;
    std::optional<double> extrusion_height = std::nullopt;
    std::optional<PartDefinition> part = std::nullopt;
  };

  std::optional<Sketch> apply(const Edit& edit) const;
  void record(std::string label);
  void restore(std::size_t position);
  bool validate_part(const PartDefinition& definition) const;
  void sync_active();
  void install_active(FeatureId preferred);
  PartDefinition with_watermarks(PartDefinition definition) const;

  std::vector<State> states_;
  std::size_t position_ = 0;
  Sketch live_;
  Edit commit_step_;
  ModelValidator model_validator_;
  std::function<bool(const PartDefinition&)> part_validator_;
  std::optional<PartDefinition> part_;
  FeatureId active_sketch_ = 1;
  FeatureId next_feature_id_ = 3;
  std::map<FeatureId, Sketch> allocations_;
  std::optional<double> extrusion_height_;
  std::optional<std::string> gesture_label_;
  std::uint64_t next_revision_ = 1;
  // Empty when the document has never been saved (recovered checkpoint).
  std::optional<std::uint64_t> saved_revision_ = 0;
};
}  // namespace sketchcad
