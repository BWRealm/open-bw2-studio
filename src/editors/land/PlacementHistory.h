#pragma once

#include "land/Forest.h"

#include <stdexcept>

namespace studio::land {
// Placement changes are replayed in order so indices are valid even across a deletion.
// A drag of one field is one edit. A structural operation owns the exact reversible BWE record.
class PlacementHistory {
public:
    bool CanUndo() const { return cursor_ != 0; }
    bool CanRedo() const { return cursor_ < edits_.size(); }
    bool Dirty() const { return saved_ != cursor_; }
    void Finish() { field_ = 0; }
    void MarkSaved() { saved_ = cursor_; Finish(); }
    bool Structural(bool undo) const {
        if (undo ? !CanUndo() : !CanRedo()) return false;
        const auto& edit = edits_[undo ? cursor_ - 1 : cursor_];
        return edit.record.has_value() || edit.forest.has_value();
    }

    void Plant(Land& map, const Catalog& catalog, const Entry& entry, ForestBatch batch) {
        edits_.reserve(cursor_ + 1);
        PlantForest(map, catalog, entry, batch);
        Finish();
        Branch();
        edits_.push_back({batch.first, {}, {}, {}, true, std::move(batch)});
        ++cursor_;
    }

    void Record(PlacementRecord record, bool added) {
        Finish();
        Branch();
        edits_.push_back({record.index, {}, {}, std::move(record), added});
        ++cursor_;
    }

    bool Move(Land& map, std::size_t index, Pose pose, unsigned field = 0) {
        const auto before = map.objects.at(index).Current();
        map.Move(index, pose);
        const auto after = map.objects[index].Current();
        if (before == after) return false;
        Branch();
        if (field && field == field_ && !edits_.empty() && edits_.back().index == index) Extend(after);
        else {
            edits_.emplace_back(index, before, after, std::nullopt, false);
            field_ = field;
        }
        cursor_ = edits_.size();
        return true;
    }

    std::optional<std::size_t> Undo(Land& map, const Catalog* catalog = nullptr, const Entry* entry = nullptr) {
        if (!CanUndo()) return {};
        const auto index = Apply(map, catalog, entry, true);
        --cursor_;
        return index;
    }

    std::optional<std::size_t> Redo(Land& map, const Catalog* catalog = nullptr, const Entry* entry = nullptr) {
        if (!CanRedo()) return {};
        const auto index = Apply(map, catalog, entry, false);
        ++cursor_;
        return index;
    }

private:
    struct Edit {
        std::size_t index;
        Pose before, after;
        std::optional<PlacementRecord> record;
        bool added{};
        std::optional<ForestBatch> forest{};
    };
    std::vector<Edit> edits_;
    std::size_t cursor_{};
    std::optional<std::size_t> saved_ = 0;
    unsigned field_{};

    void Extend(Pose after) {
        edits_.back().after = after;
        if (edits_.back().before != after) return;
        edits_.pop_back();
        Finish();
    }

    void Branch() {
        if (saved_ > cursor_) saved_.reset();
        edits_.resize(cursor_);
    }

    std::optional<std::size_t> Apply(Land& map, const Catalog* catalog, const Entry* entry, bool undo) {
        const auto& edit = edits_[undo ? cursor_ - 1 : cursor_];
        Finish();
        if (edit.forest) {
            if (undo) {
                UndoForest(map, *edit.forest);
                return std::nullopt;
            }
            if (!catalog || !entry) throw std::runtime_error("Restoring a forest requires its map library.");
            PlantForest(map, *catalog, *entry, *edit.forest);
        } else if (!edit.record) map.Move(edit.index, undo ? edit.before : edit.after);
        else if (undo == edit.added) {
            DeletePlacement(map, edit.index, edit.added);
            return {};
        } else {
            if (!catalog || !entry) throw std::runtime_error("Restoring a placement requires its map library.");
            RestorePlacement(map, *catalog, *entry, *edit.record);
        }
        return edit.index;
    }
};
}  // namespace studio::land
