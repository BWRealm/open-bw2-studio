#include "StudioBridge.h"
#include "MapEditor.h"
#include "assets/Dialog.h"
#include "assets/Output.h"
#include "rendering/Widgets.h"

#include <chrono>
#include <cmath>
#include <numbers>
#include <utility>

namespace studio::land {
namespace {
constexpr SDL_DialogFileFilter sceneFilter{"Scene copy", "bwe"};

struct FieldEdit {
    unsigned field{};
    bool finished{};
};

void Property(FieldEdit& edit, const char* name, float& value, float step, float low, float high, bool active = true) {
    ImGui::BeginDisabled(!active);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(name);
    ImGui::SameLine(66);
    ImGui::SetNextItemWidth(-1);
    ImGui::PushID(name);
    if (ImGui::DragFloat("##value", &value, step, low, high, "%.3f", ImGuiSliderFlags_AlwaysClamp)) edit.field = ImGui::GetItemID();
    if (ImGui::IsItemDeactivated()) edit.finished = true;
    Hint(active ? "Drag to adjust or double-click to type" : "This placement has no editable channel for this property.");
    ImGui::PopID();
    ImGui::EndDisabled();
}

FieldEdit Fields(Pose& pose, const PlacementSource& source) {
    constexpr float edge = sdk::gridStep * sdk::lastVertex - 0.01f;
    constexpr float turn = std::numbers::pi_v<float> * 2;
    FieldEdit edit;
    Property(edit, "X", pose.x, 0.1f, 0, edge);
    Property(edit, "Z", pose.z, 0.1f, 0, edge);
    Property(edit, "Yaw (rad)", pose.angle, 0.01f, -turn, turn, source.angleColumn != 0);
    Property(edit, "Scale", pose.scale, 0.01f, 0.001f, 99.999f, source.scaleColumn != 0);
    return edit;
}

bool HistoryShortcut(ImGuiKeyChord key) {
    if (ImGui::GetIO().WantTextInput || ImGui::IsAnyItemActive()) return false;
    return ImGui::Shortcut(ImGuiMod_Shortcut | key, ImGuiInputFlags_RouteGlobal);
}

bool HistoryButton(const char* title, const char* hint, bool enabled, ImGuiKeyChord shortcut) {
    ImGui::SameLine();
    ImGui::BeginDisabled(!enabled);
    const bool clicked = ImGui::Button(title);
    Hint(hint);
    ImGui::EndDisabled();
    return clicked || (enabled && HistoryShortcut(shortcut));
}
}  // namespace

void MapEditor::Replay(bool undo) {
    const auto* catalog = doc_->catalog.get();
    const auto* entry = &catalog->maps[doc_->index];
    const bool structural = placements_.Structural(undo);
    auto& map = doc_->map;
    const auto changed = undo ? placements_.Undo(map, catalog, entry) : placements_.Redo(map, catalog, entry);
    if (structural) return ObjectsChanged(changed ? static_cast<int>(*changed) : -1);
    if (!changed) return;
    canvas_.PlacementsChanged();
    if (canvas_.visible[Index(map.objects[*changed].layer)]) canvas_.selected = static_cast<int>(*changed);
    status_.clear();
}

void MapEditor::Move(std::size_t index, Pose pose, unsigned field) {
    try {
        if (placements_.Move(doc_->map, index, pose, field)) {
            canvas_.PlacementsChanged();
            status_.clear();
        }
    } catch (const std::exception& error) {
        status_ = error.what();
    }
}

void MapEditor::PlacementCanvas(const Frame& frame) {
    auto& map = doc_->map;
    if (Busy() || change_ || play_) {
        markers_.Cancel();
        roads_.Cancel();
        walls_.Cancel();
        if (walk_.Moving()) walk_.Cancel();
        if (patch_.Moving()) patch_.Cancel();
        canvas_.Draw(map, frame.commands);
        return;
    }
    DrawEditing(frame);
}

void MapEditor::DrawEditing(const Frame& frame) {
    auto& map = doc_->map;
    const bool active = scripts_.visible && showMarkers_ && !scripts_.hidden;
    if (!active || markerTab_ != scripts_.CurrentId()) markers_.Cancel();
    markerTab_ = scripts_.CurrentId();
    auto overlay = scripts_.Overlay(markers_, WithTools());
    auto* script = active ? &overlay : nullptr;
    if (scripts_.visible && !WithTools()) {
        canvas_.Draw(map, frame.commands, {}, nullptr, false, nullptr, nullptr, nullptr, nullptr, script);
        if (script) scripts_.MapEvent(canvas_, markers_);
        return;
    }
    EditCanvas(frame, script);
}

void MapEditor::EditCanvas(const Frame& frame, Canvas::ScriptEditing* script) {
    auto& map = doc_->map;
    if (tool_ == Tool::Patch) {
        Canvas::PatchEditing patch{map, sculpt_, patch_};
        canvas_.Draw(map, frame.commands, {}, nullptr, false, nullptr, nullptr, nullptr, &patch, script);
        return;
    }
    if (tool_ == Tool::Walk) {
        Canvas::WalkEditing walk{map, walk_};
        canvas_.Draw(map, frame.commands, {}, nullptr, false, nullptr, nullptr, &walk, nullptr, script);
        return;
    }
    if (tool_ == Tool::Walls) {
        Canvas::WallEditing walls{map, walls_, *doc_->catalog, doc_->catalog->maps[doc_->index]};
        canvas_.Draw(map, frame.commands, {}, nullptr, false, nullptr, &walls, nullptr, nullptr, script);
        if (walls_.changed) {
            Filter();
            walls_.changed = false;
        }
        return;
    }
    if (tool_ == Tool::Roads) {
        Canvas::RoadEditing roads{map, roads_};
        canvas_.Draw(map, frame.commands, {}, nullptr, false, CanEditRoads(map) ? &roads : nullptr, nullptr, nullptr, nullptr, script);
        return;
    }
    if (tool_ == Tool::Sculpt) {
        Canvas::Painting brush{map, sculpt_, brush_};
        canvas_.Draw(map, frame.commands, {}, &brush, false, nullptr, nullptr, nullptr, nullptr, script);
        return;
    }
    ObjectCanvas(frame, script);
}

void MapEditor::ObjectCanvas(const Frame& frame, Canvas::ScriptEditing* script) {
    auto& map = doc_->map;
    const bool forest = tool_ == Tool::Forest && planting_ && !forest_.species.empty();
    const bool placing = forest || (tool_ == Tool::Objects && placement_.model >= 0);
    canvas_.Draw(map, frame.commands, [this](std::size_t index, Pose pose) { Move(index, pose); },
                 nullptr, placing, nullptr, nullptr, nullptr, nullptr, script, forest ? &forest_ : nullptr);
    if (!placing || !canvas_.drop) return;
    if (forest) Plant(*canvas_.drop);
    else Place(*canvas_.drop);
}

void MapEditor::HistoryTools() {
    if (tool_ == Tool::Walls) return WallHistoryTools();
    if (tool_ == Tool::Walk) return WalkHistoryTools();
    if (tool_ == Tool::Roads) return RoadHistoryTools();
    if (tool_ != Tool::Sculpt && tool_ != Tool::Patch) return PlacementTools();
    TerrainHistoryTools();
}

void MapEditor::TerrainHistoryTools() {
    const bool enabled = !Busy() && !sculpt_.Active() && !change_ && !patch_.Moving();
    if (HistoryButton("Undo", "Undo terrain edit  ·  Ctrl/Cmd+Z", enabled && sculpt_.CanUndo(), ImGuiKey_Z)) BrushUndo(true);
    if (HistoryButton("Redo", "Redo terrain edit  ·  Ctrl/Cmd+Shift+Z", enabled && sculpt_.CanRedo(), ImGuiMod_Shift | ImGuiKey_Z)) BrushUndo(false);
}

void MapEditor::WalkHistoryTools() {
    const bool enabled = !Busy() && !change_ && !walk_.Moving();
    const auto& h = walk_.history;
    const bool drawing = !walk_.draft.empty();
    const bool undo = HistoryButton("Undo", "Undo navigation edit  ·  Ctrl/Cmd+Z", enabled && (drawing || h.CanUndo()), ImGuiKey_Z);
    const bool canRedo = enabled && !drawing && h.CanRedo();
    const bool redo = HistoryButton("Redo", "Redo navigation edit  ·  Ctrl/Cmd+Shift+Z", canRedo, ImGuiMod_Shift | ImGuiKey_Z);
    if (undo) return drawing ? walk_.UndoPoint() : walk_.Replay(doc_->map.walk, true);
    if (canRedo && (redo || HistoryShortcut(ImGuiKey_Y))) walk_.Replay(doc_->map.walk, false);
}

void MapEditor::RoadHistoryTools() {
    const bool enabled = !Busy() && !change_ && !roads_.Moving();
    const auto& h = roads_.history;
    const bool undo = HistoryButton("Undo", "Undo road edit  ·  Ctrl/Cmd+Z", enabled && h.CanUndo(), ImGuiKey_Z);
    const bool redo = HistoryButton("Redo", "Redo road edit  ·  Ctrl/Cmd+Shift+Z", enabled && h.CanRedo(), ImGuiMod_Shift | ImGuiKey_Z);
    if (!enabled) return;
    try {
        if (undo) roads_.Replay(canvas_, doc_->map, true);
        else if (redo || (h.CanRedo() && HistoryShortcut(ImGuiKey_Y))) roads_.Replay(canvas_, doc_->map, false);
    } catch (const std::exception& error) {
        status_ = error.what();
    }
}

void MapEditor::PlacementTools() {
    const bool enabled = !Busy() && !change_ && !canvas_.Moving();
    const bool undo = HistoryButton("Undo", "Undo placement  ·  Ctrl/Cmd+Z", enabled && placements_.CanUndo(), ImGuiKey_Z);
    const bool redo = HistoryButton("Redo", "Redo placement  ·  Ctrl/Cmd+Shift+Z", enabled && placements_.CanRedo(), ImGuiMod_Shift | ImGuiKey_Z);
    if (!enabled) return;
    try {
        if (undo) Replay(true);
        else if (redo || HistoryShortcut(ImGuiKey_Y)) Replay(false);
    } catch (const std::exception& error) {
        status_ = error.what();
    }
}

void MapEditor::SnapPlacement(std::size_t index) {
    const auto& item = doc_->map.objects[index];
    Label(item.source->angleColumn ? "Drag + to move, ring to turn" : "Drag + to move", 13, mint);
    Hint("Alt / Option + drag also moves this object. Esc cancels the gesture.");
    if (tool_ == Tool::Library) canvas_.GridControl();
    if (tool_ == Tool::Sculpt || !canvas_.GridSpacing()) return;
    const auto anchor = canvas_.Snap(doc_->map, item.at);
    ImGui::BeginDisabled(anchor.x == item.at.x && anchor.z == item.at.z);
    if (ImGui::Button("Snap to grid", {-1, 0})) Move(index, {anchor.x, anchor.z, item.angle, item.scale});
    ImGui::EndDisabled();
}

void MapEditor::Inspect() {
    const auto index = static_cast<std::size_t>(canvas_.selected);
    const auto& item = doc_->map.objects[index];
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, {5, 4});
    if (ImGui::Button("Navigator")) canvas_.selected = -1;
    Hint("Close inspector  ·  Esc");
    ImGui::SameLine();
    if (ImGui::Button("Focus")) canvas_.Focus(item.at, 46);
    ImGui::SameLine();
    if (ImGui::Button("Pin")) {
        canvas_.pin = item.at;
        if (!Busy()) status_.clear();
    }
    Hint("Pin this object origin for a Challenge script");
    Label(item.label.c_str(), 14, mint);
    Hint(item.label);
    Label(item.loaded ? item.mesh.c_str() : "Model unavailable");
    Hint(item.mesh);
    if (item.source) {
        ImGui::PushID(static_cast<int>(index));
        ImGui::BeginDisabled(Busy() || canvas_.Moving());
        SnapPlacement(index);
        auto pose = item.Current();
        const auto edit = Fields(pose, *item.source);
        if (edit.field) Move(index, pose, edit.field);
        if (edit.finished) placements_.Finish();
        ImGui::BeginDisabled(!item.Changed());
        if (ImGui::Button("Reset placement", {-1, 0})) Move(index, item.source->original);
        ImGui::EndDisabled();
        ImGui::EndDisabled();
        ImGui::PopID();
    } else {
        ImGui::TextWrapped("Generated wall segment. Open Walls to edit its route.");
    }
    SelectedActions(index);
    ImGui::PopStyleVar();
}

void MapEditor::Request(std::function<void()> change) {
    if (Busy()) return;
    if (!MapChanged()) change();
    else change_ = std::move(change);
}

void MapEditor::Confirm() {
    if (!change_) return;
    constexpr auto name = "Unsaved map edits";
    ImGui::OpenPopup(name);
    if (!ImGui::BeginPopupModal(name, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) return;
    ImGui::TextUnformatted("Discard the current map edits?");
    if (SceneChanged()) ImGui::TextColored(warning, "Unsaved BWE placements");
    if (sculpt_.Dirty()) ImGui::TextColored(warning, "Unsaved terrain edits");
    if (roads_.history.Dirty()) ImGui::TextColored(warning, "Unsaved roads");
    if (walls_.history.Dirty()) ImGui::TextColored(warning, "Unsaved walls");
    if (walk_.history.Dirty()) ImGui::TextColored(warning, "Unsaved navigation");
    ImGui::TextDisabled("Use Land > Save map folder to keep all edits.");
    if (ImGui::Button("Keep editing")) {
        change_ = {};
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ImGui::Button("Discard and open")) {
        auto run = std::exchange(change_, {});
        run();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

bool MapEditor::ShowMapSave() const {
    return scripts_.visible || scripts_.Additions() || scripts_.LinkedCount() || FilesChanged() || RoadStructureChanged(doc_->map)
           || walls_.history.CanUndo() || walk_.history.CanUndo();
}

void MapEditor::SaveButton(SDL_Window* window) {
    if (!doc_) return;
    const auto& map = doc_->map;
    ImGui::SameLine(ImGui::GetWindowWidth() - 440);
    ImGui::SetCursorPosY(12);
    if (ShowMapSave()) {
        ImGui::BeginDisabled(Busy() || canvas_.Moving());
        if (ImGui::Button(MapChanged() ? "Save map *" : "Save map", {144, 32})) SaveMapDialog();
        Hint("Save terrain, roads, walls, navigation and scene together in a new map folder.");
        ImGui::EndDisabled();
        return;
    }
    ImGui::BeginDisabled(map.scriptText.empty() || Busy());
    const auto title = SceneChanged() ? "Save BWE copy *" : "Save BWE copy";
    if (ImGui::Button(title, {144, 32})) {
        action_ = Action::Scene;
        save_ = Dialog::Save(window, sceneFilter, map.scene.title + "-edited.bwe");
    }
    Hint("Export the complete scene to a new filename. Open the copy with this installation loaded.");
    ImGui::EndDisabled();
}

void MapEditor::SaveResult(SDL_Window* window, const std::string& result) {
    if (action_ == Action::NewLand || action_ == Action::SaveLand || action_ == Action::LandSaved) return ProjectFolder(result);
    if (action_ == Action::ImportBrush) return ImportBrush(result);
    if (action_ == Action::ImportPatch) return patch_.LoadTerrain(result);
    if (action_ == Action::ImportWalk || action_ == Action::ExportWalk) return WalkFile(result);
    if (SheetAction()) return HeightFile(result);
    if (action_ != Action::Scene) return TerrainFile(window, result);
    auto path = Path(result);
    if (Key(Utf8(path.extension())) != ".bwe") path += ".bwe";
    const auto text = doc_->map.EditedScript();
    WriteNewFile(path, {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
    placements_.MarkSaved();
    status_ = "Saved " + Utf8(path);
}

bool MapEditor::SheetAction() const {
    return action_ == Action::OpenSheet || action_ == Action::SaveSheet || action_ == Action::SheetSaved;
}

void MapEditor::PollSave(SDL_Window* window) {
    if (!save_.valid() || save_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    try {
        const auto result = save_.get();
        if (result.empty()) {
            raw_.clear();
            return;
        }
        SaveResult(window, result);
    } catch (const std::exception& error) {
        if (SheetAction()) sheetMessage_ = error.what();
        else status_ = error.what();
    }
}
}  // namespace studio::land
