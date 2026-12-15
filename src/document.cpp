#include "sketchcad/document.h"

#include <limits>
#include <utility>

#include "sketchcad/part_feature.h"

namespace sketchcad {
Document::Document(Sketch initial) : live_(std::move(initial)) {
  states_.push_back({"", live_, 0});
}

// Edits never touch the live state directly, so a rejected or throwing edit
// leaves the document unchanged.
std::optional<Sketch> Document::apply(const Edit& edit) const {
  Sketch working = live_;
  if (!edit(working)) return std::nullopt;
  if (commit_step_ && !commit_step_(working)) return std::nullopt;
  if (part_) {
    auto candidate = *part_;
    for (auto& f : candidate.features)
      if (f.id == active_sketch_) {
        if (auto* sketch = std::get_if<PartSketch>(&f.operation))
          sketch->sketch = working;
      }
    if (!validate_part(candidate)) return std::nullopt;
  } else if (!validate_model(working, extrusion_height_)) return std::nullopt;
  return working;
}

bool Document::replace(Sketch initial, std::uint64_t revision, bool saved,
                       std::optional<double> height,
                       std::optional<PartDefinition> part,
                       FeatureId next_feature_id) {
  if (part) {
    if (!validate_part(*part)) return false;
    for (const auto& f : part->features)
      if (next_feature_id && f.id >= next_feature_id) return false;
    initial = Sketch{};
    for (const auto& f : part->features) {
      if (const auto* sketch = std::get_if<PartSketch>(&f.operation)) {
        initial = sketch->sketch;
        break;
      }
    }
    height = part_height(*part);
  }
  if (gesture_active() || revision == std::numeric_limits<std::uint64_t>::max() ||
      (!part && !validate_model(initial, height)))
    return false;
  std::vector<State> replacement;
  replacement.push_back({"", initial, revision, height, part});
  live_.swap(initial);
  states_.swap(replacement);
  position_ = 0;
  extrusion_height_ = height;
  part_ = std::move(part);
  active_sketch_ = 1;
  if (part_) {
    active_sketch_ = 0;
    for (const auto& f : part_->features) {
      if (std::holds_alternative<PartSketch>(f.operation)) {
        active_sketch_ = f.id;
        break;
      }
    }
  }
  next_feature_id_ = next_feature_id;
  allocations_.clear();
  sync_active();
  next_revision_ = revision + 1;
  saved_revision_ = saved ? std::optional(revision) : std::nullopt;
  return true;
}

bool Document::execute(std::string label, const Edit& edit) {
  if (gesture_active() || next_revision_ == 0) return false;
  std::optional<Sketch> result = apply(edit);
  if (!result) return false;
  const bool changed = !(*result == live_);
  // Assignment keeps the higher watermark, so IDs consumed by a no-op edit
  // are not issued again.
  live_ = std::move(*result);
  sync_active();
  if (changed) record(std::move(label));
  return true;
}

void Document::set_commit_step(Edit step) { commit_step_ = std::move(step); }

void Document::set_model_validator(ModelValidator validator) {
  model_validator_ = std::move(validator);
}

bool Document::validate_model(const Sketch& source,
                              std::optional<double> height) const {
  return (!height || valid_extrusion_height(*height)) &&
         (!model_validator_ || model_validator_(source, height));
}

bool Document::set_extrusion_height(std::optional<double> height) {
  if (part_) {
    auto candidate = *part_;
    if (!height) {
      if (part_->features.size() != 2) return false;
      candidate.features.resize(1);
      return set_part(std::move(candidate), "Remove extrusion");
    }
    for (auto& f : candidate.features)
      if (auto* e = std::get_if<PartExtrusion>(&f.operation))
        if (!e->new_body) e->height = *height;
    return set_part(std::move(candidate), "Extrusion");
  }
  if (gesture_active() || next_revision_ == 0 || !validate_model(live_, height))
    return false;
  if (height == extrusion_height_) return true;
  extrusion_height_ = height;
  record(height ? "Extrusion" : "Remove extrusion");
  return true;
}

std::optional<Document> Document::prepare_replacement(
    Sketch initial, std::uint64_t revision, bool saved,
    std::optional<double> height, std::optional<PartDefinition> part,
    FeatureId next_feature_id) const {
  Document candidate;
  candidate.commit_step_ = commit_step_;
  candidate.model_validator_ = model_validator_;
  candidate.part_validator_ = part_validator_;
  if (!candidate.replace(std::move(initial), revision, saved, height, std::move(part), next_feature_id)) return std::nullopt;
  return candidate;
}

void Document::swap(Document& other) noexcept {
  states_.swap(other.states_);
  std::swap(position_, other.position_);
  live_.swap(other.live_);
  commit_step_.swap(other.commit_step_);
  model_validator_.swap(other.model_validator_);
  part_validator_.swap(other.part_validator_);
  part_.swap(other.part_);
  std::swap(active_sketch_, other.active_sketch_);
  std::swap(next_feature_id_, other.next_feature_id_);
  allocations_.swap(other.allocations_);
  extrusion_height_.swap(other.extrusion_height_);
  gesture_label_.swap(other.gesture_label_);
  std::swap(next_revision_, other.next_revision_);
  saved_revision_.swap(other.saved_revision_);
}

bool Document::can_undo() const { return !gesture_active() && position_ > 0; }

bool Document::can_redo() const {
  return !gesture_active() && position_ + 1 < states_.size();
}

bool Document::undo() {
  if (!can_undo()) return false;
  restore(position_ - 1);
  return true;
}

bool Document::redo() {
  if (!can_redo()) return false;
  restore(position_ + 1);
  return true;
}

std::optional<std::string> Document::undo_label() const {
  if (position_ == 0) return std::nullopt;
  return states_[position_].label;
}

std::optional<std::string> Document::redo_label() const {
  if (position_ + 1 >= states_.size()) return std::nullopt;
  return states_[position_ + 1].label;
}

bool Document::begin_gesture(std::string label) {
  if (gesture_active() || next_revision_ == 0) return false;
  gesture_label_ = std::move(label);
  return true;
}

bool Document::gesture_step(const Edit& edit) {
  if (!gesture_active()) return false;
  std::optional<Sketch> result = apply(edit);
  if (!result) return false;
  live_ = std::move(*result);
  sync_active();
  return true;
}

bool Document::end_gesture() {
  if (!gesture_active()) return false;
  std::string label = std::move(*gesture_label_);
  gesture_label_.reset();
  const bool changed = part_ ? part_ != states_[position_].part
                             : !(live_ == states_[position_].sketch);
  if (changed) record(std::move(label));
  return true;
}

bool Document::cancel_gesture() {
  if (!gesture_active()) return false;
  gesture_label_.reset();
  restore(position_);
  return true;
}

Sketch Document::committed() const {
  // Assignment keeps the higher watermark of the live state.
  Sketch result = base_sketch();
  result = states_[position_].sketch;
  return result;
}

bool Document::committed_dirty() const { return revision() != saved_revision_; }

std::uint64_t Document::revision() const { return states_[position_].revision; }

bool Document::mark_saved() {
  if (gesture_active()) return false;
  saved_revision_ = revision();
  return true;
}

bool Document::dirty() const {
  if (committed_dirty()) return true;
  if (!gesture_active()) return false;
  if (part_) return part_ != states_[position_].part;
  return !(live_ == states_[position_].sketch);
}

// Appends the live state as a new step and discards the redo branch.
void Document::record(std::string label) {
  states_.erase(states_.begin() + static_cast<std::ptrdiff_t>(position_) + 1,
                states_.end());
  states_.push_back({std::move(label), base_sketch(), next_revision_, extrusion_height_, part_});
  next_revision_ = next_revision_ == std::numeric_limits<std::uint64_t>::max()
                       ? 0
                       : next_revision_ + 1;
  position_ = states_.size() - 1;
}

void Document::restore(std::size_t position) {
  position_ = position;
  sync_active();
  // Construct a fresh graph: element-wise vector assignment could preserve a
  // Sketch allocator from a different feature occupying the same vector slot.
  auto restored_part = states_[position].part;
  part_.swap(restored_part);
  if (part_) {
    part_ = with_watermarks(std::move(*part_));
    install_active(active_sketch_);
  } else {
    Sketch restored = allocations_.contains(1) ? allocations_.at(1) : Sketch{};
    restored = states_[position].sketch;
    live_.swap(restored);
    active_sketch_ = 1;
    sync_active();
  }
  extrusion_height_ = states_[position].extrusion_height;
}

const Sketch& Document::base_sketch() const {
  if (part_) {
    for (const auto& f : part_->features)
      if (const auto* sketch = std::get_if<PartSketch>(&f.operation))
        return sketch->sketch;
  }
  return live_;
}

void Document::set_part_validator(
    std::function<bool(const PartDefinition&)> validator) {
  part_validator_ = std::move(validator);
}

bool Document::validate_part(const PartDefinition& definition) const {
  // Ask the application validator first: it rebuilds the candidate and can
  // explain a structural failure. The structural check still gates the command.
  const bool accepted = !part_validator_ || part_validator_(definition);
  return accepted && valid_part_definition(definition);
}

void Document::sync_active() {
  if (active_sketch_ == 0) return;
  allocations_[active_sketch_] = live_;
  if (!part_) return;
  for (auto& f : part_->features)
    if (f.id == active_sketch_) {
      if (auto* sketch = std::get_if<PartSketch>(&f.operation))
        sketch->sketch = live_;
    }
}

PartDefinition Document::with_watermarks(PartDefinition definition) const {
  for (auto& f : definition.features) {
    auto* sketch = std::get_if<PartSketch>(&f.operation);
    if (!sketch || !allocations_.contains(f.id)) continue;
    Sketch restored = allocations_.at(f.id);
    restored = sketch->sketch;
    sketch->sketch.swap(restored);
  }
  return definition;
}

void Document::install_active(FeatureId preferred) {
  active_sketch_ = 0;
  for (const auto& f : part_->features)
    if (std::holds_alternative<PartSketch>(f.operation)) {
      active_sketch_ = f.id;
      break;
    }
  for (const auto& f : part_->features)
    if (f.id == preferred && std::holds_alternative<PartSketch>(f.operation))
      active_sketch_ = preferred;
  bool installed = false;
  for (const auto& f : part_->features)
    if (f.id == active_sketch_ && std::holds_alternative<PartSketch>(f.operation)) {
      Sketch selected = std::get<PartSketch>(f.operation).sketch;
      live_.swap(selected);  // Entity IDs are local to each sketch.
      installed = true;
      break;
    }
  if (!installed) live_ = Sketch{};
  sync_active();
}

bool Document::select_sketch(FeatureId id) {
  if (gesture_active()) return false;
  if (!part_) return id == 1;
  bool found = false;
  for (const auto& f : part_->features)
    if (f.id == id && std::holds_alternative<PartSketch>(f.operation)) found = true;
  if (!found) return false;
  sync_active();
  install_active(id);
  return true;
}

std::optional<FeatureId> Document::allocate_feature_id() {
  if (!next_feature_id_) return std::nullopt;
  const auto id = next_feature_id_;
  next_feature_id_ = id == UINT64_MAX ? 0 : id + 1;
  return id;
}

bool Document::set_part(PartDefinition definition, std::string label) {
  if (gesture_active() || !next_revision_ || !validate_part(definition)) return false;
  if (part_ && *part_ == definition) return true;
  sync_active();
  definition = with_watermarks(std::move(definition));
  for (const auto& f : definition.features)
    if (next_feature_id_ && f.id >= next_feature_id_)
      next_feature_id_ = f.id == UINT64_MAX ? 0 : f.id + 1;
  part_ = std::move(definition);
  extrusion_height_ = part_height(*part_);
  install_active(active_sketch_);
  record(std::move(label));
  return true;
}

std::optional<PartDefinition> Document::committed_part() const {
  if (!states_[position_].part) return std::nullopt;
  return with_watermarks(*states_[position_].part);
}

}  // namespace sketchcad
