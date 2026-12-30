#include "StudioBridge.h"
#include "MapEditor.h"
#include "rendering/Widgets.h"

#include <algorithm>
#include <chrono>

namespace studio::land {
void MapEditor::RefreshTools() {
    tool_ = Tool::Library;
    markers_.Cancel();
    markerTab_ = 0;
    showDetails_ = false;
    sculpt_ = {};
    brush_ = {};
    materials_.reset();
    patterns_.reset();
    roads_ = {};
    walls_ = {};
    walk_ = {};
    patch_.Reset();
    editingBuild_.reset();
    palette_.clear();
    placement_ = {};
    forest_ = {};
    planting_ = repeatForest_ = false;
    speciesSearch_[0] = 0;
    forests_ = PlacementForests(doc_->map);
    paletteSearch_[0] = 0;
    towns_ = PlacementTowns(doc_->map);
    townId_ = towns_.empty() ? 0 : towns_.front();
}

void MapEditor::ChooseTool(Tool tool) {
    tool_ = tool;
    planting_ = tool == Tool::Forest;
    brush_.pickNext = false;
    placement_.model = -1;
    if (scripts_.visible) scripts_.hidden = false;
    showDetails_ = false;
    markers_.Cancel();
    canvas_.selected = -1;
    roads_.Cancel();
    walls_.Cancel();
    walk_.Cancel();
    patch_.Cancel();
    canvas_.dirty = true;
    if (tool == Tool::Walk) walk_.Rebuild();
    if (tool == Tool::Walk || tool == Tool::Patch) canvas_.Top();
    if (tool == Tool::Walls) {
        canvas_.visible[Index(Layer::Walls)] = true;
        canvas_.visible[Index(Layer::Plans)] = true;
    }
    if (tool == Tool::Roads) {
        canvas_.visible[Index(Layer::Roads)] = true;
        if (roads_.selected) canvas_.visible[Index(doc_->map.roads.at(roads_.selected->path).layer)] = true;
        canvas_.dirty = true;
    }
    if ((tool != Tool::Objects && tool != Tool::Forest) || !palette_.empty() || loadingPalette_.valid()) return;
    loadingPalette_ = std::async(std::launch::async, [catalog = doc_->catalog, index = doc_->index] {
        return PlacementPalette(*catalog, catalog->maps[index]);
    });
}

void MapEditor::BrushUndo(bool undo) {
    if (!(undo ? sculpt_.Undo(doc_->map) : sculpt_.Redo(doc_->map))) return;
    if (brush_.layer >= PaintLayers(doc_->map).size()) brush_.layer = 0;
    patch_.Invalidate();
    canvas_.TerrainChanged(sculpt_, true);
}

void MapEditor::WaterSettings() {
    auto& map = doc_->map;
    Label("WATER LEVEL");
    float level = sdk::SeaLevel(map.terrain);
    const bool available = CanEditWater(map);
    ImGui::BeginDisabled(!available || Busy());
    ImGui::SetNextItemWidth(-1);
    if (ImGui::DragFloat("##waterLevel", &level, 0.125f, 0, sdk::heightLimit, "%.3f m", ImGuiSliderFlags_AlwaysClamp)) {
        if (sculpt_.SetWater(map, level)) canvas_.TerrainChanged(sculpt_, true);
    }
    if (sculpt_.WaterActive()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape) || ImGui::GetIO().AppFocusLost) {
            if (sculpt_.Cancel(map)) canvas_.TerrainChanged(sculpt_, true);
        } else if (ImGui::IsItemDeactivated() || !ImGui::IsItemActive()) sculpt_.Finish(map);
    }
    ImGui::EndDisabled();
    Hint(available ? "Drag to preview or double-click to enter metres. Escape cancels the drag." : "This file has no verified water header pair.");
}

void MapEditor::BrushModes() {
    struct Mode { const char* label; BrushMode mode; const char* hint; };
    constexpr Mode modes[] = {
        {"Raise", BrushMode::Raise, "Lift the surface under the brush."},
        {"Lower", BrushMode::Lower, "Lower the surface under the brush."},
        {"Level", BrushMode::Level, "Move the surface towards a target height. Alt + click samples the height."},
        {"Smooth", BrushMode::Smooth, "Soften ridges by averaging neighbouring heights."},
        {"Sharpen", BrushMode::Sharpen, "Increase the height contrast of peaks and valleys."},
        {"Flatten", BrushMode::Flatten, "Move towards the mean height of the area under the brush."},
        {"Bumps", BrushMode::Bumps, "Roughen the surface with small changes in both directions."},
        {"Stamp", BrushMode::Stamp, "Raise to the stamp base plus the brush profile. Higher ground stays in place."},
        {"Carve", BrushMode::Carve, "Cut to the stamp base minus the brush profile. Lower ground stays in place."}
    };
    const float half = (ImGui::GetContentRegionAvail().x - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    for (unsigned i = 0; i < std::size(modes); ++i) {
        if (i % 2) ImGui::SameLine();
        const auto& mode = modes[i];
        if (Choice(mode.label, mode.mode == brush_.mode, half)) brush_.mode = mode.mode;
        Hint(mode.hint);
    }
    if (brush_.mode != BrushMode::Paint) brush_.pickNext = false;
    ImGui::BeginDisabled(!CanPaint(doc_->map));
    ImGui::SameLine();
    if (Choice("Paint", brush_.mode == BrushMode::Paint, half)) brush_.mode = BrushMode::Paint;
    ImGui::EndDisabled();
    Hint("Paint a layer or browse installed materials to add or replace a texture.");
    ImGui::BeginDisabled(!doc_->map.fertility.Available());
    if (Choice("Fertility", brush_.mode == BrushMode::Fertility, -1)) brush_.mode = BrushMode::Fertility;
    ImGui::EndDisabled();
    Hint("Paint the fertility attribute used by fields. Alt + click samples the ground.");
}

static void FertilityControls(Brush& brush, const Fertility& layer) {
    Label("FIELD FERTILITY");
    if (ImGui::Button("Barren")) brush.fertility = -127;
    ImGui::SameLine();
    if (ImGui::Button("Neutral")) brush.fertility = 0;
    ImGui::SameLine();
    if (ImGui::Button("Fertile")) brush.fertility = 127;
    ImGui::SliderInt("##fertility", &brush.fertility, -127, 127, "Target   %+d", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("##opacity", &brush.opacity, 0, 1, "Blend   %.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::TextColored(warning, "Amber   /   infertile");
    ImGui::TextColored(mint, "Green   /   fertile");
    if (layer.packed) ImGui::TextWrapped("5-bit land. Full blend writes %+d.", int(layer.Blend(0, brush.fertility, 1)));
    ImGui::TextWrapped("Alt + click samples fertility. Enable solid textures for the overlay.");
}

static bool UsesLevel(BrushMode mode) {
    return mode == BrushMode::Level || mode == BrushMode::Stamp || mode == BrushMode::Carve;
}

void MapEditor::BrushPanel(const Frame& frame) {
    if (ImGui::Button(BackLabel(), {-1, 0})) ChooseTool(Tool::Library);
    Rule();
    Label(sculpt_.Dirty() ? "SCULPT   *" : "SCULPT", 15, mint);
    BrushModes();
    if (ImGui::Button("Select terrain...", {-1, 0})) return ChooseTool(Tool::Patch);
    ImGui::PushItemWidth(-1);
    ImGui::Checkbox("Single point", &brush_.single);
    Hint("Edit exactly one height or material sample on the terrain grid.");
    if (!brush_.single) ImGui::SliderFloat("##radius", &brush_.radius, 2.5f, 220, "Radius   %.1f m", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderInt("##holdRate", &canvas_.holdRate, 1, 20, "Hold rate   %d / s", ImGuiSliderFlags_AlwaysClamp);
    Hint("Hold the left button to keep brushing at this rate. A single click applies one dab.");
    if (brush_.mode == BrushMode::Paint) PaintSettings(frame);
    else if (brush_.mode == BrushMode::Fertility) FertilityControls(brush_, doc_->map.fertility);
    else {
        Label("STRENGTH");
        ImGui::SliderFloat("##strength", &brush_.strength, 0.1f, 50, "%.1f m", ImGuiSliderFlags_AlwaysClamp);
    }
    if (UsesLevel(brush_.mode)) {
        Label(brush_.mode == BrushMode::Level ? "TARGET HEIGHT" : "STAMP BASE");
        ImGui::DragFloat("##target", &brush_.level, 0.25f, 0, sdk::heightLimit, "%.2f m", ImGuiSliderFlags_AlwaysClamp);
    }
    if (!brush_.single) PatternSettings(frame);
    ImGui::PopItemWidth();
    SurfaceOptions();
    WaterSettings();
    ImGui::Checkbox("Show water", &canvas_.visible[Index(Layer::Water)]);
    if (ImGui::IsItemEdited()) canvas_.dirty = true;
    Rule();
    ImGui::TextWrapped("Hold or drag to sculpt or paint. Esc cancels the whole stroke. Middle or two-finger right drag orbits. Shift + drag pans.");
    ImGui::TextWrapped("Land > Save map folder keeps both terrain and scene edits.");
    ImGui::TextColored(warning, "Review navigation after edits.");
}

void MapEditor::ObjectTools() {
    if (placement_.Options()) paletteSearch_[0] = 0;
    if (placement_.category == Layer::Count || placement_.category == Layer::Buildings) TownChoice();
    ImGui::SetNextItemWidth(-1);
    if (ImGui::InputTextWithHint("##palette", "Find model...", paletteSearch_, sizeof(paletteSearch_), ImGuiInputTextFlags_EscapeClearsAll))
        placement_.model = -1;
    ModelList();
}

void MapEditor::TownChoice() {
    Label(tool_ == Tool::Roads ? "ROAD TOWN" : "BUILDING TOWN");
    ImGui::SetNextItemWidth(-1);
    if (ImGui::BeginCombo("##town", towns_.empty() ? "No town" : ("Town " + std::to_string(townId_)).c_str())) {
        for (const auto id : towns_) {
            if (ImGui::Selectable(("Town " + std::to_string(id)).c_str(), townId_ == id)) townId_ = id;
        }
        ImGui::EndCombo();
    }
}

void MapEditor::ModelList() {
    const auto filter = Key(paletteSearch_);
    ImGui::BeginChild("Palette", {0, -94});
    Layer last = Layer::Count;
    for (int i = 0; i < static_cast<int>(palette_.size()); ++i) {
        const auto& item = palette_[i];
        if (placement_.category != Layer::Count && item.layer != placement_.category) continue;
        if (Key(item.mesh + " " + item.label).find(filter) == std::string::npos) continue;
        if (item.layer != last) Label(labels[Index(last = item.layer)], 14, mint);
        ImGui::PushID(i);
        if (ImGui::Selectable(item.label.c_str(), i == placement_.model)) placement_.model = i == placement_.model ? -1 : i;
        Hint(item.label + "  /  " + item.mesh);
        ImGui::PopID();
    }
    if (last == Layer::Count) ImGui::TextWrapped("No matching models in this library.");
    ImGui::EndChild();
}

bool MapEditor::PaletteReady() {
    if (loadingPalette_.valid()) {
        if (loadingPalette_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) {
            Label("Indexing models...");
            return false;
        }
        try {
            palette_ = loadingPalette_.get();
        } catch (const std::exception& error) {
            status_ = error.what();
        }
    }
    if (doc_->map.scriptText.empty()) ImGui::TextWrapped("This terrain has no scene. Use Land > Save map folder, then open the new BWE.");
    else if (palette_.empty()) ImGui::TextWrapped("Open a game installation, then open your land to load its object library.");
    else return true;
    return false;
}

void MapEditor::ObjectPanel() {
    if (ImGui::Button(BackLabel(), {-1, 0})) return ChooseTool(Tool::Library);
    if (!PaletteReady()) return;
    Label("PLACE OBJECTS", 15, mint);
    canvas_.GridControl();
    ObjectTools();
    if (placement_.model < 0) return ImGui::TextWrapped("Select a model and click the terrain. Use Shift + click to pin a location.");
    Label(palette_[placement_.model].label.c_str(), 14, mint);
    ImGui::BeginDisabled(!canvas_.pin || Busy());
    if (ImGui::Button("Add at pin")) Place(canvas_.Snap(doc_->map, *canvas_.pin));
    ImGui::EndDisabled();
    ImGui::SameLine();
    if (ImGui::Button("Cancel")) placement_.model = -1;
    ImGui::TextDisabled(placement_.repeat ? "Click to repeat. Esc stops." : "Click once, then edit.");
}

void MapEditor::ObjectsChanged(int index) {
    status_.clear();
    canvas_.selected = index;
    if (index >= 0) canvas_.visible[Index(doc_->map.objects.at(index).layer)] = true;
    forests_ = PlacementForests(doc_->map);
    if (forest_.forest && std::ranges::find(forests_, *forest_.forest) == forests_.end()) forest_.forest.reset();
    canvas_.Rebuild(doc_->map);
    Filter();
}

void MapEditor::Place(Point p) {
    try {
        const auto& catalog = *doc_->catalog;
        const auto& type = palette_.at(placement_.model);
        const auto index = AddPlacement(doc_->map, catalog, catalog.maps.at(doc_->index), type, {p.x, p.z}, townId_);
        placements_.Record(CapturePlacement(doc_->map, index, true), true);
        placement_.Added();
        ObjectsChanged(static_cast<int>(index));
    } catch (const std::exception& error) {
        status_ = error.what();
    }
}

void MapEditor::Duplicate(std::size_t index) {
    const auto& catalog = *doc_->catalog;
    const auto& item = doc_->map.objects.at(index);
    const auto distance = std::max(10.f, canvas_.GridSpacing());
    const auto dx = item.at.x >= sdk::lastVertex * sdk::gridStep - distance ? -distance : distance;
    const auto target = canvas_.Snap(doc_->map, canvas_.pin.value_or(item.at + Point{dx, 0, 0}));
    const auto next = DuplicatePlacement(doc_->map, catalog, catalog.maps[doc_->index], index, target.x, target.z);
    placements_.Record(CapturePlacement(doc_->map, next, true), true);
    ObjectsChanged(static_cast<int>(next));
}

void MapEditor::Remove(std::size_t index) {
    auto record = CapturePlacement(doc_->map, index);
    DeletePlacement(doc_->map, index);
    placements_.Record(std::move(record), false);
    ObjectsChanged(-1);
}

void MapEditor::SelectedActions(std::size_t index) {
    if (tool_ == Tool::Sculpt || !CanEditPlacement(doc_->map, index)) return;
    ImGui::BeginDisabled(Busy() || canvas_.Moving());
    try {
        if (ImGui::Button("Duplicate")) Duplicate(index);
        Hint(canvas_.pin ? "Duplicate at the pin with the current grid setting" : "Duplicate alongside this object");
        ImGui::SameLine();
        if (ImGui::Button("Delete")) Remove(index);
        Hint("Remove this placement. Undo restores the original command.");
    } catch (const std::exception& error) {
        status_ = error.what();
    }
    ImGui::EndDisabled();
}
}  // namespace studio::land
